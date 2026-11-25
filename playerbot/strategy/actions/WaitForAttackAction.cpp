#include "playerbot/playerbot.h"
#include "WaitForAttackAction.h"
#include "AttackAction.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/generic/CombatStrategy.h"
#include "MotionGenerators/MotionMaster.h"

using namespace ai;

bool ai::threatwait::Active(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || ai->IsTank(bot)
        || PlayerbotAI::IsHeal(bot) || dpsfsm::SkipEngine(bot->GetGUIDLow()))
        return false;

    Unit* target = bot->GetVictim();
    if (!target)
        target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
    return AttackAction::WaitingForTankThreat(ai, bot, target)
        || WaitForAttackStrategy::ShouldWait(ai)
        || (ai->HasStrategy("wait for attack", BotState::BOT_STATE_COMBAT)
            && AttackAction::ShouldControlThreat(ai, bot, target)
            && ai->GetAiObjectContext()->GetValue<bool>("will overaggro", "current target")->Get());
}

void ai::threatwait::Hold(PlayerbotAI* ai, bool reservePosition)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || !bot->IsAlive())
        return;

    dpsfsm::SuspendOffense(bot);
    // Seat outranks ordinary follow/chase/formation and can stop an old seat move.
    // Mechanic/reaction/escape owners remain authoritative. This reserves one tick.
    bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Seat);
    // The entry pass stops old ordinary motion without reserving over the
    // survival/formation decisions that still have to run earlier this tick.
    if (!reservePosition)
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Seat);
}

bool WaitForAttackKeepSafeDistanceAction::Execute(Event& event)
{
    if (!threatwait::Active(ai))
        return false;
    threatwait::Hold(ai);
    return true;
}

bool WaitForAttackKeepSafeDistanceAction::isUseful()
{
    return bot && bot->IsInWorld() && bot->IsAlive()
        && !ai->IsTank(bot) && !PlayerbotAI::IsHeal(bot);
}

bool MoveTowardTankAction::Execute(Event& event)
{
    if (!threatwait::Active(ai))
        return false;
    threatwait::Hold(ai);
    return true;
}
