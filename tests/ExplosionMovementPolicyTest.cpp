#include "playerbot/ExplosionMovementPolicy.h"
#include <cassert>
#include <limits>
#include <iostream>
using namespace ai::explosion;
int main()
{
    unsigned checks = 0;
    for (float safe : {23.0f, 33.0f, 37.0f})
        for (int tick = 0; tick <= 400; ++tick)
        {
            float d = tick * .125f;
            assert(Decide(true, false, d, safe) == (d < safe ? Step::Escape : Step::WaitOutside));
            assert(Decide(true, true, d, safe) == (d < safe ? Step::Escape : Step::WaitOutside));
            assert(Decide(false, true, d, safe) == Step::Return);
            assert(Decide(false, false, d, safe) == Step::Normal);
            checks += 4;
        }
    // A ten-second cast must not release after the first outside sample.
    bool returning = true;
    for (int t = 0; t < 10000; t += 100)
    { assert(Decide(true, returning, 40, 37) == Step::WaitOutside); ++checks; }
    assert(Decide(false, returning, 40, 37) == Step::Return); ++checks;
    // A 28-yard route at 7yd/s leaves 1.5s before its four-second journey.
    assert(!DepartureDue(5501, 28, 7, 1500));
    assert(DepartureDue(5500, 28, 7, 1500));
    assert(DepartureDue(4000, 28, 3.5f, 1500));
    assert(!DepartureDue(30000, 28, 7, 1500));
    assert(DepartureDue(100, 0, 7, 1500));
    assert(DepartureDue(30000, 28, 0, 1500));
    assert(DepartureDue(30000, std::numeric_limits<float>::infinity(), 7, 1500));
    checks += 7;
    // Protection is decided before impact, only when escape cannot finish in time.
    assert(!ProtectionDue(5000, 23, 34, 14, 7, 500));
    assert(!ProtectionDue(2501, 23, 34, 14, 7, 500));
    assert(ProtectionDue(2500, 23, 34, 14, 7, 500));
    assert(ProtectionDue(4000, 23, 34, 14, 3.5f, 500));
    assert(ProtectionDue(5000, 23, 34, 14, 0, 500));
    assert(ProtectionDue(5000, 23, 34, std::numeric_limits<float>::infinity(), 7, 500));
    assert(!ProtectionDue(0, 23, 34, 14, 0, 500));
    assert(!ProtectionDue(1, 35, 34, 14, 0, 500));
    assert(!ProtectionDue(1, 37, 34, 14, 0, 500));
    assert(!ProtectionDue(1, -1, 34, 14, 0, 500));
    assert(!ProtectionDue(1, std::numeric_limits<float>::quiet_NaN(), 34, 14, 0, 500));
    assert(!ProtectionDue(1, 23, 0, 14, 0, 500));
    checks += 12;
    std::cout << "ExplosionMovementPolicy: " << checks << " checks passed\n";
}
