#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/SharedDamagePositioning.h"

#include "playerbot/playerbot.h"
#include "HazardsValue.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "MotionGenerators/PathFinder.h"
#include "Entities/DynamicObject.h"
#include "Entities/Pet.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Spells/SpellAuras.h"
#include "Util/Timer.h"
#include "playerbot/EnemyBuffGround.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/SharedDamagePolicy.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "MotionGenerators/TargetedMovementGenerator.h"

// [统一危险模型 2026-11-20] HazardModel.h 的实现在本文件（见文件末尾）：
//   收集器需要 PartyPositionCoordinator / CastAvoidance / AuraHazardRules 的既有实现，
//   放在 .cpp 才不会引出"头文件互相包含"的环。
#include "playerbot/HazardModel.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/CleaveLearning.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/BotMovement.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/AuraHazardRules.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/EncounterPointGrid.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <cstdlib>
#include <ctime>

using namespace ai;

Hazard::Hazard()
: position(WorldPosition())
, expirationTime(0)
, guid(ObjectGuid())
, radius(0.0f)
, hazardNavmeshArea(0)
, previousNavmeshArea(0)
{

}

Hazard::Hazard(const WorldPosition& inPosition, uint64 inExpiration, float inRadius, bool inBodyIncluded)
: position(inPosition)
, expirationTime(time(0) + inExpiration)
, guid(ObjectGuid())
, radius(inRadius)
, bodyIncluded(inBodyIncluded)
, hazardNavmeshArea(14)
, previousNavmeshArea(11)
{

}

Hazard::Hazard(const ObjectGuid& inGuid, uint64 inExpiration, float inRadius, uint32 inRequiredAura)
: position(WorldPosition())
, expirationTime(time(0) + inExpiration)
, guid(inGuid)
, radius(inRadius)
, requiredAura(inRequiredAura)
, hazardNavmeshArea(14)
, previousNavmeshArea(11)
{

}

Hazard::Hazard(const WorldPosition& inPosition, uint64 inExpiration, float inRadius, const ObjectGuid& inGuid,
    uint32 inInstanceId, uint32 inSpell)
: Hazard(inPosition, inExpiration, inRadius, true)
{
    guid = inGuid;
    instanceId = inInstanceId;
    spell = inSpell;
}

float Hazard::GetCenterRadius(Player* bot) const
{
    if (kind == hazard::HazardKind::EnemyBuffGround)
        return bot ? enemyground::TankRadius(bot, GetObject(bot->GetPlayerbotAI()), radius) : 0.0f;
    return radius + ((!bodyIncluded && bot) ? bot->GetObjectBoundingRadius() : 0.0f);
}

bool Hazard::operator==(const Hazard& other) const
{
    if (guid.IsDynamicObject() || other.guid.IsDynamicObject())
    {
        // Dynamic object GUIDs are allocated per map instance.
        return guid == other.guid && position.getMapId() == other.position.getMapId()
            && instanceId == other.instanceId && spell == other.spell && kind == other.kind;
    }
    else if (!guid.IsEmpty())
    {
        return guid == other.guid && requiredAura == other.requiredAura && kind == other.kind;
    }
    else if (position)
    {
        return position == other.position;
    }

    return false;
}

bool Hazard::operator<(const Hazard& other) const
{
    return radius < other.radius;
}

bool Hazard::GetPosition(PlayerbotAI* ai, WorldPosition& outPosition)
{
    const WorldObject* object = GetObject(ai);
    if (object)
    {
        outPosition = position = WorldPosition(object);
        return true;
    }
    else if (!guid.IsDynamicObject() && position)
    {
        outPosition = position;
        return true;
    }

    return false;
}

bool Hazard::IsExpired() const
{
    return time(0) > expirationTime;
}

bool Hazard::IsValid(PlayerbotAI* ai) const
{
    const WorldObject* object = GetObject(ai);
    if (kind == hazard::HazardKind::EnemyBuffGround
        && (!ai || !object || enemyground::TankRadius(ai->GetBot(), object, radius) <= 0.0f)) return false;
    if (guid.IsDynamicObject())
        return object && !IsExpired();
    if (requiredAura)
    {
        Unit* unit = ai ? ai->GetUnit(guid) : nullptr;
        return unit && unit->IsAlive() && unit->IsInWorld()
            && unit->HasAura(requiredAura) && !IsExpired();
    }
    return (object || position) && !IsExpired();
}

const WorldObject* Hazard::GetObject(PlayerbotAI* ai) const
{
    if (!guid.IsEmpty())
    {
        if (guid.IsUnit())
        {
            return ai->GetUnit(guid);
        }
        else if (guid.IsGameObject())
        {
            return ai->GetGameObject(guid);
        }
        else if (guid.IsDynamicObject())
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            Map* map = bot && bot->IsInWorld() ? bot->FindMap() : nullptr;
            if (!map || map->GetId() != position.getMapId() || map->GetInstanceId() != instanceId)
                return nullptr;

            DynamicObject* source = map->GetDynamicObject(guid);
            if (source && source->IsInWorld() && source->GetSpellId() == spell)
                return source;
        }
    }

    return nullptr;
}

void StoredHazardsValue::Add(Hazard hazard)
{
    auto it = std::find(value.begin(), value.end(), hazard);
    if (it == value.end())
        value.emplace_back(std::move(hazard));
    else
        *it = std::move(hazard);
}

void AddHazardValue::Set(Hazard hazard)
{
    auto* stored = dynamic_cast<StoredHazardsValue*>(
        AiAliveValue<std::list<Hazard>>(ai->GetAiObjectContext(), "stored hazards"));
    if (stored)
        stored->Add(std::move(hazard));
}

std::list<HazardPosition> HazardsValue::Get()
{
    // A short flight can start and finish inside the base cache interval.
    auto result = CalculatedValue<std::list<HazardPosition>>::Get();
    ai::void_reaver::AppendHazards(bot, result);
    if (bot && bot->GetMapId() == 550) ai::the_eye_kaelthas::AppendHazards(bot, result);
    ai::malacrass::AppendHazards(bot, result);
    if (bot && bot->GetMapId() == 568) ai::zuljin::VortexHazards(bot, result);
    return result;
}

std::list<HazardPosition> HazardsValue::Calculate()
{
    AiObjectContext* context = ai->GetAiObjectContext();
    std::list<Hazard> storedHazards = AI_VALUE(std::list<Hazard>, "stored hazards");

    // Create an updated hazard positions list
    bool hazardsUpdated = false;
    std::list<HazardPosition> hazards;
    for (auto it = storedHazards.begin(); it != storedHazards.end();)
    {
        // Check if the hazard is valid
        bool validHazard = false;
        Hazard& hazard = (*it);
        if (hazard.IsValid(ai))
        {
            // Try to retrieve the hazard position
            WorldPosition hazardPosition;
            if (hazard.GetPosition(ai, hazardPosition))
            {
                // [统一危险模型 2026-11-20] 同一份半径同时进 .second 与 info.radius；
                //   kind / source / spell 由注册方（AoeValues / DungeonTriggers）打标签。
                float centerRadius = hazard.GetCenterRadius(bot);
                if (hazard.GetKind() == hazard::HazardKind::SelfAuraAoe && !PlayerbotAI::IsTank(bot)
                    && ai->IsMelee(bot) && ai::shareddamage::IsExclusionAura(bot->GetMapId(),
                        hazard.GetGuid().GetEntry(), hazard.GetSpell()))
                    centerRadius = hazard.GetRadius() + 0.05f - hazard::HAZARD_MARGIN;
                HazardPosition entry;
                entry.first = hazardPosition;
                entry.second = centerRadius;
                entry.info.kind = hazard.GetKind();
                entry.info.source = hazard.GetGuid();
                entry.info.spell = hazard.GetSpell();
                entry.info.warning = hazard.GetWarning();
                entry.info.x = hazardPosition.getX();
                entry.info.y = hazardPosition.getY();
                entry.info.z = hazardPosition.getZ();
                entry.info.radius = centerRadius;
                entry.info.expiresAt = 0;
                entry.info.dodgeRoles = hazard.GetDodgeRoles();
                hazards.push_back(entry);
                validHazard = true;
            }
        }

        // Remove the invalid hazards
        if (!validHazard)
        {
            it = storedHazards.erase(it);
            hazardsUpdated = true;
        }
        else
        {
            ++it;
        }
    }

    if (hazardsUpdated)
    {
        SET_AI_VALUE(std::list<Hazard>, "stored hazards", storedHazards);
    }

    // Known and observed fronts enter the same live snapshot as ground hazards, so
    // standing ranged/healers also escape before their ordinary cast gate.
    // Rebuild from current sources instead of persisting a stale combat GUID.
    if (ai::cleave::HasSources(bot->GetMapId()))
    {
        std::list<hazard::Hazard> fronts;
        hazard::BuildHazards(bot, fronts, hazard::KindBit(hazard::HazardKind::FrontCone));
        for (hazard::Hazard const& front : fronts)
        {
            if (!front.spell) continue;
            HazardPosition entry;
            entry.first = WorldPosition(bot->GetMapId(), front.x, front.y, front.z);
            entry.second = front.radius;
            entry.info = front;
            hazards.push_back(entry);
        }
    }

    return hazards;
}

// ============================================================================
// [统一危险模型 2026-11-20] playerbot/HazardModel.h 的唯一实现处。
//
// 口径（逐条等价于原实现，"半径"一律是**已含 bot 身位**的有效中心半径）：
//   1 CastAoe      <- castavoid::Threat        : rule.radius + 移动余量(AOE_LEEWAY) + bot 身位，3D
//   2 PlayerAura   <- aurahazard::Active()+队友 : rule.radius + 队友 combat reach + rule.margin，3D
//   3 GroundAoe    <- stored hazards 注册(带 kind): radius + bot 身位，2D
//   3b 召唤/炸弹   <- 同上（注册时同样打 GroundAoe）: radius + bot 身位，2D
//   4 SelfAuraAoe  <- 同上（kind=SelfAuraAoe，spell=光环）: radius + bot 身位，2D
//   5 ScriptPoint  <- 同上（kind=ScriptPoint）  : radius + bot 身位，2D
//   6 FrontCone    <- MeleeFrontUnsafe          : combinedCombatReach + 1.0，2D + 正面半平面
//   7 IdleMobCircle<- SafeFromIdleHostiles      : combat reach + IDLE_MOB_MARGIN(8.0)，2D
//
// 固定余量：3/4/5/1 走 Reach() 里的 +HAZARD_MARGIN(2.0)（等价于旧 HazardAvoidanceRadius）；
//   2/6/7 的半径本身已经含余量，Reach() 不再叠加。
// ============================================================================
namespace hazard
{
    namespace
    {
        Unit* SourceUnit(Player* bot, Hazard const& value)
        {
            if (!bot || value.source.IsEmpty())
                return nullptr;
            PlayerbotAI* ai = bot->GetPlayerbotAI();
            return ai ? ai->GetUnit(value.source) : nullptr;
        }

