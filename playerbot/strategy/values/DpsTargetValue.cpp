
#include "playerbot/playerbot.h"
#include "DpsTargetValue.h"
#include "LeastHpTargetValue.h"

using namespace ai;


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
            && (!target || PossibleAttackTargetsValue::ThreatTier(marked, ai->GetBot())
                >= PossibleAttackTargetsValue::ThreatTier(target, ai->GetBot()))) return rti;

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
                && (!target || PossibleAttackTargetsValue::ThreatTier(focus, bot)
                    >= PossibleAttackTargetsValue::ThreatTier(target, bot)))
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
