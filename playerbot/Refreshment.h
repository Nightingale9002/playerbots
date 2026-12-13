#pragma once
#include "Entities/Unit.h"

namespace ai::refreshment
{
    // Conjured Manna Biscuit (34062) uses 44166 to apply this mana aura.
    constexpr uint32 DrinkAura = 46755, FoodAura = 24005;
    inline bool Drinking(Unit const* unit) { return unit && unit->HasAura(DrinkAura); }
    inline bool Eating(Unit const* unit) { return unit && unit->HasAura(FoodAura); }
}
