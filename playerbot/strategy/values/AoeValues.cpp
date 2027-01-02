
#include "playerbot/playerbot.h"
#include "AoeValues.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/EnemyBuffGround.h"
#include "playerbot/GroundHazardRules.h"
#include "HazardsValue.h"
#include "PossibleAttackTargetsValue.h"
#include "AI/BaseAI/CreatureAI.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"

// [crash-fix 2026-10-19] 召唤物扫描用（AnyUnfriendlyUnitInObjectRangeCheck / UnitListSearcher）
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
using namespace ai;

// [dodge 2026-10-17 方案A] 一轮"敌方地面 AOE"圆环。
namespace
{
    // Hazard visibility is not attack targetability: poison clouds and pursuing
    // flame NPCs may be unselectable/immune while still dealing real damage.
    // Preserve hostility, live map/instance, perception range and LOS; player
    // sources retain the ordinary PvP attack-admission rules.
    class HostileHazardSourceInRange
    {
    public:
        HostileHazardSourceInRange(Player* observer, float range) : observer(observer), range(range) {}
        WorldObject const& GetFocusObject() const { return *observer; }
        bool operator()(Unit* source) const
        {
            return source && source->IsInWorld() && source->IsAlive() && source->IsInMap(observer)
                && (source->IsPlayer() ? observer->CanAttackSpell(source) : sServerFacade.IsHostileTo(observer, source))
                && observer->IsWithinDistInMap(source, range) && observer->IsWithinLOSInMap(source);
        }
    private:
        Player* observer;
        float range;
    };

    bool IsCasterCenteredDamage(SpellEntry const& damage, SpellEffectIndex effect, bool periodic)
    {
        uint32 const targetA = damage.EffectImplicitTargetA[effect];
        uint32 const targetB = damage.EffectImplicitTargetB[effect];
        auto const targets = [&](uint32 target) { return targetA == target || targetB == target; };

        bool const atSource = targets(TARGET_ENUM_UNITS_ENEMY_AOE_AT_SRC_LOC);
        bool const setsCasterSource = targets(TARGET_LOCATION_CASTER_SRC);
        if (!periodic)
        {
            // A hit proc can inherit the melee victim as its source.
            if (!atSource || !setsCasterSource)
                return false;
        }
        else
        {
            // Periodic casting clears the inherited target for a caster-centred destination.
            // A destination supplied by an enemy or a channel target can move independently.
            bool const atCasterDestination = damage.EffectImplicitTargetA[EFFECT_INDEX_0] == TARGET_LOCATION_CASTER_DEST
                && targetA == TARGET_LOCATION_CASTER_DEST && targetB == TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC;
            bool const inCasterRange = targets(TARGET_ENUM_UNITS_ENEMY_WITHIN_CASTER_RANGE);
            uint32 const firstTarget = damage.EffectImplicitTargetA[EFFECT_INDEX_0];
            bool const usesChannelOrVictim = firstTarget == TARGET_UNIT_ENEMY || firstTarget == TARGET_UNIT
                || firstTarget == TARGET_LOCATION_UNIT_RANDOM_SIDE || firstTarget == TARGET_UNIT_CHANNEL_TARGET
                || firstTarget == TARGET_LOCATION_CHANNEL_TARGET_DEST;
            if (usesChannelOrVictim || !(atSource || atCasterDestination || inCasterRange))
                return false;
        }

        uint32 const effectType = damage.Effect[effect];
        return (effectType == SPELL_EFFECT_SCHOOL_DAMAGE
            || effectType == SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL
            || effectType == SPELL_EFFECT_WEAPON_DAMAGE
            || effectType == SPELL_EFFECT_NORMALIZED_WEAPON_DMG
            || effectType == SPELL_EFFECT_WEAPON_PERCENT_DAMAGE
            || (effectType == SPELL_EFFECT_APPLY_AURA && damage.EffectApplyAuraName[effect] == SPELL_AURA_PERIODIC_DAMAGE))
            && !IsPositiveEffect(&damage, effect);
    }

