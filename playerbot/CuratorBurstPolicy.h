#pragma once
#include <cstdint>

// Curator (Karazhan 532 / 15691) burst eligibility.
//
// BossBurstControl provides the Evocation timing. Native readiness, threat,
// range and position checks still apply when that gate releases cooldowns.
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
