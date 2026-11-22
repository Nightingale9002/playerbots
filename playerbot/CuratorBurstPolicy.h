#pragma once
#include <cstdint>

// Curator (Karazhan 532 / 15691) burst eligibility.
//
// BossBurstControl opens the burst window during Evocation or after Arcane
// Infusion when the bot has no attackable Astral Flare in reach.
namespace ai { namespace curatorburst
{
    inline bool IsCuratorBoss(uint32_t entry) { return entry == 15691u; }

    inline bool BossBurstEligible(bool inCombat, bool botAlive, bool healer,
        bool targetIsBoss, bool bossAlive, bool bossEngaged)
    {
        return inCombat && botAlive && !healer && targetIsBoss && bossAlive
            && bossEngaged;
    }
} }
