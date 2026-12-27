
#include "playerbot/playerbot.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyControl.h"
#include "playerbot/InterruptAllocation.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "TargetValue.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "RtiTargetValue.h"
#include "PossibleAttackTargetsValue.h"
#include "Entities/Unit.h"
#include "LastMovementValue.h"
#include "playerbot/strategy/values/Formations.h"

#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include <map>
#include <mutex>
#include <string>

using namespace ai;

Unit* TargetValue::FindTarget(FindTargetStrategy* strategy)
{
    std::list<ObjectGuid> attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("attackers")->Get();
    for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit)
            continue;

        ThreatManager &threatManager = sServerFacade.GetThreatManager(unit);
        strategy->CheckAttacker(unit, &threatManager);
    }

    return strategy->GetResult();
}

bool FindNonCcTargetStrategy::IsCcTarget(Unit* attacker)
{
    if (!PossibleAttackTargetsValue::IsControlEligible(attacker, ai->GetBot())) return false;
    if (!PossibleAttackTargetsValue::ShouldProtectCrowdControl(attacker, ai->GetBot())) return false;
    if (PossibleAttackTargetsValue::IsCcMarked(attacker, ai->GetBot()))
        return PossibleAttackTargetsValue::ProtectStar(attacker, ai->GetBot());
    Group* group = ai->GetBot()->GetGroup();
    if (group)
    {
        Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
        for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
        {
            Player *player = sObjectMgr.GetPlayer(itr->guid);
            if (!player || !sServerFacade.IsAlive(player) || !ai->IsSafe(player))
                continue;

            if (player->GetPlayerbotAI())
            {
                if (PAI_VALUE(ObjectGuid,"rti cc target") == attacker->GetObjectGuid())
                    return true;

                std::string rti = PAI_VALUE(std::string,"rti cc");
                int index = RtiTargetValue::GetRtiIndex(rti);
                if (index != -1 && (index != RtiTargetValue::GetRtiIndex("skull") || player->IsInCombat()))
                {
                    uint64 guid = group->GetTargetIcon(index);
                    if (guid && attacker->GetObjectGuid() == ObjectGuid(guid))
                        return true;
                }
            }
        }
    }

    return false;
}

void FindTargetStrategy::GetPlayerCount(Unit* creature, int* tankCount, int* dpsCount)
{
    Player* bot = ai->GetBot();
    if (tankCountCache.find(creature) != tankCountCache.end())
    {
        *tankCount = tankCountCache[creature];
        *dpsCount = dpsCountCache[creature];
        return;
    }

    *tankCount = 0;
    *dpsCount = 0;

    Unit::AttackerSet attackers(creature->getAttackers());
    for (std::set<Unit*>::const_iterator i = attackers.begin(); i != attackers.end(); i++)
    {
        Unit* attacker = *i;
        if (!attacker || !sServerFacade.IsAlive(attacker) || attacker == bot)
            continue;

        Player* player = dynamic_cast<Player*>(attacker);
        if (!player)
            continue;

        if (ai->IsTank(player))
            (*tankCount)++;
        else
            (*dpsCount)++;
    }

    tankCountCache[creature] = *tankCount;
    dpsCountCache[creature] = *dpsCount;
}

TravelTarget* LeaderTravelTargetValue::Calculate()
{
    TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");

    Player* player = ai->GetGroupMaster();
    if (!player || player == bot || !player->GetPlayerbotAI() || !ai->IsSafe(player))
        return target;

    if (bot->GetGroup() && !ai->IsGroupLeader())
        if (!(ai->HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ||
            ai->HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)) &&
            !ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) &&
            !ai->HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT))
            return target;

     TravelTarget* leaderTarget = PAI_VALUE(TravelTarget*, "travel target");

     if (!leaderTarget)
         return target;

     return leaderTarget;
}

WorldPosition LastLongMoveValue::Calculate()
{
    LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");

    if (lastMove.lastPath.empty())
        return WorldPosition();

    return lastMove.lastPath.getBack();
}

WorldPosition HomeBindValue::Calculate()
{
    float x, y, z;
    uint32 mapId;
    bot->GetHomebindLocation(x, y, z, mapId);
    return WorldPosition(mapId, x, y, z, 0.0);
}

std::string RpgTargetValue::Format()
{
    return chat->formatGuidPosition(value, bot);
}

std::string HomeBindValue::Format()
{
    WorldPosition pos = this->Calculate();
    return chat->formatWorldPosition(pos);
}

void PullTargetValue::Set(ObjectGuid unitGuid)
{
    guid = unitGuid;
}

ObjectGuid PullTargetValue::Get()
{
    return guid;
}

ObjectGuid FollowTargetValue::Calculate()
{
    Unit* followTarget = ai->GetFollowTarget();

    return followTarget ? followTarget->GetObjectGuid() : ObjectGuid();
}

