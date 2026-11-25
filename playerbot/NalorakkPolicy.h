#pragma once

namespace ai::nalorakk
{
    struct TankDebuffs
    {
        bool mangle = false;
        bool bleed = false;
    };

    // Index 0 is the preferred troll tank. Existing debuffs take precedence
    // when attaching to a fight that has already started.
    inline int SelectTank(bool bear, TankDebuffs first, TankDebuffs second)
    {
        int troll = 0;
        if (first.mangle != second.mangle) troll = first.mangle ? 0 : 1;
        else if (first.bleed != second.bleed) troll = first.bleed ? 1 : 0;
        int const chosen = bear ? 1 - troll : troll;
        TankDebuffs const tanks[] = { first, second };
        return (bear ? tanks[chosen].mangle : tanks[chosen].bleed) ? -1 : chosen;
    }
}
