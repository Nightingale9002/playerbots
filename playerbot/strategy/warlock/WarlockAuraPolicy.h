#pragma once
#include "Entities/Unit.h"
#include "playerbot/strategy/DpsFsmPolicy.h"

namespace ai::warlockaura
{
    constexpr uint32 BurningWish = 18789, TouchOfShadow = 18791;
    inline bool PrefersFire(Unit const* unit)
    {
        return unit && unit->HasAura(BurningWish) && !unit->HasAura(TouchOfShadow);
    }
}
