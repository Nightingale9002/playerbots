#pragma once
#include "Entities/Unit.h"

namespace ai::refreshment
{
    constexpr uint32 DrinkAura = 24355, FoodAura = 24005;
    inline bool Drinking(Unit const* unit) { return unit && unit->HasAura(DrinkAura); }
    inline bool Eating(Unit const* unit) { return unit && unit->HasAura(FoodAura); }
}
