#include "playerbot/playerbot.h"
#include "WaitForAttackAction.h"
#include "AttackAction.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/generic/CombatStrategy.h"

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
            && ai->GetAiObjectContext()->GetValue<bool>("will overaggro", "current target")->Get()
            // Explicit pull waits above still apply. A cached ceiling must not
            // stop cleanup of an individual add already picked up by its tank.
            && encountercombat::waves::PackThreat(bot, target).action != encountercombat::ThreatAction::Allow);
}

void ai::threatwait::Hold(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || !bot->IsAlive())
        return;

    dpsfsm::SuspendOffense(bot, true);
    // Threat gates attacks and damage casts. Range recovery, encounter seats
    // and survival retain their own movement ownership and safety checks.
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