ObjectGuid ClosestAttackerTargetingMeTargetValue::Calculate()
{
    Unit* result = nullptr;
    float closest = 9999.0f;

    const std::list<ObjectGuid>& attackers = AI_VALUE(std::list<ObjectGuid>, "attackers targeting me");
    for (const ObjectGuid& attackerGuid : attackers)
    {
        Unit* attacker = ai->GetUnit(attackerGuid);
        if (attacker)
        {
            const float distance = bot->GetDistance(attacker, true, DIST_CALC_COMBAT_REACH);
            if (distance < closest)
            {
                closest = distance;
                result = attacker;
            }
        }
    }

    return result ? result->GetObjectGuid() : ObjectGuid();
}

std::list<ObjectGuid> FriendlyManualTargetsValue::Get()
{
    value.remove_if([&](const ObjectGuid& playerGuid)
    {
        Unit* player = ai->GetUnit(playerGuid);
        if (ai->IsSafe(player))
        {
            if (bot->IsInGroup(player))
            {
                return false;
            }
        }

        return true;
    });

    return value;
}

std::list<ObjectGuid> FriendlyManualTargetsValue::LazyGet()
{
    return Get();
}

GuidPosition ClosestEntryValue::Calculate()
{
    // Implement the logic to calculate the closest entry target
    WorldPosition botPos(bot);

    if (!Qualified::isValidNumberString(qualifier))
        return GuidPosition();

    int32 entry = stoi(qualifier);

    if (entry > 0)
    {
        std::vector<CreatureDataPair const*> creatures = botPos.getCreaturesNear(0.0f, entry);

        float minDistance = std::numeric_limits<float>::max();
        GuidPosition closestTarget;

        for (auto& creature : creatures)
        {
            GuidPosition target(creature);
            float distance = botPos.sqDistance2d(target);
            if (distance < minDistance)
            {
                minDistance = distance;
                closestTarget = target;
            }
        }

        return closestTarget;
    }
    else
    {
        std::vector<GameObjectDataPair const*> gameObjects = botPos.getGameObjectsNear(0.0f, -entry);
        float minDistance = std::numeric_limits<float>::max();
        GuidPosition closestTarget;
        for (auto& gameObject : gameObjects)
        {
            GuidPosition target(gameObject);
            float distance = botPos.sqDistance2d(target);
            if (distance < minDistance)
            {
                minDistance = distance;
                closestTarget = target;
            }
        }
        return closestTarget;
    }

    return GuidPosition();
}

// ===========================================================================
// [BOSS 战策略值 2026-10-19] `enemy casting target` / `enemy casting interruptible target`
//   （见 TargetValue.h 顶部同一段注释）
// ===========================================================================

namespace
{
    // 一个候选是否算"在读条的敌人"：敌对 + 活着 + 正在施放**非近战**法术（+ 可选可打断 + 可选法术过滤）
    static bool IsEnemyCastingCandidate(PlayerbotAI* ai, Player* bot, Unit* unit, bool interruptibleOnly, uint32 spellFilter)
    {
        if (!unit || unit == bot || !unit->IsInWorld() || !unit->IsAlive())
            return false;

        if (unit->GetMapId() != bot->GetMapId())
            return false;

        if (!ai->IsSafe(unit) || !sServerFacade.IsHostileTo(unit, bot))
            return false;

        // IsNonMeleeSpellCasted = 正在施放/引导非近战法术（近战平砍/自动射击不算）
        if (!unit->IsNonMeleeSpellCasted(true))
            return false;

        if (interruptibleOnly && (!unit->IsInterruptible() || !encountertactics::InterruptWindowOpen(unit)
            || !encountertactics::InterruptAllowed(unit)
            || ai::partycontrol::Pending(bot, bot, unit, ai::partycontrol::StopsCast)))
            return false;

        if (spellFilter)
        {
            Spell* spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!spell)
                spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);

            if (!spell || !spell->m_spellInfo || spell->m_spellInfo->Id != spellFilter)
                return false;
        }

        return true;
    }

}

