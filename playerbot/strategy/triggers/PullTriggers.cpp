
#include "playerbot/playerbot.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PullbackSafety.h"
#include "PullTriggers.h"
#include "playerbot/strategy/values/PositionValue.h"

using namespace ai;

bool PullStartTrigger::IsActive()
{
    PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->IsPullPendingToStart())
    {
        Unit* target = strategy->GetTarget();
        if (!target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot))
        {
            strategy->ReportStatus("无法继续拉怪：目标已失效或离开当前地图，请重发 pull。", true);
            strategy->ClearFeedback();
        }
        else if (ai->HasStrategy("stay", ai->GetState())
            && (bot->GetDistance(target) > strategy->GetRange() || !bot->IsWithinLOSInMap(target, true)))
            strategy->ReportStatus("暂未接近：stay 原地待命指令限制了移动。");
        else if (bot->IsNonMeleeSpellCasted(true, false, true))
            strategy->ReportStatus("暂未起手：当前施法尚未结束。");
    }
    return strategy && strategy->IsPullPendingToStart();
}

bool PullEndTrigger::IsActive()
{
    if (ai::pullback::Returning(bot))
        return false;
    const PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->HasPullStarted())
    {
        Unit* target = strategy->GetTarget();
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