    float ActiveSelfAuraDamageRadius(Unit* enemy, SpellAuraHolder const& holder)
    {
        SpellEntry const* aura = holder.GetSpellProto();
        // Prioritize killing Vexallus's 41-HP sparks over retreating from their
        // periodic Energy Bolt; repeated dodging costs boss damage and healing.
        if (vexallus::IsOverload(enemy, aura->Id)
            || (enemy->GetMapId() == vexallus::MapId && enemy->GetEntry() == vexallus::PureEnergy
                && aura->Id == 46156))
            return 0.0f;
        float radius = 0.0f;
        for (uint8 index = 0; index < MAX_EFFECT_INDEX; ++index)
        {
            uint32 const auraType = aura->EffectApplyAuraName[index];
            bool const periodic = auraType == SPELL_AURA_PERIODIC_TRIGGER_SPELL
                || auraType == SPELL_AURA_PERIODIC_TRIGGER_SPELL_WITH_VALUE;
            Aura const* active = holder.GetAuraByEffectIndex(SpellEffectIndex(index));
            if (!active || (!periodic && auraType != SPELL_AURA_PROC_TRIGGER_SPELL)
                || (periodic && (!active->GetCasterGuid() || active->GetTriggerTarget() != enemy)))
                continue;

            SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(aura->EffectTriggerSpell[index]);
            if (!damage) continue;
            for (uint8 hit = 0; hit < MAX_EFFECT_INDEX; ++hit)
                if (IsCasterCenteredDamage(*damage, SpellEffectIndex(hit), periodic))
                    if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[hit]))
                        radius = std::max(radius, GetSpellRadius(entry));
        }
        return radius;
    }

    struct HostileAoeCircle
    {
        WorldLocation center;
        float radius;
        ObjectGuid source;
        uint32 instanceId;
        uint32 spell;
    };

    // 收集"我方某人脚下"的全部敌方地面 AOE 圆环。
    //   判据与 HostileAoeValue::GetHostileAoeCenter() 保持一致（同一套排除规则），
    //   区别只是：这里**枚举所有**圆圈，且由调用方决定要不要"必须有人站在里面"。
    std::list<HostileAoeCircle> CollectHostileAoeCircles(PlayerbotAI* ai, bool includeSelf, bool requireCoveredMember)
    {
        std::list<HostileAoeCircle> result;

        if (!ai)
            return result;

        Player* bot = ai->GetBot();
        if (!bot || !bot->IsInWorld())
            return result;

        AiObjectContext* ctx = ai->GetAiObjectContext();
        if (!ctx)
            return result;

        std::list<ObjectGuid> dynObjects = *ctx->GetValue<std::list<ObjectGuid> >("nearest dynamic objects no los");
        if (dynObjects.empty())
            return result;

        std::list<Unit*> members;
        if (includeSelf)
            members.push_back(bot);

        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !member->IsInWorld() || !sServerFacade.IsAlive(member))
                    continue;

                if (member->GetMapId() != bot->GetMapId())
                    continue;

                members.push_back(member);
            }
        }

        if (members.empty())
            return result;

        for (ObjectGuid const& guid : dynObjects)
        {
            DynamicObject* go = bot->GetMap()->GetDynamicObject(guid);
            if (!go)
                continue;

            SpellEntry const* spellProto = sSpellTemplate.LookupEntry<SpellEntry>(go->GetSpellId());
            if (!spellProto)
                continue;

            // 火焰花环特例：与 HasAreaDebuffValue 保持一致（"the raid blows up" 那种不该乱跑）
            if (spellProto->Id == 29946 || spellProto->Id == 29882
                || !ai::spread::AvoidGroundSpell(bot->GetMapId(),spellProto->Id))
                continue;

            // Mixed fields can harm players even when their target mode is positive.
            if (IsPositiveEffect(spellProto, go->GetEffIndex())
                && !enemyground::AvoidAndPullGround(bot->GetMapId(), spellProto->Id))
                continue;

            // 必须是我方之外的人放的
            Unit* caster = go->GetCaster();
            // The spore trigger is neutral to the victim, but its damaging
            // field outlives Vashj. Keep registering it after her strategy ends.
            if (caster && !sServerFacade.IsHostileTo(bot, caster)
                && !(bot->GetMapId() == ai::vashj::MapId && spellProto->Id == ai::vashj::ToxicSpores
                    && caster->GetEntry() == ai::vashj::Spores))
                continue;

            float radius = go->GetRadius();
            if (radius <= 0.0f)
                radius = sPlayerbotAIConfig.aoeRadius;

            if (requireCoveredMember)
            {
                bool covered = false;
                for (Unit* member : members)
                {
                    if (go->GetDistance(member, true, DIST_CALC_COMBAT_REACH) <= radius)
                    {
                        covered = true;
                        break;
                    }
                }

                if (!covered)
                    continue;
            }

            HostileAoeCircle circle;
            circle.center = WorldLocation(go->GetMapId(), go->GetPositionX(), go->GetPositionY(), go->GetPositionZ(), 0.0f);
            // PersistentAreaAura::Update keeps an existing aura until the
            // combat-reach distance exceeds the DynamicObject radius. Leaving
            // only the visual circle (e.g. Vorpil's rain) still takes damage.
            circle.radius = radius + bot->GetCombatReach() + go->GetCombatReach();
            circle.source = guid;
            circle.instanceId = go->GetInstanceId();
            circle.spell = spellProto->Id;
            result.push_back(circle);
        }

        return result;
    }
}

