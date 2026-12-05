#pragma once
#include <cstdint>

// Timing only. The caller observes native spell/totem timers and uses the
// ordinary shaman cast path; this policy never predicts the next fear cast.
namespace ai::feartotem
{
    struct Window
    {
        std::uint32_t wait = 0;
        std::uint32_t breakDelay = 0;
        bool keepExisting = false;
    };

    inline Window Plan(std::uint32_t remaining, std::uint32_t period,
        bool existing, std::uint32_t nextPulse)
    {
        Window out;
        if (!period) { out.keepExisting = true; return out; }
        // Aim just after fear applies, rather than on the same server update.
        // For a cast shorter than one period, summon as soon as it is seen.
        constexpr std::uint32_t margin = 100;
        std::uint32_t const lead = period > margin ? period - margin : period;
        out.wait = remaining > lead ? remaining - lead : 0;
        out.breakDelay = out.wait + period - remaining;
        if (existing)
        {
            std::uint32_t after = nextPulse >= remaining ? nextPulse - remaining
                : (period - (remaining - nextPulse) % period) % period;
            // A pulse tied with application can run before fear on that update.
            if (!after) after = period;
            out.keepExisting = after <= out.breakDelay + margin;
        }
        return out;
    }
}
