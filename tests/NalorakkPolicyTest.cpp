#include "playerbot/NalorakkPolicy.h"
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
    std::cout << checks + 6 << " Nalorakk assignment checks passed\n";
}