std::list<ObjectGuid> AoeCountValue::FindMaxDensity(Player* bot, float range, bool /*selectGroundCenter*/)
{
    int maxCount = 0;
    ObjectGuid maxGroup;
    std::map<ObjectGuid, std::list<ObjectGuid> > groups;
    if (bot)
    {
        std::list<ObjectGuid> units = *bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets");
        
        for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); ++i)
        {
            Unit* unit = bot->GetPlayerbotAI()->GetUnit(*i);
            if (unit)
            {
                float distanceToPlayer = sServerFacade.GetDistance2d(unit, bot);
                if (sServerFacade.IsDistanceLessOrEqualThan(distanceToPlayer, range))
                {
                    for (std::list<ObjectGuid>::iterator j = units.begin(); j != units.end(); ++j)
                    {
                        Unit* other = bot->GetPlayerbotAI()->GetUnit(*j);
                        // Every creature may be a center; only unmarked
                        // neighbors contribute to density and strategy counts.
                        if (other && !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(other)))
                        {
                            float d = sServerFacade.GetDistance2d(unit, other);
                            if (sServerFacade.IsDistanceLessOrEqualThan(d, sPlayerbotAIConfig.aoeRadius * 2.0f))
                            {
                                groups[*i].push_back(*j);
                            }
                        }
                    }

                    if (maxCount < groups[*i].size())
                    {
                        maxCount = groups[*i].size();
                        maxGroup = *i;
                    }
                }
            }
        }
    }

    if (!maxCount)
    {
        return std::list<ObjectGuid>();
    }

    return groups[maxGroup];
}

WorldLocation AoePositionValue::Calculate()
{
    std::list<ObjectGuid> group = AoeCountValue::FindMaxDensity(bot, 100.0f, true);
    if (group.empty())
        return WorldLocation();

    // Use the counted cluster's bounds; its midpoint may be a marked creature.
    float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;
    bool haveBounds = false;
    for (std::list<ObjectGuid>::iterator i = group.begin(); i != group.end(); ++i)
    {
        Unit* unit = bot->GetPlayerbotAI()->GetUnit(*i);
        if (!unit)
            continue;

        if (!haveBounds || x1 > unit->GetPositionX())
            x1 = unit->GetPositionX();
        if (!haveBounds || x2 < unit->GetPositionX())
            x2 = unit->GetPositionX();
        if (!haveBounds || y1 > unit->GetPositionY())
            y1 = unit->GetPositionY();
        if (!haveBounds || y2 < unit->GetPositionY())
            y2 = unit->GetPositionY();
        haveBounds = true;
    }
    if (!haveBounds)
        return WorldLocation();
    float x = (x1 + x2) / 2;
    float y = (y1 + y2) / 2;
    float z = bot->GetPositionZ() + CONTACT_DISTANCE;;
    bot->UpdateAllowedPositionZ(x, y, z);
    return WorldLocation(bot->GetMapId(), x, y, z, 0);
}

