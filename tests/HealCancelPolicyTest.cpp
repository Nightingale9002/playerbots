#include "playerbot/strategy/DpsFsmPolicy.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace ai::dpsfsm::policy;
    unsigned checks = 0;
    auto check = [&](bool value) { assert(value); ++checks; };
    DirectHealCancelInput in;
    in.singleTargetDirect = true;
    in.remainingMs = 500;
    in.expectedHeal = 10000;
    in.projectedDeficit = 4999;
    in.targetHpPct = 50; // No former 95% gate: a big heal can over-heal an injured target.
    check(ShouldCancelDirectHeal(in));
    in.projectedDeficit = 5000;
    check(!ShouldCancelDirectHeal(in)); // Exactly 50% is allowed.
    in.projectedDeficit = 5001;
    check(!ShouldCancelDirectHeal(in));
    in.projectedDeficit = 0;
    in.remainingMs = 501;
    check(!ShouldCancelDirectHeal(in));
    in.remainingMs = 1;
    check(ShouldCancelDirectHeal(in));
    in.remainingMs = 0;
    check(!ShouldCancelDirectHeal(in));
    in.remainingMs = 500;
    in.expectedHeal = 0;
    check(!ShouldCancelDirectHeal(in));
    in.expectedHeal = 10000;
    in.singleTargetDirect = false;
    check(!ShouldCancelDirectHeal(in)); // Group heals need all recipients' deficits.
    std::cout << checks << " healing cancellation policy checks passed\n";
}
