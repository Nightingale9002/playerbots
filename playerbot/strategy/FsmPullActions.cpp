#include "playerbot/playerbot.h"
#include "FsmPullActions.h"
#include "DpsFsm.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/actions/ReachTargetActions.h"
#include "playerbot/strategy/triggers/PullTriggers.h"

bool ai::dpsfsm::TickPull(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsAlive() || !bot->IsInWorld() || bot->IsBeingTeleported())
        return false;
    PullStrategy* opening = PullStrategy::Get(ai);
    if (!opening || (!opening->IsPullPendingToStart() && !opening->HasPullStarted()
        && !opening->GetManualPullFailure()))
        return false;

    Event event("pull progress");
    PullEndAction finish(ai);
    if (!opening->RefreshManualPullOpener() || opening->GetManualPullFailure())
    {
        finish.Execute(event);
        return false;
    }
    // RequestPull sets the start clock before it emits a spell. Pending must
    // therefore be examined before treating HasPullStarted as an active opener.
    if (!opening->IsPullPendingToStart())
    {
        PullEndTrigger end(ai);
        if (end.IsActive())
        {
            finish.Execute(event);
            return false;
        }
        if (opening->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
            && !opening->IsPlayerPullback())
        {
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::ManualPull);
            return true;
        }
        return false;
    }

    Unit* target = opening->GetTarget();
    if (!target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
        || (target->GetTypeId() == TYPEID_UNIT && target->GetCombatManager().IsInEvadeMode()))
    {
        finish.Execute(event);
        return false;
    }
    if (IsTankCombatPickup(ai) && !opening->HasPendingPlayerOpening())
    {
        if (!ExecuteTankCombatPickup(ai, target))
            return true;
        return opening->IsPlayerPullback();
    }

    bool const managedOpening = opening->IsBossOpening(target) || opening->HasPendingManualPull();
    if (managedOpening && !CanExecutePreparedPull(ai, target))
    {
        // Preparation/entry can exceed a normal ranged pull's timeout. Preserve
        // that pending reservation, without restarting already-admitted casts.
        if (time(nullptr) - opening->GetPullStartTime() > 1)
            opening->RequestPull(target, true);
        return true;
    }
    // PullEndTrigger's contact/ranged conditions describe an emitted pull.
    // Before emission only the ordinary timeout may finish this reservation.
    if (!managedOpening && opening->HasPullStarted()
        && time(nullptr) - opening->GetPullStartTime() >= opening->GetMaxPullTime())
    {
        finish.Execute(event);
        return false;
    }
    if (ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true))
        return true;

    std::string const pre=opening->GetOpeningMode() == PullStrategy::OpeningMode::Push
        ? "" : opening->GetPreActionName();
    Action* prerequisite=pre.empty()?nullptr:ai->GetAiObjectContext()->GetAction(pre);
    bool const preUseful=prerequisite && prerequisite->isUseful();
    PullStartAction start(ai);
    ai->SetLastEvent(event);
    bool const prepared = start.Execute(event); // Also saves the pet's original reaction once.
    if (preUseful || ai->SkillIssuedThisTick())
    {
        if (prepared)
            ai->SetActionDuration(&start);
        return true;
    }

    // PullStart's successful no-op is not a successful opening. Continue the
    // explicit reach -> spell phases instead of relying on a queued continuer.
    ReachPullAction reach(ai);
    if (reach.isUseful())
    {
        if (static_cast<Action&>(reach).isPossible())
        {
            ai->SetLastEvent(event);
            if (reach.Execute(event))
                ai->SetActionDuration(&reach);
        }
        return true;
    }
    PullAction pull(ai);
    if (pull.isUseful() && pull.isPossible())
    {
        ai->SetLastEvent(event);
        if (pull.Execute(event))
            ai->SetActionDuration(&pull);
    }
    return true; // Failed native emission remains pending and retries next tick.
}