uint8 AoeCountValue::Calculate()
{
    return FindMaxDensity(bot).size();
}

bool HasAreaDebuffValue::Calculate()
{
    if (!GetTarget())
        return false;

    Unit* checkTarget = GetTarget();
    if (!checkTarget)
        return false;

    std::list<ObjectGuid> nearestDynObjects = *context->GetValue<std::list<ObjectGuid> >("nearest dynamic objects no los");
    if (nearestDynObjects.empty())
        return false;

    for (std::list<ObjectGuid>::iterator i = nearestDynObjects.begin(); i != nearestDynObjects.end(); ++i)
    {
        DynamicObject* go = checkTarget->GetMap()->GetDynamicObject(*i);
        if (!go)
            continue;

        SpellEntry const* spellProto = sSpellTemplate.LookupEntry<SpellEntry>(go->GetSpellId());
        if (!spellProto)
            continue;
        
        // I will not move when flame wreath is cast or the raid blows up
        if (spellProto->Id == 29946 || spellProto->Id == 29882
            || !ai::spread::AvoidGroundSpell(checkTarget->GetMapId(),spellProto->Id))
            continue;

        bool const avoidAndPull = enemyground::AvoidAndPullGround(checkTarget->GetMapId(), spellProto->Id);
        if (IsPositiveEffect(spellProto, go->GetEffIndex()) && !avoidAndPull)
            continue;

        if (avoidAndPull && go->GetCaster() && !sServerFacade.IsHostileTo(ai->GetBot(), go->GetCaster()))
            continue;

        if (go->IsAffecting(checkTarget))
            return true;
    }

    return false;
}

// [rules 2026-10-17] `hostile aoe incoming` 的判据（说明见 AoeValues.h）。
//   "敌方地面 AOE 正在落在自己/队友脚下" —— 与 HasAreaDebuffValue 分开实现，不改它的语义。
bool HostileAoeValue::GetHostileAoeCenter(PlayerbotAI* ai, bool includeSelf, WorldLocation& outCenter, Unit*& outVictim)
{
    if (!ai)
        return false;

    Player* bot = ai->GetBot();
    if (!bot || !bot->IsInWorld())
        return false;

    AiObjectContext* ctx = ai->GetAiObjectContext();
    if (!ctx)
        return false;

    std::list<HostileAoeCircle> circles = CollectHostileAoeCircles(ai, includeSelf, true);
    if (circles.empty())
        return false;

    // 找一个正在半径内的人（取最近的那个，方便决定往哪边躲）
    for (HostileAoeCircle const& circle : circles)
    {
        Unit* victim = nullptr;
        float best = 0.0f;

        std::list<Unit*> members;
        if (includeSelf)
            members.push_back(bot);

        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !member->IsInWorld() || !sServerFacade.IsAlive(member))
                    continue;
                if (member->GetMapId() != bot->GetMapId())
                    continue;
                members.push_back(member);
            }
        }

        // 注意：WorldLocation 是被继承的裸坐标结构（没有 distance()，也没有 x/y/z），
        //   所以用 WorldPosition 包一层再算距离。
        WorldPosition centerPos(circle.center);

        for (Unit* member : members)
        {
            float dist = centerPos.distance(member);
            if (dist > circle.radius)
                continue;

            if (!victim || dist < best)
            {
                victim = member;
                best = dist;
            }
        }

        if (victim)
        {
            outVictim = victim;
            outCenter = circle.center;
            return true;
        }
    }

    return false;
}

