#include "playerbot/NalorakkTactics.h"
#include <cassert>
#include <iostream>
#include <initializer_list>

using namespace ai::nalorakk;

int main()
{
    unsigned checks = 0;
    for (bool bear : {false, true})
        for (unsigned flags = 0; flags < 16; ++flags)
        {
            TankDebuffs const a{bool(flags & 1), bool(flags & 2)};
            TankDebuffs const b{bool(flags & 4), bool(flags & 8)};
            int const tank = SelectTank(bear, a, b);
            assert(tank >= -1 && tank <= 1);
            if (tank >= 0)
            {
                auto const chosen = tank == 0 ? a : b;
                assert(!(bear ? chosen.mangle : chosen.bleed));
            }
            ++checks;
        }
    assert(SelectTank(false, {}, {}) == 0);
    assert(SelectTank(true, {true, false}, {}) == 1);
    assert(SelectTank(true, {}, {true, false}) == 0); // repair a reversed initial assignment
    assert(SelectTank(false, {true, false}, {false, true}) == 0);
    assert(SelectTank(true, {true, false}, {true, false}) == -1);
    assert(SelectTank(false, {false, true}, {false, true}) == -1);
    // Fixed paladin bear duty survives a cleanse and stale troll-tank Mangle.
    for (int paladin : {0, 1})
    {
        for (unsigned cycle = 1; cycle <= 6; ++cycle)
        {
            int const planned = PreferredBearTank(cycle, paladin);
            assert(planned == (cycle <= 2 ? 1 - paladin : paladin));
            assert(SelectTank(true, {}, {}, planned) == planned);
            assert(SelectTank(false, {}, {}, planned) == 1 - planned);
            checks += 3;
        }
        assert(SelectTank(true, {}, {}, paladin) == paladin);
        assert(SelectTank(false, {}, {}, paladin) == 1 - paladin);
        TankDebuffs tanks[2] = {};
        tanks[1 - paladin].mangle = true;
        tanks[paladin].bleed = true;
        assert(SelectTank(true, tanks[0], tanks[1], paladin) == paladin);
        tanks[paladin].bleed = false; // bubble purged both bleeds
        assert(SelectTank(true, tanks[0], tanks[1], paladin) == paladin);
        assert(SelectTank(false, tanks[0], tanks[1], paladin) == 1 - paladin);
        tanks[paladin].mangle = true;
        assert(SelectTank(true, tanks[0], tanks[1], paladin) == -1); // never accept Mangle + bear
        tanks[1 - paladin].bleed = true;
        assert(SelectTank(false, tanks[0], tanks[1], paladin) == -1);
        checks += 7;
    }
    assert(PreferredBearTank(1, -1) == -1);
    assert(PreferredBearTank(3, 2) == -1);
    std::cout << checks + 8 << " Nalorakk assignment checks passed\n";
}
