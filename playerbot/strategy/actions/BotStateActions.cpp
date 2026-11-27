
#include "playerbot/playerbot.h"
#include "BotStateActions.h"
#include "playerbot/strategy/values/PositionValue.h"

using namespace ai;

bool SetCombatStateAction::Execute(Event& event)
{
    SetDuration(sPlayerbotAIConfig.reactDelay);
    ai->OnCombatStarted();
    return true;
}

bool SetNonCombatStateAction::isUseful()
{
    return ai->IsStateActive(BotState::BOT_STATE_DEAD)
        ? bot->IsAlive()
        : ai->IsStateActive(BotState::BOT_STATE_COMBAT) && ai->CanEndCombat();
}

bool SetNonCombatStateAction::Execute(Event& event)
{
    // Recheck queued events: a party may have re-entered combat since the
    // trigger ran. A refused transition must not become a successful reaction.
    if (!isUseful()) return false;
    SetDuration(sPlayerbotAIConfig.reactDelay);
    if (ai->IsStateActive(BotState::BOT_STATE_DEAD))
    {
        ai->OnResurrected();
    }
    else
    {
        ai->OnCombatEnded();
    }

    return ai->IsStateActive(BotState::BOT_STATE_NON_COMBAT);
}

bool SetDeadStateAction::Execute(Event& event)
{
    SetDuration(sPlayerbotAIConfig.reactDelay);
    ai->OnDeath();
    return true;
}
