#include "HealingStrategy.h"
#include "encounters/nightbane/nightbane.h"

ai::healing::Strategy ai::healing::For(Player* bot)
{
    return nightbane::HealingStrategy(bot);
}

bool ai::healing::Dispatch(Player* bot, Execute const& execute, dpsfsm::TickResult& result)
{
    return nightbane::Heal(bot, execute, result);
}
