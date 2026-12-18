#include "HealingStrategy.h"
#include "encounters/nightbane/nightbane.h"
#include "encounters/magtheridon/magtheridon.h"

ai::healing::Strategy ai::healing::For(Player* bot)
{
    if (magtheridon::OwnsHealing(bot))
    {
        Player* tank = magtheridon::AssignedPatient(bot);
        return {true, tank, nullptr, true, 100.f, true, magtheridon::IsBossHealer(bot)};
    }
    return nightbane::HealingStrategy(bot);
}

bool ai::healing::Dispatch(Player* bot, Execute const& execute, dpsfsm::TickResult& result)
{
    return nightbane::Heal(bot, execute, result);
}
