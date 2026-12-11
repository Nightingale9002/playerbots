#pragma once
#include "Entities/Unit.h"

namespace ai::combataura
{
    inline bool HasBloodlustOrHeroism(Unit const* unit)
    {
        return unit && (unit->HasAura(2825) || unit->HasAura(32182));
    }
}
