// c++ -std=c++17 tests/EncounterCombatTest.cpp -o /tmp/encounter-test && /tmp/encounter-test
#include "../playerbot/EncounterCombat.h"
#include <cstdio>

using namespace ai::encountercombat;

static_assert(RedirectResult(false, false) == Redirect::Default);
static_assert(RedirectResult(true, false) == Redirect::Hold);
static_assert(RedirectResult(true, true) == Redirect::Cast);
static_assert(AssignedPickup(0.f) == Pickup::Wait);
static_assert(AssignedPickup(0.01f) == Pickup::Proceed);
static_assert(PeriodicTickDue(-1, 0, 0));
static_assert(!PeriodicTickDue(0, -1, 0));
static_assert(PeriodicTickDue(1400, 1400, 1400));
static_assert(!PeriodicTickDue(1401, 2000, 1400));
static_assert(!PeriodicTickDue(1400, 1399, 1400));

int main()
{
    // Pulse, healer off the pursuit lane, and the edges of the projected path.
    if (PursuitRange(121, 11, 25, 22.5f, true) != Pursuit::Escape
        || PursuitRange(144, 11, 25, 22.5f, true) != Pursuit::CheckLane
        || PursuitRange(625, 11, 25, 22.5f, false) != Pursuit::Escape
        || PursuitRange(1156, 11, 25, 22.5f, false) != Pursuit::Safe
        || !InPursuitLane(31, 11, 20, 0, 11)
        || InPursuitLane(32, 0, 20, 0, 11)
        || InPursuitLane(20, 12, 20, 0, 11)
        || InPursuitLane(-1, 0, 20, 0, 11)
        || InPursuitLane(1, 0, 0, 0, 11))
        return 1;
    std::puts("encounter combat checks passed");
}
