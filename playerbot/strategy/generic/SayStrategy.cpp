
#include "playerbot/playerbot.h"
#include "SayStrategy.h"

using namespace ai;

void SayStrategy::InitCombatTriggers(std::list<TriggerNode*> &triggers)
{
    // Low health/mana and ordinary attacks are decision state, not priority-99
    // chat actions. Do not displace healing/movement or spam the whole party.
    (void)triggers;
}
