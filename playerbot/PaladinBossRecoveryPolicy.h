#pragma once

#include <cstdint>

namespace ai::paladinrecovery
{
    enum class Phase { Idle, AwaitShield, AwaitTaunt, AwaitTauntLanded, HoldTaunt, Observe };
    enum class Step { Wait, CastTaunt, Cancel, Recovered, Failed };
    enum class CleanseStep { Wait, Purged, Failed };

    inline CleanseStep ObserveCleanse(bool valid, bool debuffPresent, std::uint32_t elapsedMs)
    {
        if (!valid) return CleanseStep::Failed;
        if (!debuffPresent) return CleanseStep::Purged;
        return elapsedMs >= 1500 ? CleanseStep::Failed : CleanseStep::Wait;
    }

    struct Input
    {
        bool valid = true;
        bool reset = false;
        bool shield = false;
        bool gcd = false;
        bool canTaunt = false;
        bool taunt = false;
        bool recovered = false;
        std::int32_t tauntRemainingMs = 0;
        std::uint32_t elapsedMs = 0;
        std::uint32_t phaseMs = 0;
    };

    // Native taunt aura time is authoritative; a parent cast's accepted time is not.
    // Cancel immunity as soon as the taunt lands, leaving its full duration to
    // restore normal threat priority through ordinary tank actions.
    inline Phase Observe(Phase phase, Input const& in)
    {
        if (phase == Phase::AwaitShield && in.shield) return Phase::AwaitTaunt;
        if (phase == Phase::AwaitTauntLanded && in.taunt) return Phase::HoldTaunt;
        return phase;
    }

    inline Step Decide(Phase phase, Input const& in)
    {
        if (phase == Phase::Idle) return Step::Failed;
        if (!in.valid || in.reset || in.elapsedMs >= 8000) return Step::Cancel;
        switch (phase)
        {
            case Phase::AwaitShield:
                return in.shield || in.phaseMs < 500 ? Step::Wait : Step::Cancel;
            case Phase::AwaitTaunt:
                if (!in.shield || in.elapsedMs >= 3000) return Step::Cancel;
                if (in.gcd) return Step::Wait;
                return in.canTaunt ? Step::CastTaunt : Step::Cancel;
            case Phase::AwaitTauntLanded:
                if (!in.shield || in.phaseMs >= 700) return Step::Cancel;
                if (!in.taunt) return Step::Wait;
                return Step::Cancel;
            case Phase::HoldTaunt:
                return Step::Cancel;
            case Phase::Observe:
                if (in.shield) return Step::Cancel;
                if (in.recovered && !in.taunt) return Step::Recovered;
                if (in.taunt) return Step::Wait;
                return in.phaseMs >= 1000 ? Step::Failed : Step::Wait;
            default:
                return Step::Failed;
        }
    }

    inline bool ConsumesTick(Phase phase, Step step)
    {
        // Once the native taunt has landed, ordinary tank skills must keep
        // building threat while the recovery monitor retains cancellation priority.
        return phase != Phase::Idle && !(step == Step::Wait
            && (phase == Phase::HoldTaunt || phase == Phase::Observe));
    }
}
