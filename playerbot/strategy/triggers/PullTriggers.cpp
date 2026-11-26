
#include "playerbot/playerbot.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PullbackSafety.h"
#include "PullTriggers.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "Groups/Group.h"

using namespace ai;

bool PullApproachTrigger::IsActive()
{
    PullStrategy const* strategy = PullStrategy::Get(ai);
    return strategy && strategy->HasPendingManualPull() && !strategy->IsCloseBossPull()
        && !strategy->GetManualPullFailure();
}

bool PullStartTrigger::IsActive()
{
    const PullStrategy* strategy = PullStrategy::Get(ai);
    return strategy && strategy->IsPullPendingToStart() && !strategy->GetManualPullFailure();
}

bool PullEndTrigger::IsActive()
{
    const PullStrategy* strategy = PullStrategy::Get(ai);
    Unit* target = strategy ? strategy->GetTarget() : nullptr;
    if (target && target->GetTypeId() == TYPEID_UNIT && target->GetCombatManager().IsInEvadeMode())
        return true;
    if (strategy && strategy->GetManualPullFailure())
        return true;
    if (strategy && strategy->HasPullStarted() && !strategy->IsPullPendingToStart()
        && (!target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)))
        return true;
    // The explicit pull-and-return sequence ends at melee contact (or through
    // its own cancellation/timeout), rather than the ordinary ranged hold.
    if (strategy && strategy->IsPlayerPullback())
        return false;
    if (strategy && strategy->IsPullPendingToStart()
        && (strategy->HasPendingManualPull()
            || strategy->GetOpeningMode() != PullStrategy::OpeningMode::Automatic))
        return false;
    if (ai::pullback::Returning(bot))
        return false;
    if (strategy && strategy->HasPullStarted())
    {
        Unit* target = strategy->GetTarget();
        if (!strategy->IsPullPendingToStart() && (!target || !target->IsAlive()))
            return true;
        if (target)
        {
            // Check if the pull is taking too long
            const time_t secondsSincePullStarted = time(0) - strategy->GetPullStartTime();
            if (secondsSincePullStarted >= strategy->GetMaxPullTime())
            {
                return true;
            }
            else
            {
                // OnPullStarted clears the requester/pending flag, but keeps the
                // explicit opening mode until this pull ends. A ranged tank
                // opener waits for real melee contact with the pulled pack.
                if (strategy->GetOpeningMode() == PullStrategy::OpeningMode::Ranged && ai->IsTank(bot))
                {
                    if (!bot->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot))
                        return true;
                    auto inMelee = [&](Unit* enemy)
                    {
                        return enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                            && bot->CanReachWithMeleeAttack(enemy) && bot->IsWithinLOSInMap(enemy, true);
                    };
                    if (inMelee(target))
                        return true;
                    auto hasMeleeAttacker = [&](Player* member)
                    {
                        for (Unit* enemy : member->getAttackers())
                        {
                            // Actual melee damage to a teammate outranks waiting
                            // for the pack to reach this tank. Release Opening so
                            // the existing tank rescue can run this same update.
                            if (member != bot && !ai->IsTank(member) && enemy
                                && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(bot)
                                && enemy->GetVictim() == member
                                && enemy->hasUnitState(UNIT_STAT_MELEE_ATTACKING)
                                && enemy->CanReachWithMeleeAttack(member))
                                return true;
                            if (enemy && enemy->GetVictim() == member && inMelee(enemy))
                                return true;
                        }
                        return false;
                    };
                    // A caster may stay at range while its engaged pack reaches
                    // the tank. Only actual party attackers can release the hold.
                    if (hasMeleeAttacker(bot))
                        return true;
                    if (Group* group = bot->GetGroup())
                        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                        {
                            Player* mate = ref->getSource();
                            if (mate && mate != bot && mate->IsAlive() && mate->IsInWorld()
                                && mate->IsInMap(bot) && hasMeleeAttacker(mate))
                                return true;
                        }
                    return false;
                }

                float distanceToPullTarget = target->GetDistance(ai->GetBot());
                // sometimes creatures can reach slightly more than normal attack distance
                float creatureMeleeRange = ATTACK_DISTANCE + BASE_MELEERANGE_OFFSET + 1;

                if (distanceToPullTarget <= creatureMeleeRange || (target->IsNonMeleeSpellCasted(true) && target->IsInCombat()) || (secondsSincePullStarted >= 10 && target->GetTarget() != bot) || (ai->IsRanged(bot) && distanceToPullTarget <= ai->GetRange("spell")))
                {
                    if (ai->HasStrategy("pull back", BotState::BOT_STATE_COMBAT))
                    {
                        PositionMap& posMap = AI_VALUE(PositionMap&, "position");
                        PositionEntry pullPosition = posMap["pull"];
                        if (pullPosition.isSet())
                        {
                            distanceToPullTarget = bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z);
                            return distanceToPullTarget <= ai->GetRange("follow");
                        }
                    }

                    // Check if the pulled target has approached the bot
                    return true;
                }
            }
        }
    }

    return false;
}
