#pragma once

namespace ai::maulgartarget
{
    // These two ranged tanks must not be joined by melee or hunter pets.
    inline bool Allows(unsigned map, unsigned entry, bool melee, bool hunterPet)
    {
        return map != 565 || (entry != 18835 && entry != 18832) || (!melee && !hunterPet);
    }
}