        bool FrontConeBlocks(Player* bot, Hazard const& value, Unit* source, float x, float y)
        {
            // Stored snapshots can outlive a source's facing/position or combat.
            // Learned fronts always use its live state when admitting a point.
            Hazard live = value;
            if (value.spell && (!FrontConeHazard(bot, source, live) || !live.spell)) return false;
            float const dx = x - live.x;
            float const dy = y - live.y;
            float const reach = Reach(live);
            float const distanceSq = dx * dx + dy * dy;
            if (distanceSq > reach * reach)
                return false;
            if (distanceSq < 0.01f)   // 0.1 码：原实现直接判"不安全"
                return true;
            if (!source)
                return false;
            // 正面半平面（左右两侧与背后都算安全）——与原 MeleeFrontUnsafe 一致。
            float const projection = dx * cosf(source->GetOrientation()) + dy * sinf(source->GetOrientation());
            if (!live.spell) return projection > 0.0f;
            float const distance = std::sqrt(distanceSq);
            return (projection > 0.0f && distance <= bot->GetCombinedCombatReach(source, true) + 1.0f)
                || ai::cleave::ConeBlocks(bot, source, distance, projection / distance);
        }
    }

    uint8 RoleMask(Player* bot)
    {
        if (!bot)
            return DODGE_ALL;
        if (PlayerbotAI::IsTank(bot))
            return DODGE_TANK;
        if (PlayerbotAI::IsHeal(bot))
            return DODGE_HEALER;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (ai && ai->IsMelee(bot))
            return DODGE_MELEE;
        return DODGE_RANGED;
    }

    uint8 EffectiveDodgeRoles(Player* bot, Hazard const& value)
    {
        uint8 const roles = value.dodgeRoles ? value.dodgeRoles : uint8(DODGE_ALL);
        if (value.kind == HazardKind::GroundAoe && value.spell == 34133 && bot && bot->GetMapId() == 550
            && ai::alar::MeleeWindow(SourceUnit(bot, value)))
            // Ember Blast only fires on death. Kiting a healthy Ember here
            // overrides the handoff and leads its victim away from the collector.
            return 0;
        if (value.kind == HazardKind::EnemyBuffGround)
        {
            WorldObject* source = bot && bot->IsInWorld() ? (value.source.IsDynamicObject()
                ? static_cast<WorldObject*>(bot->GetMap()->GetDynamicObject(value.source))
                : static_cast<WorldObject*>(SourceUnit(bot, value))) : nullptr;
            return source && (source->GetTypeId() != TYPEID_UNIT || static_cast<Unit*>(source)->HasAura(value.spell))
                && enemyground::TankRadius(bot, source, 0.0f) > 0.0f ? uint8(DODGE_TANK) : 0;
        }
        if (value.kind != HazardKind::SelfAuraAoe)
            return roles;

        Unit* source = SourceUnit(bot, value);
        if (!source || !source->IsAlive() || !source->IsInWorld() || !source->IsInMap(bot)
            || !source->HasAura(value.spell))
            return 0;

        // The live Eagle snapshot already excluded the one safe fixate.
        if (source->GetEntry() == 24136 && value.spell == 43120) return DODGE_ALL;

        // Only the tank holds Phoenix Burn. All damage dealers and healers
        // leave its area; melee may wait safely for the egg instead of chasing.
        if (source->GetMapId() == 585 && source->GetEntry() == 24674 && value.spell == 44197)
            return roles & ~DODGE_TANK;

        // A mobile damage aura follows the pack during pickup and tank swaps.
        // All tanks can enter it. Keep separate route obstacles (fire pillars,
        // strider fear) and stationary emitters subject to their own rules.
        if (source->IsCreature() && PlayerbotAI::IsTank(bot) && !ai::botmove::IsGroundObstacle(bot, value))
        {
            if (!source->hasUnitState(UNIT_STAT_NO_COMBAT_MOVEMENT))
                return roles & ~DODGE_TANK;

            // A scripted charge can suspend combat movement over an existing
            // chase. A creature with combat movement disabled and no chase
            // remains a stationary source.
            for (MovementGenerator const* movement : *source->GetMotionMaster())
                if (movement->GetMovementGeneratorType() == CHASE_MOTION_TYPE
                    && static_cast<ChaseMovementGenerator const*>(movement)->GetCurrentTarget())
                    return roles & ~DODGE_TANK;
        }
        return roles;
    }

    bool Dodges(Player* bot, Hazard const& value)
    {
        float const reach = Reach(value);
        if (!std::isfinite(reach) || reach <= 0.0f || reach > MaxEscapeRange)
            return false;
        return (EffectiveDodgeRoles(bot, value) & RoleMask(bot)) != 0;
    }

    float Reach(Hazard const& value)
    {
        switch (value.kind)
        {
            // 这三个来源的 radius 已经含 combat reach / 余量（与原实现一致），不再叠加。
            case HazardKind::IdleMobCircle:
            case HazardKind::FrontCone:
            case HazardKind::PlayerAura:
                return value.radius;
            // Ground AoE adds its exit threshold exactly once.  The effective
            // centre radius already includes the bot body (GetCenterRadius);
            // the old +2.0 was a second, larger threshold and made the edge
            // look dangerous while the same inflated radius blocked the escape.
            case HazardKind::GroundAoe:
                return value.radius + 1.0f;
            default:
                return value.radius + HAZARD_MARGIN;
        }
    }

    uint32 WarningRemaining(Player* bot, Hazard const& value)
    {
        if (!bot || !bot->IsInWorld() || value.kind != HazardKind::GroundAoe) return 0;
        if (value.impactAtMs)
        {
            uint32 const remaining = value.impactAtMs - bot->GetMap()->GetCurrentMSTime();
            return remaining < 0x80000000u ? remaining : 0;
        }
        if (value.warning.clock == WarningClock::None) return 0;
        Creature* source = bot->GetMap()->GetCreature(value.source);
        if (!source || !source->IsAlive() || !source->IsInWorld() || !source->IsInMap(bot)) return 0;
        SpellAuraHolder const* aura = value.warning.aura ? source->GetSpellAuraHolder(value.warning.aura) : nullptr;
        if (value.warning.aura && !aura) return 0;
        if (value.warning.clock == WarningClock::AuraExpiry)
        {
            if (!aura || aura->GetAuraDuration() <= 0) return 0;
            uint32 const duration = uint32(aura->GetAuraDuration());
            uint64 const pending = uint64(bot->GetMap()->GetCurrentUpdateDiff())
                + WorldTimer::getMSTimeDiff(WorldTimer::tickTime(), WorldTimer::getMSTime());
            return pending < duration ? duration - uint32(pending) : 0;
        }
        if (value.warning.clock != WarningClock::ScriptForecast) return 0;
        Creature* clock = value.warning.source.IsEmpty() ? source : bot->GetMap()->GetCreature(value.warning.source);
        if (!clock || !clock->IsAlive() || !clock->IsInWorld() || !clock->IsInMap(bot)) return 0;
        CreatureAI* script = dynamic_cast<CreatureAI*>(clock->AI());
        uint32 remaining = 0;
        return script && script->GetSpellCastForecast(value.spell, remaining) ? remaining : 0;
    }

    bool HazardBlocks(Player* bot, Hazard const& value, float x, float y, float z)
    {
        if (!bot || !bot->IsInWorld())
            return false;
        if (!Dodges(bot, value))
            return false;
        if (value.expiresAt && time(nullptr) > time_t(value.expiresAt))
            return false;

        float const reach = Reach(value);
        float const dx = x - value.x;
        float const dy = y - value.y;
        float const dz = z - value.z;
        switch (value.kind)
        {
            case HazardKind::CastAoe:
                // 原 castavoid::SafeAt：3D 平方距离 <= (rule.radius + leeway + bot 身位 + 2.0)
                return dx * dx + dy * dy + dz * dz <= reach * reach;
            case HazardKind::PlayerAura:
                // 原 TickAuraSeparation::separated()：与队友的 3D 距离
                return dx * dx + dy * dy + dz * dz <= reach * reach;
            case HazardKind::IdleMobCircle:
                // 原 SafeFromIdleHostiles：`Dist2d < safe`（严格小于）
                return dx * dx + dy * dy < reach * reach;
            case HazardKind::FrontCone:
                return FrontConeBlocks(bot, value, SourceUnit(bot, value), x, y);
            case HazardKind::SelfAuraAoe:
                if (value.spell == 43120)
                    if (Unit* source = SourceUnit(bot, value); source && source->GetEntry() == 24136)
                        return ai::zuljin::VortexPathNear(source, x, y, reach,
                            2000 + bot->GetMap()->GetCurrentUpdateDiff());
                return dx * dx + dy * dy <= reach * reach;
            case HazardKind::GroundAoe:
            case HazardKind::ScriptPoint:
            default:
                // 原 partypos::SafeFromHazards：2D 平方距离 <= HazardAvoidanceRadius
                return dx * dx + dy * dy <= reach * reach;
        }
    }

    bool CastHazard(Player* bot, Unit* source, uint32 spell, float radius, Hazard& out)
    {
        if (!bot || !source || vexallus::IsOverload(source, spell))
            return false;
        if (ai::shareddamage::IsSharedSpell(source->GetMapId(), source->GetEntry(), spell))
            return false;
        // 原 castavoid::AvoidanceRadius()：rule.radius + 移动余量 + bot 身位（+2.0 由 Reach 补）
        float const leeway = source->IsMoving() && !source->IsWalking() ? AOE_LEEWAY : 0.0f;
        out = Hazard();
        out.kind = HazardKind::CastAoe;
        out.source = source->GetObjectGuid();
        out.spell = spell;
        out.x = source->GetPositionX();
        out.y = source->GetPositionY();
        out.z = source->GetPositionZ();
        out.radius = radius + leeway + bot->GetObjectBoundingRadius();
        return std::isfinite(Reach(out)) && Reach(out) <= MaxEscapeRange;
    }

    bool PeerHazard(Player* bot, Player* peer, uint32 aura, float radius, float margin, Hazard& out)
    {
        if (!bot || !peer || peer == bot)
            return false;
        if (!peer->IsAlive() || !peer->IsInWorld() || !peer->IsInMap(bot))
            return false;
        out = Hazard();
        out.kind = HazardKind::PlayerAura;
        out.source = peer->GetObjectGuid();
        out.spell = aura;
        out.x = peer->GetPositionX();
        out.y = peer->GetPositionY();
        out.z = peer->GetPositionZ();
        out.radius = radius + peer->GetCombatReach() + margin;
        return true;
    }

    // Use the same native pull radius when choosing a post and routing to it.
    static float StationaryClearance(Player* bot, Unit* unit)
    {
        if (!unit->IsCreature() || unit->IsMoving() || !static_cast<Creature*>(unit)->CanAggro() || !bot->CanAttack(unit)) return 0.0f;
        float const radius = unit->GetAttackDistance(bot);
        return radius > 0.0f ? radius + ai::botmove::MoveOptions{}.tolerance : 0.0f;
    }