// [dodge 2026-10-17 方案A] 把敌方地面 AOE 登记进 `stored hazards`，喂给既有的 `move away from hazard`。
uint32 HostileAoeValue::RegisterHostileAoeHazards(PlayerbotAI* ai, bool includeSelf)
{
    if (!ai)
        return 0;

    // 只登记"真的罩住了我方某人"的那些：脚下的地板才需要躲，
    // 远处的圆圈登记了只会让走位到处乱绕（MoveAwayFromHazard 对所有 hazards 都躲）。
    std::list<HostileAoeCircle> circles = CollectHostileAoeCircles(ai, includeSelf, true);

    uint32 registered = 0;
    for (HostileAoeCircle const& circle : circles)
    {
        Hazard hazard(circle.center, 15, circle.radius, circle.source, circle.instanceId, circle.spell);

        // 这里是 static 成员函数，SET_AI_VALUE 宏依赖类内的 `context` 成员 ⇒ 必须显式取 context。
        ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", hazard);
        ++registered;
    }

    // Ground protecting enemies also needs a tank exclusion zone, sized for
    // the mobs' exit. Mixed fields retain their separate player avoidance.
    Player* tank = ai->GetBot();
    if (tank && tank->IsInWorld() && PlayerbotAI::IsTank(tank))
        for (ObjectGuid const& guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los")->Get())
        {
            DynamicObject* ground = tank->GetMap()->GetDynamicObject(guid);
            SpellEntry const* spell = ground ? sSpellTemplate.LookupEntry<SpellEntry>(ground->GetSpellId()) : nullptr;
            if (!spell) continue;
            SpellEffectIndex const effect = ground->GetEffIndex();
            bool const protectsEnemies = enemyground::AvoidAndPullGround(tank->GetMapId(), spell->Id)
                || (IsPositiveEffect(spell, effect)
                    && (spell->EffectImplicitTargetA[effect] == TARGET_ENUM_UNITS_FRIEND_AOE_AT_DEST_LOC
                        || spell->EffectImplicitTargetB[effect] == TARGET_ENUM_UNITS_FRIEND_AOE_AT_DEST_LOC));
            if (spell->Effect[effect] != SPELL_EFFECT_PERSISTENT_AREA_AURA || !protectsEnemies
                || !(ground->GetRadius() > 0.0f)
                || enemyground::TankRadius(tank, ground, ground->GetRadius()) <= 0.0f) continue;
            Hazard value(WorldPosition(ground), 2, ground->GetRadius(), guid, ground->GetInstanceId(), spell->Id);
            value.SetKind(hazard::HazardKind::EnemyBuffGround);
            ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
            ++registered;
        }

    // [dodge 2026-10-17] 召唤型地面技：这类法术是 SUMMON 一个触发生物（不是 DynamicObject），
    //   上面的 CollectHostileAoeCircles 只看 DynamicObject ⇒ 永远看不到它们。
    //   [2026-12-04 危险源表] 条目改为数据：`ai_playerbot_boss_hazard (ground)`（见下面的
    //   GroundHazardRules.h），不再在这里写死 entry/半径；"要躲 / 不躲 / 只有哪些角色躲"
    //   都由表行表达，新 Boss 不再需要改这段代码。
    // 用网格搜索找召唤物。
    //   [crash-fix 2026-10-19] 原来这里取的是 `GetValue<std::list<Unit*>>("nearest units")`，
    //   但 `"nearest units"` 这个**名字从来没有被注册**（NearestUnitsValue 只是基类，
    //   派生类各自注册成 nearest npcs / nearest stealthed units / ...）⇒ GetValue 返回 nullptr，
    //   紧接着 `->Get()` 就是空指针解引用。改成一次 Cell::VisitAllObjects 扫描，
    //   判据与核心既有容器保持一致（存活 + 可攻击 + 距离 + LOS）。
    float const summonScanRange = 40.0f;
    Player* const summonBot = ai->GetBot();
    if (!summonBot || !summonBot->IsInWorld())
        return registered;

    // Map-specific and scripted warnings use the same unit range predicate.
    // Hazard registration only updates stored hazards, so share this observation.
    std::list<Unit*> warningSources;
    MaNGOS::AnyUnitInObjectRangeCheck warningCheck(summonBot, summonScanRange);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> warningSearch(warningSources, warningCheck);
    Cell::VisitAllObjects(summonBot, warningSearch, summonScanRange);

    // Flamestrike has a warning creature before its damage spell creates the fire.
    if (summonBot->GetMapId() == 585)
    {
        for (Unit* trigger : warningSources)
        {
            if (trigger->GetEntry() != 24666 || !trigger->IsAlive() || !trigger->IsInWorld())
                continue;
            uint32 const createdBy = trigger->GetUInt32Value(UNIT_CREATED_BY_SPELL);
            if (createdBy != 44192 && createdBy != 46162)
                continue;
            uint32 const damageId = createdBy == 44192 ? 44190 : 46163;
            SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(damageId);
            if (!damage) continue;
            float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[EFFECT_INDEX_1]));
            if (radius <= 0.0f) continue;
            // The warning owns 44191, not the delayed damage spell. Requiring
            // the latter discards the hazard before the initial blast.
            Hazard hazard(trigger->GetObjectGuid(), 2, radius, 44191);
            hazard.SetKind(hazard::HazardKind::GroundAoe);
            hazard.SetSpell(damageId);
            hazard.SetWarning({hazard::WarningClock::AuraExpiry, ObjectGuid(), 44191});
            ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", hazard);
            ++registered;
        }
    }

    // Jan'alai's stationary bombs warn with 42629; 42631 only selects bombs
    // for detonation. Keep each warning until its aura is removed by the blast.
    if (summonBot->GetMapId() == 568)
        if (SpellEntry const* explosion = sSpellTemplate.LookupEntry<SpellEntry>(42630))
        {
            float radius = 0.0f;
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
            {
                if (explosion->Effect[effect] != SPELL_EFFECT_SCHOOL_DAMAGE) continue;
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(explosion->EffectRadiusIndex[effect]))
                    radius = std::max(radius, GetSpellRadius(entry));
            }
            if (radius > 0.0f)
            {
                for (Unit* bomb : warningSources)
                {
                    if (bomb->GetEntry() != 23920 || !bomb->IsAlive() || !bomb->IsInWorld()
                        || !bomb->HasAura(42629)) continue;
                    Hazard value(bomb->GetObjectGuid(), 2, radius, 42629);
                    value.SetKind(hazard::HazardKind::GroundAoe);
                    value.SetSpell(42630);
                    ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
                    ++registered;
                }
            }
        }

    // Sources expose their initial harmless phase and native damage metadata.
    // Active ground and later periodic gaps never opt in to this warning clock.
    {
        for (Unit* source : warningSources)
        {
            CreatureAI* script = source->IsCreature() ? dynamic_cast<CreatureAI*>(source->AI()) : nullptr;
            uint32 spell = 0, remaining = 0;
            float radius = 0.0f;
            if (!script || !source->IsAlive() || !source->IsInWorld() || !source->IsInMap(summonBot)
                || !script->GetGroundDamageWarning(spell, radius) || !spell || !std::isfinite(radius)
                || radius <= 0.0f || !script->GetSpellCastForecast(spell, remaining) || !remaining) continue;
            Hazard value(source->GetObjectGuid(), 2, radius);
            value.SetSpell(spell);
            value.SetWarning({hazard::WarningClock::ScriptForecast, ObjectGuid(), 0});
            ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
            ++registered;
        }
    }

    // [2026-12-04 危险源表] `ai_playerbot_boss_hazard (ground)`：召唤物本身就是危险源
    //   （暗影裂隙 / 地狱火 / 门努堕落新星图腾……）。一行数据表达 entry、法术、
    //   半径（0=从法术推导）、必带光环、扫描半径、是否要躲、只有哪些角色躲。
    //   一次性按最大 scan_range 扫描，再按 entry 分发；guid 绑定 ⇒ 召唤物消失即失效。
    //   avoid=0 的行不登记（"该打掉/该站住吃"），并在下面的自光环循环里压掉通用推断。
    std::vector<groundhazard::Rule> groundRules;
    groundhazard::Load(groundRules);
    if (!groundRules.empty())
    {
        float groundScanRange = 0.0f;
        for (groundhazard::Rule const& rule : groundRules)
            if (rule.sourceType == 0)
                groundScanRange = std::max(groundScanRange, rule.scanRange);

        std::list<Unit*> groundSources;
        MaNGOS::AnyUnitInObjectRangeCheck groundCheck(summonBot, groundScanRange);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> groundSearch(groundSources, groundCheck);
        if (groundScanRange > 0.0f)
            Cell::VisitAllObjects(summonBot, groundSearch, groundScanRange);

        for (groundhazard::Rule const& rule : groundRules)
        {
            if (!rule.avoid || (rule.map && summonBot->GetMapId() != rule.map)) continue;
            float radius = rule.radius;
            if (radius <= 0.0f && rule.spell)
                if (SpellEntry const* damage = sSpellTemplate.LookupEntry<SpellEntry>(rule.spell))
                    for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                    {
                        if (damage->Effect[effect] != SPELL_EFFECT_SCHOOL_DAMAGE) continue;
                        if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(damage->EffectRadiusIndex[effect]))
                            radius = std::max(radius, GetSpellRadius(entry));
                    }
            if (radius <= 0.0f) continue;

            // Some native ground damage is a trap GameObject rather than a
            // creature or DynamicObject. Keep its real GUID so despawning the
            // object also removes the hazard, and use the existing entry query.
            if (rule.sourceType == 1)
            {
                auto* objects = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>(
                    "nearest game objects no los", std::to_string(rule.entry));
                if (!objects) continue;
                for (ObjectGuid const& guid : objects->Get())
                {
                    GameObject* source = ai->GetGameObject(guid);
                    if (!source || !source->IsSpawned() || source->GetMap() != summonBot->GetMap()
                        || source->GetDistance(summonBot) > rule.scanRange) continue;
                    Hazard value(guid, 2, radius);
                    value.SetKind(hazard::HazardKind::GroundAoe);
                    value.SetDodgeRoles(rule.dodgeRoles);
                    value.SetSpell(rule.spell);
                    ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
                    ++registered;
                }
                continue;
            }

            for (Unit* source : groundSources)
            {
                if (!source || source->GetEntry() != rule.entry || !source->IsAlive()
                    || !source->IsInWorld() || !source->IsInMap(summonBot)) continue;
                if (rule.map && source->GetMapId() != rule.map) continue;
                if (summonBot->GetDistance(source) > rule.scanRange) continue;
                Hazard value(source->GetObjectGuid(), 20, radius, rule.requiredAura);
                value.SetKind(hazard::HazardKind::GroundAoe);
                value.SetDodgeRoles(rule.dodgeRoles);
                if (rule.spell) value.SetSpell(rule.spell);
                if (rule.requiredAura && rule.warningClock == 1)
                    value.SetWarning({hazard::WarningClock::AuraExpiry, ObjectGuid(), rule.requiredAura});
                ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
                ++registered;
            }
        }
    }

    // Shadowmoon Technician: 30846/32784 create GO 181877/182607,
    // not a DynamicObject. Notice the bomb before its four-second arming delay.
    // Use the explosion's radius rather than the smaller proximity trigger radius.
    for (uint32 const entry : { 181877u, 182607u })
    {
        auto* objects = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>(
            "nearest game objects no los", std::to_string(entry));
        if (!objects) continue;
        for (ObjectGuid const& guid : objects->Get())
        {
            GameObject* bomb = ai->GetGameObject(guid);
            if (!bomb || !bomb->IsSpawned() || bomb->GetMap() != summonBot->GetMap()
                || summonBot->GetDistance(bomb) > summonScanRange)
                continue;
            GameObjectInfo const* info = bomb->GetGOInfo();
            if (!info || info->type != GAMEOBJECT_TYPE_TRAP) continue;
            SpellEntry const* explosion = sSpellTemplate.LookupEntry<SpellEntry>(info->trap.spellId);
            if (!explosion) continue;
            float radius = 0.0f;
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
            {
                if (explosion->Effect[effect] != SPELL_EFFECT_SCHOOL_DAMAGE) continue;
                if (SpellRadiusEntry const* r = sSpellRadiusStore.LookupEntry(explosion->EffectRadiusIndex[effect]))
                    radius = std::max(radius, GetSpellRadius(r));
            }
            if (radius <= 0.0f) continue;
            // [统一危险模型 2026-11-20] 炸弹 GO = 地面 AOE，半径取爆炸半径（不是更小的触发半径）。
            Hazard bombHazard(guid, 2, radius);
            bombHazard.SetKind(hazard::HazardKind::GroundAoe);
            ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", bombHazard);
            ++registered;
        }
    }

    // Self-centred triggered damage follows its aura owner, not a DynamicObject.
    // Include periodic triggers (Disease Cloud/Whirlwind) and hit procs
    // (Charged Fist 36582 -> 36583), but not targeted bolts or non-damage procs.
    std::list<Unit*> auraEnemies;
    HostileHazardSourceInRange auraCheck(summonBot, summonScanRange);
    MaNGOS::UnitListSearcher<HostileHazardSourceInRange> auraSearch(auraEnemies, auraCheck);
    Cell::VisitAllObjects(summonBot, auraSearch, summonScanRange);
    for (Unit* enemy : auraEnemies)
    {
        if (!enemy || !enemy->IsAlive())
            continue;
        for (auto const& pair : enemy->GetSpellAuraHolderMap())
        {
            SpellAuraHolder const* holder = pair.second;
            SpellEntry const* aura = holder->GetSpellProto();
            // Negaton Field is a creature periodically casting ordinary friendly
            // buffs, not a DynamicObject. Read normal/heroic radii from the real
            // trigger; old five-second buffs need not disappear to finish a pull.
            if (aura->Id == 36728 || aura->Id == 38833)
            {
                SpellEntry const* trigger = sSpellTemplate.LookupEntry<SpellEntry>(aura->EffectTriggerSpell[EFFECT_INDEX_0]);
                SpellRadiusEntry const* entry = trigger
                    ? sSpellRadiusStore.LookupEntry(trigger->EffectRadiusIndex[EFFECT_INDEX_0]) : nullptr;
                float const fieldRadius = entry ? GetSpellRadius(entry) : 0.0f;
                if (fieldRadius > 0.0f && enemyground::TankRadius(summonBot, enemy, fieldRadius) > 0.0f)
                {
                    Hazard value(enemy->GetObjectGuid(), 2, fieldRadius, aura->Id);
                    value.SetKind(hazard::HazardKind::EnemyBuffGround);
                    value.SetSpell(aura->Id);
                    ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", value);
                    ++registered;
                }
            }
            // [2026-12-04 危险源表] avoid=0 的条目是"已知但不要躲"：该打掉的图腾
            //   或需要站住吃/坦克 soak 的光环。通用自光环推断看到它就跳过，
            //   免得"该站住的地方"被赶出去。
            if (groundhazard::Exempt(enemy->GetMapId(), enemy->GetEntry(), aura->Id)) continue;
            float const radius = ActiveSelfAuraDamageRadius(enemy, *holder);
            if (radius <= 0.0f) continue;
            // [统一危险模型 2026-11-20] 这是"怪身上的自光环 AoE"（Disease Cloud/Whirlwind 这类）：
            //   kind=SelfAuraAoe 且 spell=光环 id —— 坦克 soak 规则只对这一条生效。
            Hazard hazard(enemy->GetObjectGuid(), 2, radius, aura->Id);
            hazard.SetKind(hazard::HazardKind::SelfAuraAoe);
            hazard.SetSpell(aura->Id);
            ::AiSetValue<Hazard>(ai->GetAiObjectContext(), "add hazard", hazard);
            ++registered;
        }
    }

    return registered;
}

bool HostileAoeValue::TankBuffGroundPullPending(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || !PlayerbotAI::IsTank(bot)) return false;
    for (Hazard const& value : ai->GetAiObjectContext()->GetValue<std::list<Hazard>>("stored hazards")->Get())
    {
        if (value.GetKind() != hazard::HazardKind::EnemyBuffGround || !value.IsValid(ai)) continue;
        WorldObject* source = value.GetGuid().IsDynamicObject()
            ? static_cast<WorldObject*>(bot->GetMap()->GetDynamicObject(value.GetGuid()))
            : static_cast<WorldObject*>(ai->GetUnit(value.GetGuid()));
        bool pending = false;
        enemyground::TankRadius(bot, source, value.GetRadius(), &pending);
        if (pending) return true;
    }
    return false;
}

bool HostileAoeValue::Calculate()
{
    WorldLocation center;
    Unit* victim = nullptr;
    return GetHostileAoeCenter(ai, true, center, victim);
}

Unit* HostileAoeValue::FindCoveredMember(PlayerbotAI* ai, bool includeSelf)
{
    WorldLocation center;
    Unit* victim = nullptr;
    if (!GetHostileAoeCenter(ai, includeSelf, center, victim))
        return nullptr;

    return victim;
}
