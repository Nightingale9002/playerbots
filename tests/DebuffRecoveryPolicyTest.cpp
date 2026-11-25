#include "playerbot/DebuffRecoveryPolicy.h"
#include <cassert>
#include <iostream>

using namespace ai::debuff_recovery;

int main()
{
    unsigned checks = 0;
    auto check = [&](bool result) { assert(result); ++checks; };
    Rule feedback{585, 24744, 44335, 2, 22};
    check(!Threshold(feedback, 0));
    check(!Threshold(feedback, 1));
    check(Threshold(feedback, 2));
    check(Threshold(feedback, 99));
    feedback.minStacks = 0;
    check(!Threshold(feedback, 99));

    // Spell-template snapshots from local za23_world; no game aura mutation.
    constexpr unsigned physical = 1, shadow = 32, arcane = 64, all = 127;
    check(NativeClear(true, true, false, physical, physical, false, false)); // BoP / Garrote
    check(!NativeClear(true, true, false, arcane, physical, false, false)); // BoP / Feedback
    check(!NativeClear(true, true, false, shadow, physical, false, false)); // BoP / Sacrifice
    check(NativeClear(true, true, false, arcane, all, false, false)); // DS or Ice Block
    check(NativeClear(true, true, false, arcane, 126, false, false)); // Cloak's native 35729 trigger
    check(!NativeClear(true, true, false, physical, 126, false, false)); // Cloak does not clear physical
    check(NativeClear(true, true, false, shadow, all, false, false));
    check(NativeClear(true, true, false, physical, 0, false, true)); // Stoneform boost bleed
    check(!NativeClear(true, true, false, arcane, 0, false, false)); // Stoneform / Feedback
    check(!NativeClear(true, true, false, shadow, 0, false, false)); // Stoneform / Sacrifice
    check(!NativeClear(true, true, true, physical, all, false, true)); // NO_IMMUNITIES
    check(!NativeClear(true, false, false, arcane, all, true, true)); // immunity without native purge
    check(!NativeClear(false, true, false, physical, all, true, true)); // positive aura
    check(NativeClear(true, true, true, physical, 0, true, false)); // core dispel purge is separate

    check(LeaseActive(100, 1099, 1000));
    check(!LeaseActive(100, 1100, 1000));
    check(LeaseActive(0xfffffffeu, 3, 10)); // timer wrap
    check(!LeaseActive(0xfffffffeu, 8, 10));
    check((feedback.actionMask & unsigned(Action::BlessingOfProtection)) == 0);
    check((feedback.actionMask & unsigned(Action::DivineShield)) != 0);
    check((feedback.actionMask & unsigned(Action::CloakOfShadows)) != 0);
    check((AllActions & unsigned(Action::CloakOfShadows)) != 0);
    std::cout << "DebuffRecoveryPolicy: " << checks << " checks passed\n";
}
