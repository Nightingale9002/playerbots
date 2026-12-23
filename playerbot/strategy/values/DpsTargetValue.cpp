
#include "playerbot/playerbot.h"
#include "DpsTargetValue.h"
#include "LeastHpTargetValue.h"
#include "playerbot/PartyPositionCoordinator.h"

using namespace ai;


bool FindDpsThreatTargetStrategy::SafeRearPoint(Player* bot, Unit* target, float& offset, float& x, float& y)
{
    float const reach = bot->GetCombinedCombatReach(target, true);
    offset = reach > 1.0f ? reach * 0.8f : 2.0f;
    x = target->GetPositionX() - std::cos(target->GetOrientation()) * offset;
    y = target->GetPositionY() - std::sin(target->GetOrientation()) * offset;
    return partypos::SafeFromHazards(bot, x, y);
}

int FindDpsThreatTargetStrategy::CompareDamagePriority(Unit* candidate, Unit* current) const
{
    Player* bot = ai->GetBot();
    int const priority = PossibleAttackTargetsValue::CompareFocusPriority(candidate, current, bot);
    if (priority || !current || !candidate || current == candidate
        || !ai->IsMelee(bot) || PlayerbotAI::IsTank(bot)) return priority;

    // Only break ties. Keep orders and threat tiers above safety, and safety
    // above retaining a victim whose approach was just rejected. No path queries.
    float offset, x, y;
    bool const nextSafe = SafeRearPoint(bot, candidate, offset, x, y);
    bool const currentSafe = SafeRearPoint(bot, current, offset, x, y);
    return int(nextSafe) - int(currentSafe);
}

ObjectGuid DpsTargetValue::Calculate()
{
    Player* bot = ai->GetBot();
    FindDpsThreatTargetStrategy strategy(ai);
    Unit* target = TargetValue::FindTarget(&strategy);
    if (target && PossibleAttackTargetsValue::IsSkullMarked(target, bot))
        return target->GetObjectGuid();

    ObjectGuid rti = RtiTargetValue::Calculate();
    if (Unit* marked = ai->GetUnit(rti))
        if (PossibleAttackTargetsValue::AllowsDamageTarget(marked, ai->GetBot())
            && PossibleAttackTargetsValue::ThreatTier(marked, bot) >= 0
            && (!target || PossibleAttackTargetsValue::CompareFocusPriority(marked, target, bot) >= 0)) return rti;

    // Tank pickup/taunt may briefly change its victim. That is not an order
    // for every DPS to drop its equally-ranked live target and run across mobs.
    if (target && (target == bot->GetVictim()
        || PossibleAttackTargetsValue::ThreatTier(target, bot) > 0))
        return target->GetObjectGuid();

    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsInWorld() || !member->IsAlive()
                || !member->IsInMap(bot) || !PlayerbotAI::IsTank(member)) continue;
            Unit* focus = member->GetVictim();
            if (focus && focus->IsAlive() && focus->IsInWorld() && focus->IsInMap(bot)
                && focus->GetTypeId() == TYPEID_UNIT && bot->CanAttack(focus)
                && PossibleAttackTargetsValue::AllowsDamageTarget(focus, bot)
                && PossibleAttackTargetsValue::ThreatTier(focus, bot) >= 0
                && (!target || strategy.CompareDamagePriority(focus, target) >= 0))
                return focus->GetObjectGuid();
        }
    return target ? target->GetObjectGuid() : ObjectGuid();
}

ObjectGuid DpsAoeTargetValue::Calculate()
{
    ObjectGuid rti = RtiTargetValue::Calculate();
    if (rti && PossibleAttackTargetsValue::AllowsDamageTarget(ai->GetUnit(rti), ai->GetBot())
        && PossibleAttackTargetsValue::ThreatTier(ai->GetUnit(rti), ai->GetBot()) >= 0) return rti;

    // AOE 也一样：优先把"会加血/可打断的施法怪"和"正在打队友的怪"拉进 AOE 范围。
    FindDpsThreatTargetStrategy strategy(ai);
    Unit* target = TargetValue::FindTarget(&strategy);
    return target ? target->GetObjectGuid() : ObjectGuid();
}
