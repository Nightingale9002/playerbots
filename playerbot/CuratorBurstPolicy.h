#pragma once
#include <cstdint>

// Curator (Karazhan 532 / 15691) burst eligibility.
//
// Live Astral Flares (17096, 19781, 19782, 19783) *anywhere in the same
// instance* keep their existing priority: the group keeps clearing flares and no
// boss burst is opened. A flare that is merely unreachable or out of line of
// sight still counts as live, so it can never be misread as "no flares".
//
// The boss phase and its own Evocation spell are deliberately not inputs: the
// request is "no flare -> use the class's existing burst", not "wait for 30254".
// Healers never convert to DPS. Everything else (readiness, GCD, resources,
// threat, range, position) stays with the normal action execution path; this
// header only answers "is this member allowed to open its burst on the boss".
namespace ai { namespace curatorburst
{
    inline bool IsCuratorBoss(uint32_t entry) { return entry == 15691u; }

    inline bool IsLiveFlare(uint32_t entry)
    {
        return entry == 17096u || entry == 19781u || entry == 19782u || entry == 19783u;
    }

    // liveFlares counts alive, in-world flares of the same instance, including
    // ones this member cannot attack, reach or see. It must not be filtered by
    // range/LOS before this decision.
    inline bool BossBurstEligible(bool inCombat, bool botAlive, bool healer,
        bool targetIsBoss, bool bossAlive, bool bossEngaged, unsigned liveFlares)
    {
        return inCombat && botAlive && !healer && targetIsBoss && bossAlive
            && bossEngaged && liveFlares == 0u;
    }
} }