    bool IdleMobHazard(Player* bot, Unit* unit, Hazard& out)
    {
        if (!unit || !unit->IsInWorld() || !unit->IsAlive() || unit->IsInCombat()
            || !ai::pullback::NeedsAggroClearance(unit)
            || ai::pullback::AdmittedEncounterApproach(bot, unit)
            || unit == ai::pullback::AdmittedApproachTarget(bot))
            return false;
        out = Hazard();
        out.kind = HazardKind::IdleMobCircle;
        out.source = unit->GetObjectGuid();
        out.x = unit->GetPositionX();
        out.y = unit->GetPositionY();
        out.z = unit->GetPositionZ();
        out.radius = unit->GetCombatReach() + IDLE_MOB_MARGIN;
        if (bot && !bot->IsInCombat() && bot->GetMap()->IsDungeon())
            out.radius = std::max(out.radius, StationaryClearance(bot, unit));
        return true;
    }

    bool FrontConeHazard(Player* bot, Unit* enemy, Hazard& out)
    {
        if (!bot || !enemy || PlayerbotAI::IsTank(bot) || !enemy->IsInMap(bot)
            || !enemy->IsAlive() || !bot->CanAttackSpell(enemy)
            || !enemy->IsInCombat() || enemy->GetVictim() == bot)
            return false;
        out = Hazard();
        out.kind = HazardKind::FrontCone;
        out.source = enemy->GetObjectGuid();
        out.x = enemy->GetPositionX();
        out.y = enemy->GetPositionY();
        out.z = enemy->GetPositionZ();
        out.radius = bot->GetCombinedCombatReach(enemy, true) + 1.0f;
        // 只有非坦克角色受这条约束（原实现里坦克根本不进 MeleeFrontUnsafe）。
        out.dodgeRoles = uint8(DODGE_MELEE | DODGE_RANGED | DODGE_HEALER);
        if (ai::cleave::Apply(bot, enemy, out)) return true;
        // Unlearned sources retain the existing default/encounter exemptions.
        // An observed lethal cleave is explicit evidence of a dangerous front.
        if ((enemy->GetMapId() == 532 && enemy->GetEntry() == 17225 && nightbane::Active(bot))
            || (enemy->GetMapId() == vexallus::MapId && enemy->GetEntry() == vexallus::PureEnergy)
            || !ai::PossibleAttackTargetsValue::IsMeleeAttacker(enemy, /*ignoreCurrentCast=*/true)) return false;
        return true;
    }

    uint32 BuildStoredHazards(Player* bot, std::list<Hazard>& out)
    {
        if (!bot)
            return 0;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (!ai)
            return 0;
        AiObjectContext* ctx = ai->GetAiObjectContext();
        if (!ctx)
            return 0;
        Value<std::list<HazardPosition>>* value = ctx->GetValue<std::list<HazardPosition>>("hazards");
        if (!value)
            return 0;

        uint32 count = 0;
        for (HazardPosition const& entry : value->Get())
        {
            if (entry.first.getMapId() != bot->GetMapId())
                continue;
            out.push_back(entry.info);
            ++count;
        }
        return count;
    }

    uint32 BuildHazards(Player* bot, std::list<Hazard>& out, uint8 kinds)
    {
        uint32 count = 0;
        if (!bot || !bot->IsInWorld())
            return 0;

        // ---- 3 / 3b / 4 / 5：注册型来源。注册方已经按 kind 打了标签
        //      （AoeValues: GroundAoe/SelfAuraAoe；DungeonTriggers: ScriptPoint），
        //      这里只做 "ai::Hazard -> hazard::Hazard" 的一次转换。
        if (kinds & (KindBit(HazardKind::GroundAoe) | KindBit(HazardKind::SelfAuraAoe)
            | KindBit(HazardKind::ScriptPoint) | KindBit(HazardKind::EnemyBuffGround)))
            count += BuildStoredHazards(bot, out);
        if (kinds & (KindBit(HazardKind::GroundAoe) | KindBit(HazardKind::ScriptPoint)))
            count += ai::magtheridon::AppendHazards(bot, out, kinds);

        // ---- 2：点名光环（只有光环持有者自己把队友当危险源）----
        if (kinds & KindBit(HazardKind::PlayerAura))
        {
            aurahazard::Rule rule;
            if (aurahazard::Active(bot, &rule) && bot->GetGroup())
            {
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Hazard h;
                    if (!PeerHazard(bot, ref->getSource(), rule.aura, rule.radius, rule.margin, h))
                        continue;
                    out.push_back(h);
                    ++count;
                }
            }
        }

        // ---- 6：近战正面锥（原 MeleeFrontUnsafe 的候选集：40 码内敌对单位）----
        if (kinds & KindBit(HazardKind::FrontCone))
        {
            std::list<Unit*> hostiles;
            MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, 40.0f);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(hostiles, check);
            Cell::VisitAllObjects(bot, searcher, 40.0f);
            for (Unit* enemy : hostiles)
            {
                Hazard h;
                if (!FrontConeHazard(bot, enemy, h))
                    continue;
                if (std::any_of(out.begin(), out.end(), [&](Hazard const& stored)
                    { return stored.kind == HazardKind::FrontCone && stored.source == h.source; })) continue;
                out.push_back(h);
                ++count;
            }
        }

        // ---- 7：未参战怪仇恨圈（原 ScanHostiles(bot, 80)）----
        if (kinds & KindBit(HazardKind::IdleMobCircle))
        {
            std::list<Unit*> hostiles;
            MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, 80.0f);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(hostiles, check);
            Cell::VisitAllObjects(bot, searcher, 80.0f);
            for (Unit* unit : hostiles)
            {
                Hazard h;
                if (!IdleMobHazard(bot, unit, h))
                    continue;
                out.push_back(h);
                ++count;
            }
        }

        // ---- 1：castavoid 的活读条（候选集与 castavoid::Tick 一致：victim / 队友 victim / 80 码扫描）----
        if ((kinds & KindBit(HazardKind::CastAoe)) && bot->IsInCombat())
        {
            std::vector<castavoid::Rule> const rules = castavoid::Rules(bot->GetMapId());
            if (!rules.empty())
            {
                std::vector<castavoid::Threat> threats;
                std::set<ObjectGuid> seen;
                auto consider = [&](Unit* source)
                {
                    castavoid::AddCastSource(bot, source, rules, seen, threats);
                };
                consider(bot->GetVictim());
                if (Group* group = bot->GetGroup())
                    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* member = ref->getSource();
                        if (member && member->IsAlive() && member->IsInMap(bot))
                            consider(member->GetVictim());
                    }
                std::list<Unit*> hostiles;
                MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, 80.0f);
                MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(hostiles, check);
                Cell::VisitAllObjects(bot, searcher, 80.0f);
                for (Unit* source : hostiles)
                    consider(source);

                for (castavoid::Threat const& threat : threats)
                {
                    Hazard h;
                    if (!CastHazard(bot, threat.source, threat.rule.spell, threat.rule.radius, h))
                        continue;
                    out.push_back(h);
                    ++count;
                }
            }
        }

        return count;
    }

    bool IsHazardSafe(Player* bot, float x, float y, float z)
    {
        std::list<Hazard> hazards;
        BuildHazards(bot, hazards);
        for (Hazard const& h : hazards)
            if (HazardBlocks(bot, h, x, y, z))
                return false;
        return true;
    }

    bool SafeFromStoredHazards(Player* bot, float x, float y, bool applyEncounterPolicy)
    {
        return !bot || SafeFromStoredHazardsAt(bot, x, y, bot->GetPositionZ(), applyEncounterPolicy);
    }

    bool SafeFromStoredHazardsAt(Player* bot, float x, float y, float z, bool applyEncounterPolicy)
    {
        if (!bot)
            return true;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (!ai)
            return true;
        AiObjectContext* ctx = ai->GetAiObjectContext();
        if (!ctx)
            return true;
        Value<std::list<HazardPosition>>* value = ctx->GetValue<std::list<HazardPosition>>("hazards");
        if (!value)
            return true;
        auto const hazards=value->Get();
        bool const soaking=applyEncounterPolicy
            && std::any_of(hazards.begin(),hazards.end(),[](HazardPosition const& zone)
                {return zone.info.kind==HazardKind::GroundAoe && zone.info.spell==30129;})
            && nightbane::SoaksCharredEarth(bot);
        for (HazardPosition const& entry : hazards)
        {
            if (entry.first.getMapId() != bot->GetMapId())
                continue;
            if (soaking && entry.info.kind==HazardKind::GroundAoe && entry.info.spell==30129)
                continue;
            if (HazardBlocks(bot, entry.info, x, y, z))
                return false;
        }
        return true;
    }

    std::vector<Hazard> CurrentHazards(Player* bot)
    {
        std::vector<Hazard> result;
        if (!bot)
            return result;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (!ai)
            return result;
        AiObjectContext* ctx = ai->GetAiObjectContext();
        if (!ctx)
            return result;
        Value<std::list<HazardPosition>>* value = ctx->GetValue<std::list<HazardPosition>>("hazards");
        if (!value)
            return result;
        for (HazardPosition const& entry : value->Get())
            if (entry.first.getMapId() == bot->GetMapId())
                result.push_back(entry.info);
        return result;
    }

    bool SafeFromIdleHostiles(Player* bot, float x, float y, std::list<Unit*> const& idle)
    {
        if (bot && !ai::pullback::PositionSafe(bot, x, y, bot->GetPositionZ()))
            return false;
        float const z = bot ? bot->GetPositionZ() : 0.0f;
        for (Unit* unit : idle)
        {
            Hazard h;
            if (!IdleMobHazard(bot, unit, h))
                continue;
            if (HazardBlocks(bot, h, x, y, z))
                return false;
        }
        return true;
    }

    bool MeleeFrontUnsafe(Player* bot, Unit* enemy, float x, float y)
    {
        Hazard h;
        if (!FrontConeHazard(bot, enemy, h))
            return false;
        return FrontConeBlocks(bot, h, enemy, x, y);
    }

    bool AuraSeparationSafe(Player* bot, uint32 aura, float radius, float margin,
                            float x, float y, float z)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetGroup())
            return true;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Hazard h;
            if (!PeerHazard(bot, ref->getSource(), aura, radius, margin, h))
                continue;
            if (HazardBlocks(bot, h, x, y, z))
                return false;
        }
        return true;
    }
}