ObjectGuid EnemyCastingTargetValue::Calculate()
{
    Player* bot = ai->GetBot();
    if (!bot)
        return ObjectGuid();

    float range = 30.0f;
    uint32 spellFilter = 0;

    // 限定词解析：空限定词 ⇒ 全部走默认；非法 token 直接忽略（不崩、不误解）
    if (!getQualifier().empty())
    {
        std::vector<std::string> tokens = Qualified::getMultiQualifiers(getQualifier(), ",");
        for (std::vector<std::string>::const_iterator i = tokens.begin(); i != tokens.end(); ++i)
        {
            if (i->empty())
                continue;

            // 裸数字 = 半径（写起来最短：`enemy casting target::25`）
            if (Qualified::isValidNumberString(*i))
            {
                range = (float)atof(i->c_str());
                continue;
            }

            std::vector<std::string> parts = Qualified::getMultiQualifiers(*i, "::");
            if (parts.size() != 2 || !Qualified::isValidNumberString(parts[1]))
                continue;

            if (parts[0] == "dist" || parts[0] == "distance")
                range = (float)atof(parts[1].c_str());
            else if (parts[0] == "spellid")
                spellFilter = (uint32)atoi(parts[1].c_str());
        }
    }

    if (range <= 0.0f || range > sPlayerbotAIConfig.sightDistance)
        return ObjectGuid();

    // 1) current target 优先（最热路径；命中就不进范围扫描）
    Unit* currentTarget = nullptr;
    if (Value<ObjectGuid>* currentTargetValue = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target"))
        currentTarget = ai->GetUnit(currentTargetValue->Get());

    if (!interruptibleOnly && IsEnemyCastingCandidate(ai, bot, currentTarget, interruptibleOnly, spellFilter) &&
        sServerFacade.GetDistance2d(bot, currentTarget) <= range)
    {
        return currentTarget->GetObjectGuid();
    }

    // 2) 范围扫描：AnyUnfriendlyUnitInObjectRangeCheck 自带"敌对 + 射程内 + 有 LOS + 忽略图腾"，
    //    Cell::VisitAllObjects 只访问与 range 相交的格子（不是全图扫描）。
    std::list<Unit*> units;
    MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, range);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(units, check);
    // 注意 `Cell` 是**全局**命名空间里的 struct（Grids/Cell.h），不在 MaNGOS 里
    Cell::VisitAllObjects((const WorldObject*)bot, searcher, range);
    if (currentTarget && std::find(units.begin(), units.end(), currentTarget) == units.end())
        units.push_back(currentTarget);

    Unit* best = nullptr;
    float bestDistance = 0.0f;
    int32 bestPriority = -1;
    for (std::list<Unit*>::iterator i = units.begin(); i != units.end(); ++i)
    {
        Unit* unit = *i;
        if (!IsEnemyCastingCandidate(ai, bot, unit, interruptibleOnly, spellFilter))
            continue;

        float distance = sServerFacade.GetDistance2d(bot, unit);
        if (distance > range)
            continue;

        int32 const priority = interruptibleOnly ? PossibleAttackTargetsValue::PriorityRankOf(unit) : 0;
        if (!best || priority > bestPriority || (priority == bestPriority && distance < bestDistance))
        {
            best = unit;
            bestDistance = distance;
            bestPriority = priority;
        }
    }

    return best ? best->GetObjectGuid() : ObjectGuid();
}

namespace ai { namespace interrupts {
    std::vector<char const*> SpellNames(Player* bot)
    {
        std::vector<char const*> names;
        switch (bot->getClass())
        {
            case CLASS_WARRIOR: names = {"pummel", "shield bash", "concussion blow", "intercept"}; break;
            case CLASS_ROGUE: names = {"kick", "kidney shot"}; break;
            case CLASS_MAGE: names = {"counterspell"}; break;
            case CLASS_PRIEST: names = {"silence"}; break;
            case CLASS_SHAMAN: names = {"earth shock"}; break;
            case CLASS_PALADIN: names = {"hammer of justice"}; break;
            case CLASS_DRUID: names = {"bash", "feral charge"}; break;
            case CLASS_WARLOCK: names = {"spell lock", "shadowfury"}; break;
            default: break;
        }
        names.push_back("arcane torrent");
        names.push_back("war stomp");
        return names;
    }

    bool IsInterruptSpell(Player* bot, uint32 spell)
    {
        for (char const* name : SpellNames(bot))
            if (uint32 const id = bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get())
                if (id == spell) return true;
        return false;
    }

    static bool Enemy(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai->GetBot();
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && ai->IsSafe(target) && bot->CanAttack(target)
            && partypos::EngagedByParty(bot, target)
            && !target->IsCrowdControlled() && !target->HasBreakableByDamageCrowdControlAura();
    }