namespace ai::botmove
{
    using Point=G3D::Vector3;
    bool HazardPathCache::Unchanged(Player* bot,std::vector<hazard::Hazard> const& current) const
    {
        // Healing coverage and the tank's projected facing depend on live units.
        if(nightbane::MainTank(bot))return false;
        if(spline!=bot->movespline->GetId() || bot->movespline->Finalized()
            || map!=bot->GetMapId() || instance!=bot->GetInstanceId())return false;
        size_t index=0;auto const now=time(nullptr);
        for(auto const& zone:current)
        {
            if(!hazard::Dodges(bot,zone) || (zone.expiresAt && now>time_t(zone.expiresAt)))continue;
            // These predicates also depend on live facing, cover or projected
            // vortex motion, beyond the stored center/radius snapshot.
            // Idle detection also changes with stealth, facing and door state.
            if (zone.kind == hazard::HazardKind::IdleMobCircle) return false;
            if(zone.kind==hazard::HazardKind::FrontCone || zone.kind==hazard::HazardKind::CastAoe
                || (zone.kind==hazard::HazardKind::SelfAuraAoe && zone.spell==43120))return false;
            if(index==hazards.size())return false;
            auto const& old=hazards[index++];
            if(zone.kind!=old.kind || !(zone.source==old.source) || zone.spell!=old.spell
                || zone.x!=old.x || zone.y!=old.y || zone.z!=old.z || zone.radius!=old.radius)return false;
        }
        return index==hazards.size();
    }
    void HazardPathCache::Remember(Player* bot,std::vector<hazard::Hazard> const& current)
    {
        hazards.clear();auto const now=time(nullptr);
        for(auto const& zone:current)
            if(hazard::Dodges(bot,zone) && (!zone.expiresAt || now<=time_t(zone.expiresAt)))hazards.push_back(zone);
        spline=bot->movespline->GetId();map=bot->GetMapId();instance=bot->GetInstanceId();
    }

    thread_local IdleSight* IdleSight::active = nullptr;
    thread_local bool IdleSight::screening = false;

    Unit* IdleSight::Mover(Player* owner)
    {
        return active && active->bot == owner && active->pet ? active->pet : owner;
    }

    IdleObserver::IdleObserver(Player* player, Unit* source, Point const& origin, float range)
        : bot(player), mob(source), center(origin), radius(range)
    {
        if (mob && mob->IsCreature() && mob->AI())
            radius = std::min(radius, mob->GetAttackDistance(IdleSight::Mover(bot)));
        else
            mob = nullptr; // Coordinate-only obstacles keep their geometric check.
    }

    IdleObserver::IdleObserver(Player* player, hazard::Hazard const& zone)
        : IdleObserver(player, hazard::SourceUnit(player, zone), Point(zone.x, zone.y, zone.z), hazard::Reach(zone))
    {
    }

    bool IdleObserver::Detects(Point const& point) const
    {
        if (radius <= 0.f || (point - center).squaredLength() > radius * radius) return false;
        if (!mob) return true;
        float const facing = mob->GetOrientation();
        bool const checkLos = !IdleSight::screening;
        auto* plan = IdleSight::active;
        if (plan && plan->bot == bot && checkLos)
            for (auto const& s : plan->samples)
                if (s.mob == mob && s.center == center && s.point == point && s.facing == facing)
                    return s.detected;
        Unit* mover = IdleSight::Mover(bot);
        bool const detected = mob->AI()->CanDetectOrAttackAt(mover,
            ::Position(center.x, center.y, center.z, facing),
            ::Position(point.x, point.y, point.z, mover->GetOrientation()), checkLos);
        if (plan && plan->bot == bot && checkLos)
            plan->samples.push_back({mob, center, point, facing, detected});
        return detected;
    }

    bool RouteHazardBlocks(Player* bot,hazard::Hazard const& zone,float x,float y,float z)
    {
        if(!hazard::HazardBlocks(bot,zone,x,y,z))return false;
        if (zone.kind == hazard::HazardKind::IdleMobCircle)
            return IdleObserver(bot, zone).Detects(Point(x, y, z));
        if(zone.kind==hazard::HazardKind::CastAoe)
            for(auto const& rule:castavoid::Rules(bot->GetMapId()))
                if(rule.spell==zone.spell && rule.cover)
                    if(Unit* source=bot->GetPlayerbotAI()->GetUnit(zone.source))
                        if(castavoid::SpellCovered(bot,{source,rule},x,y,z))return false;
        return true;
    }
    static hazard::Hazard const* BlockingZone(Player* bot,std::vector<hazard::Hazard> const& hazards,Point const& point)
    {
        for(auto const& zone:hazards)
            if(RouteHazardBlocks(bot,zone,point.x,point.y,point.z))return &zone;
        return nullptr;
    }
    bool OutsideHazards(Player* bot,std::vector<hazard::Hazard> const& hazards,Point const& point)
    {
        return !BlockingZone(bot,hazards,point);
    }

    // Only log a failed request, not every rejected edge of the waypoint
    // search. Capture the actual blocking sample without replaying LOS tests.
    struct RouteRefusal
    {
        hazard::Hazard const* zone = nullptr;
        Point probe{0.f,0.f,0.f};

        bool Blocked(hazard::Hazard const& z,Point const& p)
        {
            zone=&z;
            probe=p;
            return false;
        }

        bool Report(Player* bot,char const* reason,Point const& from,Point const& goal) const
        {
            if (!bot || !sPlayerbotAIConfig.simMode || !PlayerbotAI::PullAdmissionTraceEnabled()) return false;
            static thread_local std::map<uint32,uint32> last;
            uint32 const now=WorldTimer::getMSTime();
            uint32& stamp=last[bot->GetGUIDLow()];
            if (stamp && WorldTimer::getMSTimeDiff(stamp,now)<1000) return false;
            stamp=now ? now : 1;
            sLog.outString("[ROUTE-REFUSED] ms=%u map=%u inst=%u bot=%s guid=%u reason=%s from=%.2f,%.2f,%.2f goal=%.2f,%.2f,%.2f probe=%.2f,%.2f,%.2f kind=%d source=" UI64FMTD " spell=%u obstacle=%.2f,%.2f,%.2f reach=%.2f xy=%.2f",
                now,bot->GetMapId(),bot->GetInstanceId(),bot->GetName(),bot->GetGUIDLow(),reason,
                from.x,from.y,from.z,goal.x,goal.y,goal.z,probe.x,probe.y,probe.z,
                zone ? int(zone->kind) : -1,zone ? zone->source.GetRawValue() : uint64(0),zone ? zone->spell : 0u,
                zone ? zone->x : 0.f,zone ? zone->y : 0.f,zone ? zone->z : 0.f,
                zone ? hazard::Reach(*zone) : 0.f,zone ? std::hypot(probe.x-zone->x,probe.y-zone->y) : -1.f);
            return false;
        }
    };
    namespace
    {
        bool NativeHazardLeg(Player* bot,Point const& start,Point const& end,Movement::PointsArray& path,
            bool* complete=nullptr)
        {
            PathFinder finder(bot,true);
            pullback::MovementRoom(bot).Apply(finder);
            if(!finder.calculate(start,end,false) || !finder.IsPathExecutable())return false;
            if(complete)*complete=finder.IsPathComplete();
            else if(!finder.IsPathComplete())return false;
            path=finder.getPath();return true;
        }
        // Relative offsets are identical for every runner. Order once, then
        // skip the disk that cannot possibly contain an exit from all pools.
        Movement::PointsArray SporeGrid(Player* bot,std::vector<hazard::Hazard> const& hazards,uint32 cursor)
        {
            IdleSight::Screen screen;
            static auto const offsets=[] {
                Movement::PointsArray points;
                for (int x=-48;x<=48;x+=3)
                    for (int y=-48;y<=48;y+=3)
                        if ((x || y) && x*x+y*y<=48*48) points.emplace_back(float(x),float(y),0.f);
                std::sort(points.begin(),points.end(),[](Point const& a,Point const& b) {
                    return a.squaredLength()<b.squaredLength();
                });
                return points;
            }();
            Point const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            std::vector<pointgrid::Circle> pools;
            auto const room=pullback::MovementRoom(bot);
            float depth=0.f;
            unsigned covering=0;
            auto const now=time(nullptr);
            for (auto const& zone:hazards)
            {
                if (zone.kind!=hazard::HazardKind::GroundAoe || zone.spell!=vashj::ToxicSpores
                    || (zone.expiresAt && now>time_t(zone.expiresAt)) || !hazard::Dodges(bot,zone)) continue;
                float const dx=zone.x-start.x,dy=zone.y-start.y,r=hazard::Reach(zone);
                pools.push_back({dx,dy,r});
                if (dx*dx+dy*dy<=r*r) ++covering;
                depth=std::max(depth,r-std::sqrt(dx*dx+dy*dy));
            }
            auto it=std::lower_bound(offsets.begin(),offsets.end(),depth*depth,
                [](Point const& p,float d){return p.squaredLength()<d;});
            Movement::PointsArray nodes;
            // Keep shortest exits first. Within one ring, prefer less time
            // in overlapping pools without adding any path searches.
            auto exposure=[&](Point const& d) {
                float const length2=d.squaredLength();
                float cost=0.f;
                for (auto const& c:pools)
                {
                    float const dot=d.x*c.x+d.y*c.y;
                    float const cross=d.x*c.y-d.y*c.x;
                    float const disc=length2*c.radius*c.radius-cross*cross;
                    if (disc<=0.f) continue;
                    float const span=std::sqrt(disc);
                    cost+=std::max(0.f,std::min(length2,dot+span)-std::max(0.f,dot-span));
                }
                return cost;
            };
            auto add=[&](Point const& d) {
                Point p=start+d;
                if (!room.Allows(p.x,p.y)
                    || !partypos::TerrainOK(bot->GetMap(),start.z,p.x,p.y,p.z)
                    || !OutsideHazards(bot,hazards,p)) return;
                nodes.push_back(p);
            };
            std::vector<std::pair<float,Point>> ring;
            while (it!=offsets.end() && nodes.size()<=size_t(cursor)+1)
            {
                float const length2=it->squaredLength();
                ring.clear();
                do
                {
                    Point const& d=*it++;
                    if (std::any_of(pools.begin(),pools.end(),[&](pointgrid::Circle const& c) {
                        float const dx=d.x-c.x,dy=d.y-c.y;
                        return dx*dx+dy*dy<=c.radius*c.radius;
                    })) continue;
                    if (covering<2) add(d);
                    else ring.emplace_back(0.f,d);
                } while (covering>=2 && it!=offsets.end() && it->squaredLength()==length2);
                if (ring.size()>1)
                {
                    for (auto& candidate:ring) candidate.first=exposure(candidate.second);
                    std::stable_sort(ring.begin(),ring.end(),[](auto const& a,auto const& b){return a.first<b.first;});
                }
                for (auto const& candidate:ring)
                {
                    add(candidate.second);
                    if (nodes.size()>size_t(cursor)+1) break;
                }
            }
            return nodes;
        }