    static uint8 StopMask(Unit* caster, Unit* target, SpellEntry const* spell, bool execute)
    {
        uint8 mask = 0;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            bool const stun = spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                && spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN;
            bool const interrupt = spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
                || (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                    && (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_PACIFY_SILENCE));
            if ((stun || (interrupt && (!execute || target->IsInterruptible())))
                && !target->IsImmuneToSpell(spell, false, uint8(1 << i), caster)
                && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(i), false)) mask |= 1 << i;
        }
        return mask;
    }

    bool CanYieldDamageCast(Unit* caster)
    {
        if (!caster || !caster->IsInWorld()) return false;
        Player const* owner = caster->GetControllingPlayer();
        if (owner && partypos::MechanicOwnsPosition(const_cast<Player*>(owner))) return false;
        bool active = false;
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        {
            Spell* cast = caster->GetCurrentSpell(type);
            if (!cast || cast->getState() == SPELL_STATE_FINISHED || cast->getState() == SPELL_STATE_TRAVELING) continue;
            SpellEntry const* info = cast->m_spellInfo;
            // The spell's cached pointer can outlive a removed target between updates.
            Unit* target = caster->GetMap()->GetUnit(cast->m_targets.getUnitTargetGuid());
            if (!info || !target || !caster->CanAttack(target) || cast->m_IsTriggeredSpell
                || GetAllSpellMechanicMask(info) || !IsSpellEffectsDamage(*info)) return false;
            bool damage = false;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                // Leech also restores health; it is not a pure damage cast.
                if (info->Effect[i] == SPELL_EFFECT_HEALTH_LEECH
                    || info->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_LEECH) return false;
                damage |= info->Effect[i] != SPELL_EFFECT_NONE;
            }
            if (!damage) return false;
            active = true;
        }
        return active;
    }

    struct PlanningProbe
    {
        Unit* caster = nullptr;
        SpellEntry const* spell = nullptr;
        Unit* target = nullptr;
    };
    static thread_local PlanningProbe planningProbe;

    bool IsPlanningProbe(Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return caster && spell && target && planningProbe.caster == caster
            && planningProbe.spell == spell && planningProbe.target == target
            && encountertactics::InterruptWindowOpen(target);
    }

    class PlanningProbeScope
    {
        PlanningProbe previous;
    public:
        PlanningProbeScope(Unit* caster, SpellEntry const* spell, Unit* target, bool prediction)
            : previous(planningProbe)
        {
            planningProbe = prediction ? PlanningProbe{caster, spell, target} : PlanningProbe{};
        }
        ~PlanningProbeScope() { planningProbe = previous; }
    };

    static Unit* CasterFor(Player* bot, uint32 id)
    {
        if (bot->HasSpell(id)) return bot;
        Pet* pet = bot->GetPet();
        return pet && pet->HasSpell(id) ? static_cast<Unit*>(pet) : nullptr;
    }

    static bool UrgentDamageCast(Unit* target)
    {
        Spell* cast = target ? target->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!cast || cast->getState() != SPELL_STATE_CASTING || !cast->m_spellInfo) return false;
        size_t count = 0;
        auto const* rules = ai::spread::InterruptTimingRules(count);
        for (size_t i = 0; i < count; ++i)
            if (rules[i].urgent && rules[i].spell == cast->m_spellInfo->Id
                && rules[i].entry == target->GetEntry() && rules[i].mapId == target->GetMapId())
                return true;
        return false;
    }

    static bool Due(Unit* target, uint32 lead = 0)
    {
        if (!target) return false;
        uint64 const window = uint64(std::max(uint32(500), sPlayerbotAIConfig.reactDelay)) + lead;
        bool const urgent = PossibleAttackTargetsValue::IsHealerCaster(target) || UrgentDamageCast(target);
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* cast = target->GetCurrentSpell(type))
            {
                if (cast->getState() == SPELL_STATE_CHANNELING) return true;
                if (cast->getState() == SPELL_STATE_CASTING && cast->GetCastedTime() > 0
                    && (urgent || cast->GetCastedTime() <= window)) return true;
            }
        return false;
    }

    static bool Ready(Player* bot, Unit* target, uint32 id, bool execute, bool prediction = false)
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
        Unit* caster = CasterFor(bot, id);
        if (!id || !info || !caster || !caster->IsAlive() || !caster->IsInWorld() || !caster->IsInMap(target)
            || !caster->IsSpellReady(id)
            || (caster->IsNonMeleeSpellCasted(false, false, true)
                && (!(prediction || PossibleAttackTargetsValue::IsHealerCaster(target) || UrgentDamageCast(target)) || !CanYieldDamageCast(caster)))
            || bot->IsMounted() || !caster->IsWithinLOSInMap(target, true)) return false;
        uint8 const mask = StopMask(caster, target, info, execute);
        if (!mask || GetSpellCastTime(info, caster) != 0) return false;
        // CheckCast is a probe, not SpellStart/CheckBotTargets. In particular an
        // idle, previously observed caster can still require a reserved cooldown.
        Spell probe(caster, info, false);
        probe.m_targets.setUnitTarget(target);
        PlanningProbeScope const scope(caster, info, target, prediction);
        // Assignment starts with the cast, before its future firing window.
        // Project only ordinary GCD, never skill/category cooldowns or any
        // native resource, range, LOS, immunity or encounter admission.
        probe.m_ignoreGCD = prediction;
        SpellCastResult const result = probe.CheckCast(true);
        if (result != SPELL_CAST_OK)
        {
            if (result != SPELL_FAILED_NOT_INFRONT && result != SPELL_FAILED_UNIT_NOT_INFRONT) return false;
            // A charge's root/path checks run after facing in CheckCast. Do not
            // count it until the complete native probe succeeds.
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (info->Effect[i] == SPELL_EFFECT_CHARGE) return false;
            SpellCastResult const range = probe.CheckRange(true);
            uint32 param = 0;
            if ((range != SPELL_CAST_OK && range != SPELL_FAILED_UNIT_NOT_INFRONT)
                || probe.CheckItems() != SPELL_CAST_OK || probe.CheckPower(true) != SPELL_CAST_OK
                || probe.CheckCasterAuras(param) != SPELL_CAST_OK) return false;
        }
        if (!dpsfsm::CanStartDamageArea(bot, info, target)) return false;
        return !execute || ((prediction || ai->IsInterruptableSpellCasting(target, id, mask))
            && targetadmission::Allows(caster, info, target, EFFECT_MASK_ALL, true));
    }

    struct Cooldowns { uint32 own, category; };

    static Cooldowns CooldownLengths(Unit* caster, SpellEntry const* info)
    {
        // Full DBC recovery with native spell mods, not remaining cooldown or
        // GCD. This probe must not consume finite spell-mod charges.
        int32 own = static_cast<int32>(info->RecoveryTime);
        int32 category = info->Category ? static_cast<int32>(info->CategoryRecoveryTime) : 0;
        bool const modCategory = caster->GetTypeId() == TYPEID_PLAYER || !own;
        if (Player* owner = caster->GetSpellModOwner())
        {
            if (own) owner->ApplySpellMod(info->Id, SPELLMOD_COOLDOWN, own, false);
            if (category && modCategory) owner->ApplySpellMod(info->Id, SPELLMOD_COOLDOWN, category, false);
        }
        return {own > 0 ? uint32(own) : 0, category > 0 ? uint32(category) : 0};
    }

    static Decision Plan(PlayerbotAI* ai, bool prediction, std::vector<Unit*> const* encounterCasts = nullptr)
    {
        // Another member's tick flag may describe its previous AI update.
        // Team capacity is native state; only gate the calling actor's budget.
        if (!ai || (!prediction && ai->SkillIssuedThisTick())) return {};
        Player* bot = ai->GetBot();
        std::vector<Player*> actors;
        auto addActor = [&](Player* member)
        {
            if (member && member->GetPlayerbotAI() && !member->isRealPlayer()
                && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                && !member->IsBeingTeleported()) actors.push_back(member);
        };
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next()) addActor(ref->getSource());
        else addActor(bot);
        std::sort(actors.begin(), actors.end(), [](Player* a, Player* b) { return a->GetObjectGuid() < b->GetObjectGuid(); });
        if (actors.empty()) return {};
        uint32 magtheridonWardens[2] = {0, 0};
        std::array<ObjectGuid, 2> focusChannelers{};
        if (bot->GetMapId() == ai::magtheridon::MapId)
        {
            ai::magtheridon::DarkMendingWardens(bot, magtheridonWardens);
            focusChannelers = ai::magtheridon::FocusChannelers(bot);
        }
        auto isDarkMendingWarden = [&](size_t actor)
        {
            uint32 const guid = actors[actor]->GetGUIDLow();
            for (unsigned i = 0; i < 2; ++i) if (guid && guid == magtheridonWardens[i]) return true;
            return false;
        };

        Player* anchor = actors.front();
        auto* value = dynamic_cast<EnemyCastingTargetValue*>(anchor->GetPlayerbotAI()->GetAiObjectContext()
            ->GetValue<ObjectGuid>("enemy casting interruptible target"));
        if (!value) return {};
        Memory& memory = value->InterruptMemory();
        if (memory.map != bot->GetMapId() || memory.instance != bot->GetInstanceId())
        {
            memory.healers.clear();
            memory.map = bot->GetMapId();
            memory.instance = bot->GetInstanceId();
        }
        // Every surviving member retains the observation. Losing the lowest
        // GUID member must not silently release the party's last interrupt.
        for (Player* actor : actors)
            if (auto* other = dynamic_cast<EnemyCastingTargetValue*>(actor->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<ObjectGuid>("enemy casting interruptible target")))
            {
                Memory const& known = other->InterruptMemory();
                if (known.map == memory.map && known.instance == memory.instance)
                {
                    memory.healers.insert(known.healers.begin(), known.healers.end());
                }
            }

        std::vector<Unit*> enemies;
        auto addEnemy = [&](Unit* enemy)
        {
            if (!Enemy(ai, enemy) || std::find(enemies.begin(), enemies.end(), enemy) != enemies.end()) return;
            enemies.push_back(enemy);
            if (PossibleAttackTargetsValue::IsHealerCaster(enemy)) memory.healers.insert(enemy->GetObjectGuid());
        };
        if (encounterCasts)
            for (Unit* enemy : *encounterCasts) addEnemy(enemy);
        else for (Player* actor : actors)
        {
            std::list<Unit*> nearby;
            MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(actor, sPlayerbotAIConfig.sightDistance);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(nearby, check);
            Cell::VisitAllObjects(static_cast<WorldObject const*>(actor), searcher, sPlayerbotAIConfig.sightDistance);
            for (Unit* enemy : nearby) addEnemy(enemy);
        }
        // Combat/native control state releases the reserve; no synthetic timeout
        // keeps a dead, controlled or departed enemy consuming an interrupter.
        for (auto it = memory.healers.begin(); it != memory.healers.end(); )
        {
            Unit* enemy = anchor->GetMap()->GetUnit(*it);
            if (!Enemy(ai, enemy)) it = memory.healers.erase(it);
            else ++it;
        }
        for (Player* actor : actors)
            if (auto* other = dynamic_cast<EnemyCastingTargetValue*>(actor->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<ObjectGuid>("enemy casting interruptible target"))) other->InterruptMemory() = memory;
        // Observation cleanup still runs, but an empty enemy set cannot produce
        // an assignment and does not need the party's spell/cooldown inventory.
        if (enemies.empty()) return {};
        std::sort(enemies.begin(), enemies.end(), [&](Unit* a, Unit* b)
        {
            int32 const pa = PossibleAttackTargetsValue::PriorityRankOf(a), pb = PossibleAttackTargetsValue::PriorityRankOf(b);
            if (pa != pb) return pa > pb;
            float const da = anchor->GetDistance(a), db = anchor->GetDistance(b);
            return da != db ? da < db : a->GetObjectGuid() < b->GetObjectGuid();
        });

        struct Skill
        {
            size_t actor;
            Unit* caster;
            SpellEntry const* info;
            char const* name;
            Cooldowns cooldown;
            uint32 Duration() const { return std::max(cooldown.own, cooldown.category); }
        };
        std::vector<Skill> skills;
        for (size_t actor = 0; actor < actors.size(); ++actor)
            for (char const* name : SpellNames(actors[actor]))
            {
                Player* member = actors[actor];
                uint32 const id = member->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
                SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
                Pet* pet = member->GetPet();
                Unit* caster = member->HasSpell(id) ? static_cast<Unit*>(member)
                    : pet && pet->HasSpell(id) ? static_cast<Unit*>(pet) : nullptr;
                if (id && info && caster) skills.push_back({actor, caster, info, name, CooldownLengths(caster, info)});
            }
        std::stable_sort(skills.begin(), skills.end(), [](Skill const& a, Skill const& b)
        {
            return a.Duration() < b.Duration();
        });
        auto ready = [&](Skill const& skill, Unit* enemy, bool execute)
        {
            if (std::string(skill.name) == "arcane torrent")
            {
                float radius = 0;
                for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                    radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(skill.info->EffectRadiusIndex[i])));
                if (skill.caster->GetDistance(enemy) > radius) return false;
            }
            return Ready(actors[skill.actor], enemy, skill.info->Id, execute, prediction);
        };

        // Keep only one concrete, longest-recovery skill for observed healers.
        // Its owner may still use another independent, shorter interrupt.
        size_t reserve = skills.size();
        for (Unit* enemy : enemies)
            if (memory.healers.count(enemy->GetObjectGuid()))
                for (size_t i = 0; i < skills.size(); ++i)
                    if (skills[i].Duration() && (reserve == skills.size() || skills[i].Duration() > skills[reserve].Duration())
                        && ready(skills[i], enemy, false)) reserve = i;
        auto usesReserve = [&](Skill const& skill)
        {
            if (reserve == skills.size()) return false;
            Skill const& kept = skills[reserve];
            return skill.caster == kept.caster && (skill.info->Id == kept.info->Id
                || (kept.info->Category && skill.info->Category == kept.info->Category && skill.cooldown.category));
        };

        struct Task
        {
            Unit* target;
            std::vector<Decision> choices;
            std::vector<uint32> cooldowns;
            bool healing = false;
            bool darkMending = false;
            bool mendingFocus = false;
        };
        std::vector<Task> campWindWalkers, healing, ordinary;
        for (Unit* enemy : enemies)
        {
            Spell* mending = ai::magtheridon::DarkMendingCast(enemy);
            bool const darkMending = mending != nullptr;
            bool const heal = darkMending || PossibleAttackTargetsValue::IsHealerCaster(enemy);
            bool const due = !ai::encountercombat::InterruptShielded(enemy)
                && encountertactics::InterruptWindowOpen(enemy) && (prediction || Due(enemy))
                && (prediction || encountertactics::InterruptAllowed(enemy))
                && !partycontrol::Pending(bot, bot, enemy, partycontrol::StopsCast);
            if (!due) continue;
            Task task{enemy, std::vector<Decision>(actors.size()), std::vector<uint32>(actors.size())};
            // Keep the actual healer memory and heal ordering independent of damage casts.
            bool const urgentDamage = UrgentDamageCast(enemy);
            task.healing = heal;
            task.darkMending = darkMending;
            if (mending)
            {
                ObjectGuid const patient = mending->m_targets.getUnitTargetGuid();
                task.mendingFocus = focusChannelers.front().IsEmpty() || patient.IsEmpty()
                    || std::find(focusChannelers.begin(), focusChannelers.end(), patient) != focusChannelers.end();
            }
            for (size_t i = 0; i < skills.size(); ++i)
            {
                Skill const& skill = skills[i];
                // A normal spell sharing the reserved category can still stop
                // a heal, but may not spend that category on ordinary damage.
                if (task.choices[skill.actor].spell) continue;
                if (!urgentDamage && ((i == reserve && !task.darkMending) || (!heal && usesReserve(skill))))
                    continue;
                if (isDarkMendingWarden(skill.actor) && !task.mendingFocus) continue;
                if (ready(skill, enemy, true))
                {
                    task.choices[skill.actor] = {enemy, skill.info->Id, skill.name, heal || urgentDamage};
                    task.cooldowns[skill.actor] = skill.Duration();
                }
            }
            if (ai::akilzon::GauntletCampWindWalker(bot, enemy)) campWindWalkers.push_back(task);
            else (heal ? healing : ordinary).push_back(task);
        }
        std::stable_partition(healing.begin(), healing.end(), [](Task const& task) { return task.darkMending; });
        std::stable_partition(healing.begin(), healing.end(), [](Task const& task) { return task.mendingFocus; });
        auto allocate = [&](std::vector<Task> const& windWalkers, std::vector<Task> const& heals)
        {
            std::vector<AllocationTask> tasks;
            auto append = [&](Task const& task)
            {
                AllocationTask edges;
                for (size_t i = 0; i < actors.size(); ++i) if (task.choices[i].spell) edges.actors.push_back(i);
                std::stable_sort(edges.actors.begin(), edges.actors.end(), [&](size_t a, size_t b)
                {
                    if (task.darkMending && isDarkMendingWarden(a) != isDarkMendingWarden(b))
                        return isDarkMendingWarden(a);
                    return task.cooldowns[a] < task.cooldowns[b];
                });
                tasks.push_back(edges);
            };
            for (auto const& task : windWalkers) append(task);
            for (auto const& task : heals) append(task);
            for (auto const& task : ordinary) append(task);
            return Allocate(tasks, actors.size());
        };
        auto owners = allocate(campWindWalkers, healing);
        auto coveredHeals = [&](std::vector<int> const& assignments)
        {
            size_t covered = 0;
            for (size_t i = 0; i < campWindWalkers.size(); ++i)
                if (campWindWalkers[i].healing && assignments[i] >= 0) ++covered;
            for (size_t i = 0; i < healing.size(); ++i)
                if (assignments[campWindWalkers.size() + i] >= 0) ++covered;
            return covered;
        };
        size_t const normalHeals = coveredHeals(owners);
        size_t const totalHeals = healing.size() + std::count_if(campWindWalkers.begin(), campWindWalkers.end(),
            [](Task const& task) { return task.healing; });
        if (reserve != skills.size() && normalHeals < totalHeals)
        {
            auto emergencyWalkers = campWindWalkers;
            auto emergency = healing;
            Skill const& kept = skills[reserve];
            auto restore = [&](std::vector<Task>& tasks)
            {
                for (Task& task : tasks)
                    if (task.healing && !task.choices[kept.actor].spell
                        && (!isDarkMendingWarden(kept.actor) || task.mendingFocus) && ready(kept, task.target, true))
                    {
                        task.choices[kept.actor] = {task.target, kept.info->Id, kept.name, true};
                        task.cooldowns[kept.actor] = kept.Duration();
                    }
            };
            restore(emergencyWalkers);
            restore(emergency);
            auto retry = allocate(emergencyWalkers, emergency);
            // Never spend the emergency merely to free a normal interrupt for
            // a lower-priority damage cast. It must cover an additional heal.
            if (coveredHeals(retry) > normalHeals)
            {
                campWindWalkers = std::move(emergencyWalkers);
                healing = std::move(emergency);
                owners = std::move(retry);
            }
        }
        // Evidence for uncovered Dark Mending casts: list every interrupt-capable member
        // with its distance to the caster (W = designated warden), throttled per target.
        for (size_t i = 0; i < healing.size(); ++i)
            if (healing[i].darkMending && owners[i] < 0)
            {
                static std::mutex missMutex;
                static std::map<ObjectGuid, uint32> lastMiss;
                uint32 const nowMs = WorldTimer::getMSTime();
                std::lock_guard<std::mutex> lock(missMutex);
                uint32& at = lastMiss[healing[i].target->GetObjectGuid()];
                if (!at || WorldTimer::getMSTimeDiff(at, nowMs) >= 800)
                {
                    at = nowMs;
                    std::string detail;
                    for (size_t a = 0; a < actors.size(); ++a)
                    {
                        Player* p = actors[a];
                        bool has = false;
                        for (char const* name : SpellNames(p))
                        {
                            uint32 const id = p->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
                            if (id && p->HasSpell(id))
                            {
                                has = true;
                                break;
                            }
                        }
                        if (!has) continue;
                        detail += " " + std::string(p->GetName()) + ":" + std::to_string(int(p->GetDistance(healing[i].target)))
                            + (isDarkMendingWarden(a) ? "W" : "");
                    }
                    sLog.outError("[DPSFSM-KICK-MISS] observer=%s target=%u guid=%u candidates=%s",
                        bot->GetName(), healing[i].target->GetEntry(), healing[i].target->GetGUIDLow(), detail.c_str());
                }
            }
        auto decision = [&](size_t task, Task const& data) -> Decision
        {
            int const actor = owners[task];
            return actor >= 0 && actors[actor] == bot ? data.choices[actor] : Decision{};
        };
        for (size_t i = 0; i < campWindWalkers.size(); ++i)
            if (Decision d = decision(i, campWindWalkers[i]); d.spell) return d;
        for (size_t i = 0; i < healing.size(); ++i)
            if (Decision d = decision(campWindWalkers.size() + i, healing[i]); d.spell) return d;
        for (size_t i = 0; i < ordinary.size(); ++i)
            if (Decision d = decision(campWindWalkers.size() + healing.size() + i, ordinary[i]); d.spell) return d;
        return {};
    }

    Decision Select(PlayerbotAI* ai, std::vector<Unit*> const* encounterCasts)
    {
        if (!ai || ai->SkillIssuedThisTick()) return {};
        if (encounterCasts) return Plan(ai, false, encounterCasts);
        Decision const assigned = Reservation(ai);
        if (assigned.spell)
        {
            if (!Due(assigned.target) || !encountertactics::InterruptAllowed(assigned.target)) return {};
            if (Ready(ai->GetBot(), assigned.target, assigned.spell, true)) return assigned;
        }
        // A projected GCD/current cast may still block the assigned skill at
        // execution. Rebuild due tasks from actual readiness for a usable fallback.
        return Plan(ai, false);
    }

    Decision Reservation(PlayerbotAI* ai)
    {
        Decision const assigned = Plan(ai, true);
        if (!ai || !ai->GetBot()) return assigned;
        uint32 targetSpell = 0, remaining = 0;
        if (assigned.target)
            for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = assigned.target->GetCurrentSpell(type))
                    if (cast->getState() == SPELL_STATE_CASTING || cast->getState() == SPELL_STATE_CHANNELING)
                    {
                        targetSpell = cast->m_spellInfo->Id;
                        remaining = cast->GetCastedTime();
                        break;
                    }
        // Observation only: never consulted by Plan, and never retains an
        // expired assignment. Decreasing timers do not produce per-tick logs.
        struct Trace
        {
            ObjectGuid target;
            uint32 spell = 0, targetSpell = 0, remaining = 0, map = 0, instance = 0;
        };
        static std::mutex mutex;
        static std::map<ObjectGuid, Trace> traces;
        Player* bot = ai->GetBot();
        ObjectGuid const target = assigned.target ? assigned.target->GetObjectGuid() : ObjectGuid();
        std::lock_guard<std::mutex> lock(mutex);
        Trace& previous = traces[bot->GetObjectGuid()];
        if (previous.spell != assigned.spell || previous.target != target || previous.targetSpell != targetSpell
            || (assigned.spell && (remaining > previous.remaining || previous.map != bot->GetMapId()
                || previous.instance != bot->GetInstanceId())))
            sLog.outError("[DPSFSM-KICK-ASSIGN] bot=%s phase=%s target=%u entry=%u targetSpell=%u interrupt=%u remaining=%u",
                bot->GetName(), assigned.spell ? "assign" : "release", assigned.target ? assigned.target->GetGUIDLow() : 0,
                assigned.target ? assigned.target->GetEntry() : 0, targetSpell, assigned.spell, remaining);
        previous = {target, assigned.spell, targetSpell, remaining, bot->GetMapId(), bot->GetInstanceId()};
        return assigned;
    }

    bool AllowsSpellUse(PlayerbotAI* ai, uint32 spell, Unit* target)
    {
        if (!ai || !spell) return true;
        Player* bot = ai->GetBot();
        Unit* caster = CasterFor(bot, spell);
        SpellEntry const* info = sServerFacade.LookupSpellInfo(spell);
        if (!caster || !info) return true;
        bool const category = info->Category && CooldownLengths(caster, info).category;
        bool candidate = false;
        for (char const* name : SpellNames(bot))
        {
            uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
            if (!id || CasterFor(bot, id) != caster) continue;
            SpellEntry const* interrupt = sServerFacade.LookupSpellInfo(id);
            if (id == spell || (category && interrupt && info->Category == interrupt->Category))
            { candidate = true; break; }
        }
        // Ordinary independent fillers cannot consume an interrupt's native
        // cooldown. Avoid a full party/native readiness scan on that hot path.
        if (!candidate) return true;
        Decision const assigned = Reservation(ai);
        // Magtheridon wardens keep their assigned interrupt for Dark Mending on the focus group.
        if (bot && bot->GetMapId() == ai::magtheridon::MapId && ai::magtheridon::IsDarkMendingWarden(bot))
        {
            bool const same = assigned.spell && spell == assigned.spell;
            return same && target == assigned.target && Due(target) && encountertactics::InterruptAllowed(target);
        }
        if (!assigned.spell || caster != CasterFor(bot, assigned.spell)) return true;
        SpellEntry const* kept = sServerFacade.LookupSpellInfo(assigned.spell);
        bool const same = spell == assigned.spell;
        bool const shared = category && kept && kept->Category && info->Category == kept->Category;
        if (!same && !shared) return true;
        return same && target == assigned.target && Due(target) && encountertactics::InterruptAllowed(target);
    }

    bool ShouldHoldForInterrupt(PlayerbotAI* ai)
    {
        if (!ai) return false;
        Decision const next = Reservation(ai);
        if (!next.spell || !Due(next.target, 1500)) return false;
        Player* bot = ai->GetBot();
        SpellEntry const* info = sServerFacade.LookupSpellInfo(next.spell);
        // A pet's GCD is independent of its owner's offense. A spell outside
        // the normal GCD likewise needs no offensive hold.
        return bot->HasSpell(next.spell) && info && info->StartRecoveryCategory && info->StartRecoveryTime;
    }
} }