        Movement::PointsArray LocalHazardWaypoints(Player* bot,std::vector<hazard::Hazard> const& hazards, bool spores=false)
        {
            IdleSight::Screen screen;
            if(nightbane::MainTank(bot))
            {
                auto nodes=nightbane::NavigationPoints(bot);
                nodes.erase(std::remove_if(nodes.begin(),nodes.end(),[&](Point const& p)
                    {return !OutsideHazards(bot,hazards,p);}),nodes.end());
                return nodes;
            }
            Movement::PointsArray nodes;
            // Sample where this player can run in half/one second. Ground
            // and live hazard checks are cheap; only shortlisted points
            // enter native navigation below.
            float const speed=bot->GetSpeed(MOVE_RUN);
            if(!std::isfinite(speed) || speed<=0.0f)return nodes;
            // Stacked Eagle winds can cover both short rings on the arena
            // side of a wall. Keep the same path-query budget and ordering.
            // A full spore pool can cover both short rings. Search from the
            // player outwards rather than sampling every pool in the room.
            unsigned rings = spores ? 6u : 2u;
            unsigned const directions = spores ? 12u : 16u;
            bool const eagle = bot->GetMapId() == 568 && ai::zuljin::Eagle(bot);
            if (eagle)
            {
                unsigned overlap = 0;
                for (auto const& zone : hazards)
                    if (zone.kind == hazard::HazardKind::SelfAuraAoe && zone.spell == ai::zuljin::VortexAura
                        && RouteHazardBlocks(bot, zone, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())
                        && ++overlap == 2)
                    {
                        rings = 3;
                        break;
                    }
            }
            for(unsigned step=1;step<=rings;++step)
                for(unsigned i=0;i<directions;++i)
                {
                    float const angle=float(i)*2.0f*M_PI_F/float(directions);
                    float const distance=(spores ? 4.f : speed*0.5f)*float(step);
                    Point point(bot->GetPositionX()+distance*std::cos(angle),
                        bot->GetPositionY()+distance*std::sin(angle),bot->GetPositionZ());
                    if (!partypos::TerrainOK(bot->GetMap(), point.z, point.x, point.y, point.z)) continue;
                    // Outside the deck, terrain queries can hit the ground below.
                    // Don't spend the only escape probe on that lower floor.
                    if (eagle)
                    {
                        bool const onDeck = bot->GetPositionY() >= ai::zuljin::EagleEntries[2].y
                            && point.y >= ai::zuljin::EagleEntries[2].y;
                        // The bridge slopes down to the deck. Allow its descent,
                        // but not a drop steeper than the horizontal probe length.
                        if (point.z < bot->GetPositionZ() - (onDeck ? 1.0f : distance)) continue;
                    }
                    if (OutsideHazards(bot, hazards, point)) nodes.push_back(point);
                }
            return nodes;
        }
        Movement::PointsArray HazardWaypoints(Player* bot,std::vector<hazard::Hazard> const& hazards)
        {
            IdleSight::Screen screen;
            if(nightbane::MainTank(bot)) return LocalHazardWaypoints(bot,hazards);
            Movement::PointsArray nodes;
            for(auto const& zone:hazards)
                for(unsigned i=0;i<16;++i)
                {
                    float const angle=float(i)*2.0f*M_PI_F/16.0f;
                    float const radius=(hazard::Reach(zone)+0.5f)/std::cos(M_PI_F/16.0f);
                    Point point(zone.x+radius*std::cos(angle),zone.y+radius*std::sin(angle),zone.z);
                    if(partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,point.z)
                        && OutsideHazards(bot,hazards,point))nodes.push_back(point);
                }
            return nodes;
        }
    }
    bool HazardChecksRoute(hazard::Hazard const& zone)
    {
        using Kind=hazard::HazardKind;
        // Janalai's bomb grid is a delayed explosion: cross it to reach the
        // selected gap. Its destination remains subject to ordinary admission.
        if(zone.kind==Kind::GroundAoe && zone.spell==42630)return false;
        return zone.kind==Kind::GroundAoe || zone.kind==Kind::SelfAuraAoe
            || zone.kind==Kind::ScriptPoint || zone.kind==Kind::IdleMobCircle;
    }

    bool IsGroundObstacle(Player* bot, hazard::Hazard const& zone)
    {
        // Zul'jin's fire column is a passive, stationary summon. Include
        // its circle in the path search, not just in the final route check.
        bool const pillar = zone.kind == hazard::HazardKind::SelfAuraAoe
            && zone.spell == ai::zuljin::PillarTrigger && bot && bot->GetMapId() == 568;
        bool const strider = zone.kind == hazard::HazardKind::SelfAuraAoe
            && zone.spell == ai::vashj::PanicPeriodic && bot && bot->GetMapId() == ai::vashj::MapId;
        return (zone.kind == hazard::HazardKind::GroundAoe || zone.kind == hazard::HazardKind::IdleMobCircle || pillar || strider)
            && zone.warning.clock == hazard::WarningClock::None && HazardChecksRoute(zone)
            && (zone.spell != 30129 || !nightbane::MayCrossCharredEarth(bot));
    }

    // Check continuous runs inside the actual attack radius, not individual
    // navmesh vertices. A hidden closest point says nothing about the approach
    // around a corner. Interior probes must lie on the polyline, not its chord.
    bool ClearsIdleObserver(IdleObserver const& observer, Movement::PointsArray const& path,
        Point* blocked, bool allowInitialExit)
    {
        float const r2 = observer.radius * observer.radius;
        if (observer.radius <= 0.f || path.size() < 2) return true;
        float first = -1.f, last = 0.f, nearest = 0.f, best = 0.f;
        auto at = [&](float index)
        {
            size_t const i = std::min(size_t(index), path.size() - 2);
            return path[i] + (path[i + 1] - path[i]) * (index - float(i));
        };
        auto exposed = [&](Point const& p)
        {
            if (!observer.Detects(p)) return false;
            if (blocked) *blocked = p;
            return true;
        };
        auto clear = [&]()
        {
            if (first < 0.f) return true;
            if (exposed(at(nearest))) return false;
            if (first == last) return true;

            // Use distance along the actual polyline: vertices can bunch up
            // on either side of a turn. Never interpolate across a corner.
            Point const entry = at(first), exit = at(last);
            float span = 0.f;
            for (float i = first; i < last; )
            {
                float const next = std::min(last, std::floor(i) + 1.f);
                span += (at(next) - at(i)).length();
                i = next;
            }
            // A straight, level crossing with disjoint body heights normally
            // needs just the interior closest ray. Never extend an endpoint
            // shadow to the rest of a leg, or a single ray around a corner.
            if (observer.mob && nearest > first && nearest < last
                && std::fabs(entry.z - exit.z) < 0.01f && span - (exit - entry).length() < 0.01f
                && (std::max(entry.z, exit.z) + IdleSight::Mover(observer.bot)->GetCollisionHeight() < observer.center.z
                    || std::min(entry.z, exit.z) > observer.center.z + observer.mob->GetCollisionHeight()))
                return true;

            float remaining = 0.5f * span;
            for (float i = first; i < last; )
            {
                float const next = std::min(last, std::floor(i) + 1.f);
                Point const a = at(i), delta = at(next) - a;
                float const length = delta.length();
                if (length > 0.f && remaining <= length)
                    return !exposed(a + delta * (remaining / length));
                remaining -= length;
                i = next;
            }
            return true;
        };
        bool exiting = (path.front() - observer.center).squaredLength() <= r2
            && observer.Detects(path.front());
        for (size_t i = 0; i + 1 < path.size(); ++i)
        {
            Point const from = path[i] - observer.center, delta = path[i + 1] - path[i];
            float const length2 = delta.squaredLength();
            if (length2 <= 1e-8f) continue;
            float const heading = from.dot(delta);
            if (exiting && (allowInitialExit || heading >= 0.f) && from.squaredLength() <= r2) continue;
            exiting = false;
            float const t = std::clamp(-heading / length2, 0.f, 1.f);
            float const d2 = (from + delta * t).squaredLength();
            if (d2 > r2) continue;
            float const projection = -heading / length2;
            auto half = [&]() { return std::sqrt(std::max(0.f, projection * projection
                + (r2 - from.squaredLength()) / length2)); };
            if (first < 0.f)
            {
                first = from.squaredLength() <= r2 ? float(i) : float(i) + std::clamp(projection - half(), 0.f, t);
                best = r2;
            }
            if (d2 <= best) { best = d2; nearest = float(i) + t; }
            last = float(i + 1);
            if ((path[i + 1] - observer.center).squaredLength() > r2)
            {
                last = float(i) + std::clamp(projection + half(), t, 1.f);
                if (!clear()) return false;
                first = -1.f;
            }
        }
        return clear();
    }

    static bool ClearsGroundObstacle(Player* bot, hazard::Hazard const& zone, Movement::PointsArray const& path, Point* blocked=nullptr)
    {
        if (zone.kind == hazard::HazardKind::IdleMobCircle)
            return ClearsIdleObserver(IdleObserver(bot, zone), path, blocked);
        float const radius = hazard::Reach(zone);
        float const squared = radius * radius;
        Point const center(zone.x, zone.y, 0.f);
        for (size_t i = 1; i < path.size(); ++i)
        {
            Point from = path[i - 1] - center;
            Point delta = path[i] - path[i - 1];
            from.z = delta.z = 0.f;
            float const length = delta.squaredLength();
            if (length <= 1e-8f) continue;
            float const heading = from.dot(delta);
            if (from.squaredLength() <= squared)
            {
                if (heading < 0.f)
                {
                    if (blocked) *blocked=path[i-1];
                    return false;
                }
            }
            else if (heading < 0.f && (from + delta * std::min(1.f, -heading / length)).squaredLength() <= squared)
            {
                if (blocked) *blocked=path[i-1]+(path[i]-path[i-1])*std::min(1.f,-heading/length);
                return false;
            }
        }
        return true;
    }

    // A continuous floor effect can surround its victim with overlapping
    // circles. Preserve every unrelated obstacle, including incoming impacts.
    // Use the same XY radii as HazardBlocks for planning and admission.
    enum class FloorZone : uint8 { Ignore, Separate, Connected };
    static std::vector<FloorZone> ExitField(Player* bot,std::vector<hazard::Hazard> const& hazards,Point const& start)
    {
        auto persistent=[](hazard::Hazard const& zone) {
            return zone.kind==hazard::HazardKind::GroundAoe && !zone.impactAtMs
                && zone.warning.clock==hazard::WarningClock::None && HazardChecksRoute(zone);
        };
        // Most requests start outside. Only expand a field from an active contact.
        auto seed=std::find_if(hazards.begin(),hazards.end(),[&](hazard::Hazard const& zone) {
            return persistent(zone) && RouteHazardBlocks(bot,zone,start.x,start.y,start.z);
        });
        if (seed==hazards.end()) return {};
        auto const now=time(nullptr);
        std::vector<FloorZone> inside(hazards.size());
        std::vector<size_t> connected{size_t(seed-hazards.begin())};
        for (size_t i=0;i<hazards.size();++i)
        {
            auto const& zone=hazards[i];
            if (persistent(zone) && (!zone.expiresAt || now<=time_t(zone.expiresAt)) && hazard::Dodges(bot,zone))
                inside[i]=FloorZone::Separate;
        }
        inside[connected.front()]=FloorZone::Connected;
        for (size_t k=0;k<connected.size();++k)
        {
            auto const& a=hazards[connected[k]];
            for (size_t i=0;i<hazards.size();++i)
            {
                if (inside[i]!=FloorZone::Separate) continue;
                auto const& b=hazards[i];
                float const dx=a.x-b.x, dy=a.y-b.y, r=hazard::Reach(a)+hazard::Reach(b);
                if (dx*dx+dy*dy>r*r) continue;
                inside[i]=FloorZone::Connected;
                connected.push_back(i);
            }
        }
        return inside;
    }

    static bool CheckRoute(Player* bot,std::vector<hazard::Hazard> const& hazards,Movement::PointsArray const& path,RouteRefusal& refusal)
    {
        IdleSight sight(bot);
        if(path.empty() || !pullback::MovementRoom(bot).AllowsPath(path))return false;
        // Keep native exit paths when a hazard appeared under the actor. The
        // obstacle-aware search can also choose a new route if this exit fails.
        if (!OutsideHazards(bot, hazards, path.front()))
        {
            if (!OutsideHazards(bot, hazards, path.back())) return false;
            // Exiting one hazard must not enter an idle pack or another missile's landing circle.
            auto const field=ExitField(bot,hazards,path.front());
            for (size_t i=0;i<hazards.size();++i)
            {
                auto const& zone=hazards[i];
                bool const separate=!field.empty() && field[i]==FloorZone::Separate;
                bool const missile = zone.impactAtMs && hazard::Dodges(bot, zone)
                    && !RouteHazardBlocks(bot, zone, path.front().x, path.front().y, path.front().z);
                if ((separate || missile || zone.kind == hazard::HazardKind::IdleMobCircle)
                    && !ClearsGroundObstacle(bot, zone, path, &refusal.probe))
                    return refusal.Blocked(zone,refusal.probe);
            }
            return true;
        }
        auto const now = time(nullptr);
        bool const crossCharred=std::any_of(hazards.begin(),hazards.end(),[](hazard::Hazard const& zone)
            {return zone.kind==hazard::HazardKind::GroundAoe && zone.spell==30129;})
            && nightbane::MayCrossCharredEarth(bot);
        for(auto const& zone:hazards)
        {
            if(!HazardChecksRoute(zone))continue;
            if (IsGroundObstacle(bot, zone))
            {
                if (hazard::Dodges(bot, zone) && (!zone.expiresAt || now <= time_t(zone.expiresAt))
                    && !ClearsGroundObstacle(bot, zone, path, &refusal.probe)) return refusal.Blocked(zone,refusal.probe);
                continue;
            }
            // Every Nightbane route may cross Charred Earth. The final
            // destination is still checked against every hazard by the caller.
            if(crossCharred && zone.kind==hazard::HazardKind::GroundAoe && zone.spell==30129)
            {
                if(RouteHazardBlocks(bot,zone,path.back().x,path.back().y,path.back().z))return false;
                continue;
            }
            bool outside=!RouteHazardBlocks(bot,zone,path.front().x,path.front().y,path.front().z);
            for(size_t i=1;i<path.size();++i)
            {
                auto const& a=path[i-1];auto const delta=path[i]-a;
                unsigned const samples=std::max(1u,unsigned(std::ceil(delta.length()/0.5f)));
                for(unsigned n=1;n<=samples;++n)
                {
                    auto const point=a+delta*(float(n)/float(samples));
                    bool const inside=RouteHazardBlocks(bot,zone,point.x,point.y,point.z);
                    if(inside && outside)return refusal.Blocked(zone,point);
                    // An unsafe origin may leave through the native prefix;
                    // after leaving, the route must never re-enter this hazard.
                    outside=outside || !inside;
                }
            }
            if(!outside || RouteHazardBlocks(bot,zone,path.back().x,path.back().y,path.back().z))return refusal.Blocked(zone,path.back());
        }
        return true;
    }
    bool HazardRouteSafe(Player* bot,std::vector<hazard::Hazard> const& hazards,Movement::PointsArray const& path)
    {
        RouteRefusal refusal;
        return CheckRoute(bot,hazards,path,refusal);
    }
    bool HazardPathSafe(Player* bot,std::vector<hazard::Hazard> const& hazards,Movement::PointsArray const& path,bool allowExit)
    {
        IdleSight sight(bot);
        (void)allowExit;
        if (path.empty() || !nightbane::RouteAllowed(bot,path)) return false;
        return OutsideHazards(bot,hazards,path.back()) && HazardRouteSafe(bot,hazards,path);
    }

    bool UsesGroundObstacles(Player* bot, std::vector<hazard::Hazard> const& hazards)
    {
        auto const now = time(nullptr);
        return std::any_of(hazards.begin(), hazards.end(), [&](hazard::Hazard const& zone)
        {
            return hazard::Dodges(bot, zone) && (!zone.expiresAt || now <= time_t(zone.expiresAt))
                && IsGroundObstacle(bot, zone);
        });
    }

    static bool FindGroundRouteImpl(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Point const& start, Point const& end, Movement::PointsArray& path, bool* complete, bool* needsWaypointDetour,
        Movement::PointsArray const* original = nullptr)
    {
        IdleSight sight(bot);
        path.clear();
        if (complete) *complete = false;
        if (needsWaypointDetour) *needsWaypointDetour = false;
        auto const room = pullback::MovementRoom(bot);
        if (!room.Allows(end.x, end.y))
            return RouteRefusal{nullptr,end}.Report(bot,room.pointFailure,start,end);
        // Detour still handles ordinary XY circles. Defer idle circles until
        // there is an actual route with terrain heights. Never cast rays from
        // Detour's grid or grant clearance based on the request chord.
        std::vector<hazard::Hazard const*> idle;
        std::vector<PathFinder::Obstacle> obstacles;
        bool needsOtherChecks = false;
        auto const field=ExitField(bot,hazards,start);
        auto const now = time(nullptr);
        for (size_t i=0;i<hazards.size();++i)
        {
            if (!field.empty() && field[i]==FloorZone::Connected) continue;
            auto const& zone=hazards[i];
            if (!hazard::Dodges(bot, zone) || (zone.expiresAt && now > time_t(zone.expiresAt))) continue;
            if (!IsGroundObstacle(bot, zone))
            {
                needsOtherChecks |= HazardChecksRoute(zone);
                // Include the current footprint during expansion. Keep the
                // time-dependent check for motion beyond that circle. A bot
                // already inside must retain the normal exit policy.
                if (zone.kind == hazard::HazardKind::SelfAuraAoe
                    && zone.warning.clock == hazard::WarningClock::None
                    && !RouteHazardBlocks(bot, zone, start.x, start.y, start.z))
                {
                    Point center(zone.x, zone.y, zone.z);
                    if (zone.spell == ai::zuljin::VortexAura)
                        if (Unit* source = hazard::SourceUnit(bot, zone); source && source->GetEntry() == 24136)
                            center = Point(source->GetPositionX(), source->GetPositionY(), source->GetPositionZ());
                    obstacles.push_back({center, hazard::Reach(zone)});
                }
                continue;
            }
            if (zone.kind == hazard::HazardKind::IdleMobCircle)
                idle.push_back(&zone);
            else
                obstacles.push_back({Point(zone.x, zone.y, zone.z), hazard::Reach(zone) + 0.05f});
        }
        RouteRefusal refusal{BlockingZone(bot,hazards,end),end};
        auto fail=[&](char const* reason) { return refusal.Report(bot,reason,start,end); };
        if (refusal.zone) return fail("destination");

        auto addBlockers = [&](Movement::PointsArray const& route)
        {
            bool blocked = false;
            for (auto const* zone : idle)
            {
                if (ClearsGroundObstacle(bot, *zone, route, &refusal.probe)) continue;
                refusal.zone=zone;
                blocked = true;
                Point const center(zone->x, zone->y, zone->z);
                float const radius = hazard::Reach(*zone) + 0.05f;
                if (std::none_of(obstacles.begin(), obstacles.end(), [&](PathFinder::Obstacle const& existing)
                    { return existing.center == center && existing.radius >= radius; }))
                    obstacles.push_back({center, radius});
            }
            return blocked;
        };
        if (original) addBlockers(*original);
        for (unsigned attempt = 0; attempt != 2; ++attempt)
        {
            PathFinder finder(IdleSight::Mover(bot), true);
            room.Apply(finder);
            if (!finder.CalculateAvoiding(start, end, obstacles)) return fail("navmesh");
            if (!finder.IsPathExecutable()) return fail("unexecutable");
            if (!complete && !finder.IsPathComplete()) return fail("incomplete");
            auto const& route = finder.getPath();
            if (route.empty()) return fail("empty");
            refusal={nullptr,route.back()};
            if (!complete && (route.back() - end).length() > 1.f) return fail("endpoint-error");
            if (!room.AllowsPath(route)) return fail(room.pathFailure);
            if (!nightbane::RouteAllowed(bot, route)) return fail("nightbane");
            if ((refusal.zone=BlockingZone(bot,hazards,route.back()))) return fail("projected-destination");
            // A detour can expose a different pack. Recheck its actual points
            // and allow at most one additional bounded native search.
            size_t const previousCount = obstacles.size();
            if (addBlockers(route))
            {
                if (obstacles.size() == previousCount) return fail("idle-repeat");
                continue;
            }
            if (needsOtherChecks && !CheckRoute(bot, hazards, route, refusal))
            {
                if (!needsWaypointDetour) return fail("native-crossing");
                *needsWaypointDetour = true;
                return false;
            }
            if (complete) *complete = finder.IsPathComplete();
            path = route;
            return true;
        }
        return fail("idle-detour");
    }

    bool FindGroundRoute(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Point const& start, Point const& end, Movement::PointsArray& path, bool* complete)
    {
        return FindGroundRouteImpl(bot, hazards, start, end, path, complete, nullptr);
    }

    bool RouteAroundHazards(Player* bot,std::vector<hazard::Hazard> const& hazards,Movement::PointsArray& path,bool escape,HazardRouteQuery const& query)
    {
        IdleSight sight(bot);
        if(path.size()<2)return false;
        RouteRefusal refusal{nullptr,path.back()};
        auto fail=[&](char const* reason) { return refusal.Report(bot,reason,path.front(),path.back()); };
        auto const room = pullback::MovementRoom(bot);
        if (!room.Allows(path.back().x, path.back().y)) return fail(room.pointFailure);
        if (!nightbane::RouteAllowed(bot,path)) return fail("nightbane");
        if ((refusal.zone=BlockingZone(bot,hazards,path.back()))) return fail("destination");
        // Only damaging/aggro hazards constrain intermediate native legs. LOS,
        // heading and coverage apply once, to the final actual destination.
        std::vector<hazard::Hazard> routeHazards;
        for(auto const& zone:hazards)if(HazardChecksRoute(zone))routeHazards.push_back(zone);
        if(CheckRoute(bot,routeHazards,path,refusal))return true;
        bool const nativeObstacles = !query && (UsesGroundObstacles(bot, routeHazards) || !room.AllowsPath(path));
        if (nativeObstacles)
        {
            Point const start = path.front(), end = path.back();
            Movement::PointsArray alternate;
            bool needsWaypointDetour;
            if (FindGroundRouteImpl(bot, hazards, start, end, alternate, nullptr, &needsWaypointDetour, &path))
            {
                path.swap(alternate);
                return true;
            }
            // Only try waypoints if a native route exists but it crosses a
            // hazard that the native obstacle query cannot represent.
            if (!needsWaypointDetour) return false;
        }
        for(hazard::Hazard const& zone:hazards)
            if(RouteHazardBlocks(bot,zone,path.back().x,path.back().y,path.back().z))
                return RouteRefusal{&zone,path.back()}.Report(bot,"waypoint-destination",path.front(),path.back());
        // A visibility graph supplies detour waypoints; every selected edge is
        // then generated by the native navmesh and rechecked as a full polyline.
        Movement::PointsArray nodes{path.front(),path.back()};
        auto waypoints=HazardWaypoints(bot,routeHazards);
        for (auto const& waypoint : waypoints)
            if (room.Allows(waypoint.x, waypoint.y)) nodes.push_back(waypoint);
        std::set<std::pair<size_t,size_t>> blocked;
        for(unsigned attempt=0;attempt<3;++attempt)
        {
            std::vector<float> costs(nodes.size(),std::numeric_limits<float>::max());
            std::vector<size_t> previous(nodes.size(),nodes.size()); std::vector<bool> used(nodes.size(),false);
            costs[0]=0.0f;
            for(size_t step=0;step<nodes.size();++step)
            {
                IdleSight::Screen screen;
                size_t pick=nodes.size();
                for(size_t i=0;i<nodes.size();++i)if(!used[i] && (pick==nodes.size() || costs[i]<costs[pick]))pick=i;
                if(pick==nodes.size() || costs[pick]==std::numeric_limits<float>::max() || pick==1)break;
                used[pick]=true;
                for(size_t next=1;next<nodes.size();++next)
                {
                    if(used[next] || next==pick || blocked.count({pick,next}) || !HazardRouteSafe(bot,routeHazards,{nodes[pick],nodes[next]}))continue;
                    float const cost=costs[pick]+(nodes[next]-nodes[pick]).length();
                    if(cost<costs[next]){costs[next]=cost;previous[next]=pick;}
                }
            }
            if(previous[1]==nodes.size())break;
            std::vector<size_t> order{1};
            while(order.back()!=0)order.push_back(previous[order.back()]);
            std::reverse(order.begin(),order.end());
            Movement::PointsArray route{nodes[0]}; bool valid=true;
            for(size_t i=1;i<order.size();++i)
            {
                Movement::PointsArray leg;
                auto const& next = nodes[order[i]];
                bool const calculated = nativeObstacles ? FindGroundRoute(bot, hazards, route.back(), next, leg)
                    : (query ? query(route.back(), next, leg) : NativeHazardLeg(bot, route.back(), next, leg));
                if(!calculated || leg.size()<2 || (leg.front()-route.back()).length()>1.0f
                    || (leg.back()-nodes[order[i]]).length()>1.0f
                    || !HazardRouteSafe(bot,routeHazards,leg))
                {blocked.insert({order[i-1],order[i]});valid=false;break;}
                route.insert(route.end(),leg.begin()+1,leg.end());
            }
            if(!valid || !HazardPathSafe(bot,hazards,route,escape))continue;
            path=std::move(route);return true;
        }
        return fail("no-detour");
    }
    static HazardEscape EscapeFromHazardsImpl(Player* bot,std::vector<hazard::Hazard> const& hazards,
        HazardPathAdmission const& admits,HazardEscapeSearch const& search,HazardEscapeBudget* budget)
    {
        IdleSight sight(bot);
        if(!bot)return HazardEscape::NotNeeded;
        auto& movement = combatmovement::StateOf(bot);
        auto& cached = movement.escapeHazards;
        auto& motion=*bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion,search.owner);
        auto settled=[&](HazardEscape result)
        {
            if (result == HazardEscape::Moving || result == HazardEscape::Deferred)
                movement.escapeCastTick = WorldTimer::tickTime();
            if(budget && result != HazardEscape::Deferred){budget->Release(bot->GetGUIDLow());cached.searchCursor=0;}
            return result;
        };
        if(!bot->movespline->Finalized() && motion.OwnsBotMovement(search.owner))
        {
            if(!admits && cached.Unchanged(bot,hazards))return settled(HazardEscape::Moving);
            auto const& spline=bot->movespline->_Spline();
            Movement::PointsArray remaining{bot->movespline->ComputePosition()};
            for(int32 i=bot->movespline->GetRawPathIndex()+1;i<=spline.last();++i)remaining.push_back(spline.getPoint(i));
            // A valid escape finishes before the original request resumes. This
            // is validation of the issued suffix, with no new path query.
            if(HazardPathSafe(bot,hazards,remaining) && (!admits || admits(remaining)))
            {cached.Remember(bot,hazards);return settled(HazardEscape::Moving);}
            motion.StopOwnedBotMovement(search.owner);
        }
        Point const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        if(OutsideHazards(bot,hazards,start))return settled(HazardEscape::NotNeeded);
        if(!motion.CanChangeMovement() || !bot->GetPlayerbotAI()->CanMove())return settled(HazardEscape::Blocked);
        if(budget ? !budget->Take(bot->GetGUIDLow(),WorldTimer::tickTime()) : !movementplanning::Frame::Allowed())
            return settled(HazardEscape::Deferred);
        bool const spores = bot->GetMapId()==ai::vashj::MapId &&
            std::any_of(hazards.begin(),hazards.end(),[&](auto const& zone) {
                return zone.kind==hazard::HazardKind::GroundAoe && zone.spell==ai::vashj::ToxicSpores
                    && RouteHazardBlocks(bot,zone,start.x,start.y,start.z);
            });
        bool const sporeGrid=spores && budget && !search.towards;
        auto nodes=nightbane::MainTank(bot)?nightbane::NavigationPoints(bot)
            :sporeGrid ? SporeGrid(bot,hazards,cached.searchCursor)
            :(search.localDirections || spores) ? LocalHazardWaypoints(bot,hazards,spores) : HazardWaypoints(bot,hazards);
        hazard::Hazard const* current=nullptr;
        if(search.towards)
            for(auto const& zone:hazards)
                if(RouteHazardBlocks(bot,zone,start.x,start.y,start.z)
                    && (!current || std::hypot(start.x-zone.x,start.y-zone.y)
                        <std::hypot(start.x-current->x,start.y-current->y)))current=&zone;
        bool const platformWind = search.localDirections && bot->GetMapId() == 568
            && start.y >= ai::zuljin::EagleEntries[2].y && std::any_of(hazards.begin(), hazards.end(),
                [](auto const& zone) { return zone.kind == hazard::HazardKind::SelfAuraAoe
                    && zone.spell == ai::zuljin::VortexAura; });
        float const stride = platformWind ? bot->GetSpeed(MOVE_RUN) * 0.5f : 0.0f;
        bool const bridge = search.localDirections && ai::zuljin::PreferBridgeInterior(bot);
        auto preferred=[&](Point const& point)
        {
            if (bridge && !ai::zuljin::InsideBridgeTurn(point.y)) return false;
            return !current || (point.x-current->x)*(search.towards->x-current->x)
                +(point.y-current->y)*(search.towards->y-current->y)>=0.0f;
        };
        auto ring = [&](Point const& p)
        {
            float const dx = p.x - start.x, dy = p.y - start.y;
            return std::lround((dx * dx + dy * dy) / (stride * stride));
        };
        auto const room = pullback::MovementRoom(bot);
        if (room.contains && !sporeGrid)
            nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](Point const& p) {
                return !room.Allows(p.x, p.y);
            }), nodes.end());
        bool const orderedSearch=sporeGrid || nightbane::OrderEscapePoints(bot,nodes);
        if(!orderedSearch)
            std::sort(nodes.begin(),nodes.end(),[&](Point const& a,Point const& b)
            {
                if(preferred(a)!=preferred(b))return preferred(a);
                if (stride > 0.0f)
                {
                    // Keep the half-second rings in order. Prefer knockback room
                    // to a marginally shorter route on the same ring.
                    auto const ra = ring(a), rb = ring(b);
                    if (ra != rb) return ra < rb;
                    float const pa = ai::zuljin::PlatformEdgePenalty(a.x, a.y);
                    float const pb = ai::zuljin::PlatformEdgePenalty(b.x, b.y);
                    if (pa != pb) return pa < pb;
                }
                return (a-start).squaredLength()<(b-start).squaredLength();
            });
        if(nodes.empty())return settled(HazardEscape::Blocked);
        size_t const first=(budget || search.maxQueries)?cached.searchCursor%nodes.size():0;
        // The endpoint is clear, but two equal-length exits can spend very
        // different amounts of time crossing the same projected vortex lanes.
        // Refine only the first tier on the platform. Never rewind a retry.
        if (!first && !orderedSearch && stride > 0.0f && nodes.size() > 1)
        {
            // Keep seats with full knockback room separate from the outer
            // two-yard bands. Never trade an interior step for a wall step.
            auto band = [](Point const& p) { return std::ceil(ai::zuljin::PlatformEdgePenalty(p.x, p.y) / 2.0f); };
            auto const& lead = nodes.front();
            auto best = nodes.begin();
            unsigned least = std::numeric_limits<unsigned>::max();
            for (auto it = nodes.begin(); it != nodes.end() && least; ++it)
            {
                if (preferred(*it) != preferred(lead) || ring(*it) != ring(lead) || band(*it) != band(lead)) break;
                unsigned hits = 0;
                for (auto const& zone : hazards)
                {
                    if (zone.kind != hazard::HazardKind::SelfAuraAoe || zone.spell != ai::zuljin::VortexAura) continue;
                    for (unsigned i = 1; i < 4 && hits < least; ++i)
                    {
                        Point const p = start + (*it - start) * (0.25f * i);
                        if (RouteHazardBlocks(bot, zone, p.x, p.y, p.z)) ++hits;
                    }
                }
                if (hits < least) { best = it; least = hits; }
            }
            if (best != nodes.begin()) std::rotate(nodes.begin(), best, best + 1);
        }
        bool const nativeObstacles = UsesGroundObstacles(bot, hazards);
        uint32 queries=0;
        for(size_t i=0;i<nodes.size() && (!search.maxQueries || queries<search.maxQueries);++i)
        {
            size_t const index=(first+i)%nodes.size();
            auto const& end=nodes[index];
            if(budget || search.maxQueries)cached.searchCursor=uint32((index+1)%nodes.size());
            if(!OutsideHazards(bot,hazards,end))
                continue;
            ++queries;
            Movement::PointsArray path;
            bool complete=true;
            bool const found = nativeObstacles && !nightbane::MainTank(bot)
                ? FindGroundRoute(bot, hazards, start, end, path, budget ? &complete : nullptr)
                : NativeHazardLeg(bot, start, end, path, budget ? &complete : nullptr);
            if(found && path.size()>=2
                && (!complete || (path.back()-end).length()<=1.0f)
                && HazardPathSafe(bot,hazards,path) && (!admits || admits(path)))
            {
                PathOptions options;
                options.complete=complete;
                options.admits=[&](Movement::PointsArray const& points){return HazardPathSafe(bot,hazards,points) && (!admits || admits(points));};
                HazardRouteValidationScope validation(budget?bot:nullptr);
                if(MoveAlongPath(bot,path,options))
                {
                    // The movement owner and the spline launch can still veto a planned path.
                    bot->InterruptNonMeleeSpells(false);
                    // A successful non-budget dodge ends this direction search.
                    if (platformWind) cached.searchCursor = 0;
                    cached.Remember(bot,hazards);return settled(HazardEscape::Moving);
                }
            }
            if(budget)
            {
                // Try the existing collision-checked jump after ground probes
                // fail. Judge its actual landing, including short native jumps.
                if((index+1)%3==0 && JumpTo(bot,end.x,end.y,end.z,false,
                    [&](WorldPosition const& landing,std::vector<WorldPosition> const& arc)
                    {
                        auto jump=Movement::PointsArray{start};
                        for(auto const& point:arc)jump.emplace_back(point.getX(),point.getY(),point.getZ());
                        // JumpAction settles the impact on the floor. A prop can
                        // support the feet without connecting to a walkable tile.
                        float z = landing.getZ();
                        if (!landing.isInWater())
                        {
                            z += 0.5f;
                            bot->UpdateAllowedPositionZ(landing.getX(), landing.getY(), z);
                            WorldPosition mesh(bot->GetMapId(), landing.getX(), landing.getY(), z);
                            if (!mesh.ClosestCorrectPoint(0.5f, 1.0f, bot->GetInstanceId())
                                || std::hypot(mesh.getX() - landing.getX(), mesh.getY() - landing.getY()) > 0.5f
                                || std::fabs(mesh.getZ() - z) > 1.0f) return false;
                        }
                        jump.emplace_back(landing.getX(),landing.getY(),z);
                        return HazardPathSafe(bot,hazards,jump) && (!admits || admits(jump));
                    }))return settled(HazardEscape::Moving);
                return cached.searchCursor ? settled(HazardEscape::Deferred) : HazardEscape::Blocked;
            }
        }
        return HazardEscape::Blocked;
    }

    HazardEscape EscapeFromHazards(Player* bot,std::vector<hazard::Hazard> const& hazards,
        HazardPathAdmission const& admits,HazardEscapeSearch const& search)
    {
        return EscapeFromHazardsImpl(bot,hazards,admits,search,nullptr);
    }

    HazardEscape EscapeFromHazards(Player* bot,std::vector<hazard::Hazard> const& hazards,
        HazardEscapeBudget& budget,HazardPathAdmission const& admits,HazardEscapeSearch const& search)
    {
        return EscapeFromHazardsImpl(bot,hazards,admits,search,&budget);
    }
    static std::vector<hazard::Hazard> CollectRouteHazards(Player* bot, Movement::PointsArray const* path)
    {
        std::list<hazard::Hazard> hazards;
        auto const idle = hazard::KindBit(hazard::HazardKind::IdleMobCircle);
        hazard::BuildHazards(bot, hazards, hazard::HAZARD_KIND_ALL & ~idle);
        std::vector<hazard::Hazard> result(hazards.begin(), hazards.end());
        pullback::AppendRouteObstacles(bot, path, result);
        if (bot && bot->GetMapId() == ai::vashj::MapId)
            ai::vashj::AppendRouteObstacles(bot, result);
        if(auto provider=ExtraRouteHazards())
        {
            auto extra=provider(bot);result.insert(result.end(),extra.begin(),extra.end());
        }
        if(auto required=RequiredRouteHazard())
            result.erase(std::remove_if(result.begin(),result.end(),[&](hazard::Hazard const& zone)
                {return !required(bot,zone);}),result.end());
        if(nightbane::SoaksCharredEarth(bot))
            result.erase(std::remove_if(result.begin(),result.end(),[](hazard::Hazard const& zone)
                {return zone.kind==hazard::HazardKind::GroundAoe && zone.spell==30129;}),result.end());
        // A front cone is a facing/positioning constraint, not a route
        // obstacle: crossing or briefly entering it while moving must not
        // reject the whole route. Keep it in the live hazard snapshot for
        // MeleeFrontUnsafe, but never let it constrain a route endpoint.
        result.erase(std::remove_if(result.begin(),result.end(),[](hazard::Hazard const& zone)
            {return zone.kind==hazard::HazardKind::FrontCone;}),result.end());
        return result;
    }
    std::vector<hazard::Hazard> RouteHazards(Player* bot)
    {
        return CollectRouteHazards(bot, nullptr);
    }

    // Report one XY overlap per decision category, including routes now
    // admitted. A rejection-only trace would lose the cross-floor cases.
    static void AuditIdleRoute(Player* bot, std::vector<hazard::Hazard> const& hazards, Movement::PointsArray const& path)
    {
        if (bot->GetMapId() != 532 || !std::getenv("BOT_KARA_AUDIT")) return;
        static thread_local std::map<uint32, std::array<uint32, 2>> logged;
        auto& last = logged[bot->GetGUIDLow()];
        uint32 const now = WorldTimer::getMSTime();
        for (auto const& zone : hazards)
        {
            if (zone.kind != hazard::HazardKind::IdleMobCircle || !hazard::Dodges(bot, zone)) continue;
            float const radius = hazard::Reach(zone);
            bool const blocked = RouteHazardBlocks(bot, zone, path.back().x, path.back().y, path.back().z)
                || !ClearsGroundObstacle(bot, zone, path);
            uint32& stamp = last[blocked];
            if (stamp && WorldTimer::getMSTimeDiff(stamp, now) < 2000) continue;
            // Geometry only: a visible probe can differ from this nearest point.
            for (size_t i = 1; i < path.size(); ++i)
            {
                Point const delta = path[i] - path[i - 1];
                Point offset = Point(zone.x, zone.y, zone.z) - path[i - 1];
                Point direction = delta;
                if (!blocked) offset.z = direction.z = 0.f;
                float const length2 = direction.squaredLength();
                float const heading = offset.dot(direction);
                if (blocked && heading <= 0.f && i + 1 < path.size()) continue;
                float const t = length2 > 1e-8f ? std::clamp(heading / length2, 0.f, 1.f) : 0.f;
                if ((offset - direction * t).squaredLength() > radius * radius) continue;
                Point const probe = path[i - 1] + delta * t;
                float const xy = std::hypot(probe.x - zone.x, probe.y - zone.y);
                stamp = now ? now : 1;
                sLog.outError("[KARA-IDLE-ROUTE] tick=%u inst=%u guid=%u source=" UI64FMTD " blocked=%u segment=%u radius=%.2f xy=%.2f dz=%.2f probe=%.2f,%.2f,%.2f obstacle=%.2f,%.2f,%.2f",
                    now, bot->GetInstanceId(), bot->GetGUIDLow(), zone.source.GetRawValue(), uint32(blocked), uint32(i),
                    radius, xy, probe.z - zone.z, probe.x, probe.y, probe.z, zone.x, zone.y, zone.z);
                break;
            }
        }
    }

    bool PlanGroundRoute(Unit& unit,Movement::MoveSplineInitArgs& args)
    {
        Player* bot=unit.IsPlayer()?static_cast<Player*>(&unit):nullptr;
        Pet* pet = nullptr;
        if (unit.GetObjectGuid().IsPet())
        {
            pet = static_cast<Pet*>(&unit);
            if (pet->getPetType() != HUNTER_PET) return true;
            Unit* owner = pet->GetOwner();
            if (!owner || !owner->IsPlayer() || !owner->IsInWorld() || !owner->IsInMap(pet)) return true;
            bot = static_cast<Player*>(owner);
            if (bot->getClass() != CLASS_HUNTER || bot->GetPet() != pet) return true;
        }
        if(!bot || !bot->GetPlayerbotAI() || bot->isRealPlayer()
            || unit.hasUnitState(UNIT_STAT_CONFUSED|UNIT_STAT_FLEEING|UNIT_STAT_PROPELLED)
            || args.path.size()<2 || (args.path.back()-args.path.front()).squaredLength()<0.0001f)return true;
        if(!pet && nightbane::MainTank(bot))
        {
            Point destination;
            if(!nightbane::SnapDestination(bot,args.path.back(),destination))return false;
            if((destination-args.path.back()).squaredLength()>0.01f)
            {
                if(HazardRouteValidationScope::OnlyFor(bot))return false;
                if(!NativeHazardLeg(bot,args.path.front(),destination,args.path))return false;
                args.pathOrigin=Movement::PathOrigin::Navmesh;
                args.pathPointIds.clear();args.pathCycleSize=0;args.cyclicPathStart=1;
                args.flags.cyclic=false;args.flags.enter_cycle=false;
            }
        }
        IdleSight sight(bot, pet);
        std::vector<hazard::Hazard> hazards;
        if (pet)
        {
            // Share pull permissions, not the hunter's positioning or spell duties.
            pullback::AppendRouteObstacles(bot, &args.path, hazards);
            if (hazards.empty()) return true;
        }
        else
        {
            hazards = CollectRouteHazards(bot, &args.path);
            AuditIdleRoute(bot, hazards, args.path);
        }
        if(HazardPathSafe(bot,hazards,args.path))return true;
        if(!pet && HazardRouteValidationScope::OnlyFor(bot))return false;
        if(!RouteAroundHazards(bot,hazards,args.path))return false;
        // A long detour can enter cells outside the original corridor.
        if (bot->GetMap()->IsDungeon())
        {
            std::vector<hazard::Hazard> nearby;
            pullback::AppendRouteObstacles(bot, &args.path, nearby);
            if (!HazardPathSafe(bot, nearby, args.path))
            {
                // One fresh plan from the original feet with both corridors'
                // obstacles. Never publish a path into a third unverified pack.
                auto expanded = hazards;
                expanded.insert(expanded.end(), nearby.begin(), nearby.end());
                if (!RouteAroundHazards(bot, expanded, args.path)) return false;
                nearby.clear();
                pullback::AppendRouteObstacles(bot, &args.path, nearby);
                if (!HazardPathSafe(bot, nearby, args.path)) return false;
            }
        }
        args.pathOrigin=Movement::PathOrigin::Navmesh;
        args.pathPointIds.clear();args.pathCycleSize=0;args.cyclicPathStart=1;
        args.flags.cyclic=false;args.flags.enter_cycle=false;
        return true;
    }
}
