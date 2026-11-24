#pragma once
#include <cmath>
#include <cstdint>

namespace ai { namespace explosion {
    enum class Step { Normal, Escape, WaitOutside, Return };
    inline Step Decide(bool active, bool returning, float distance, float safeRadius)
    {
        if (active) return distance < safeRadius ? Step::Escape : Step::WaitOutside;
        return returning ? Step::Return : Step::Normal;
    }
    // Leave by cast START, rather than spending a short cast time running.
    inline bool DepartureDue(uint32_t remainingMs, float pathLength, float speed, uint32_t marginMs)
    {
        if (!std::isfinite(pathLength) || pathLength < 0 || !std::isfinite(speed) || speed <= 0) return true;
        return double(remainingMs) <= double(pathLength) / speed * 1000.0 + marginMs;
    }
    // Immunity is a pre-impact alternative only while still inside the damage
    // radius and the remaining cast cannot cover the validated escape journey.
    inline bool ProtectionDue(uint32_t remainingMs, float distance, float damageRadius,
        float pathLength, float speed, uint32_t marginMs)
    {
        return remainingMs > 0 && std::isfinite(distance) && distance >= 0.0f
            && std::isfinite(damageRadius) && damageRadius > 0.0f && distance <= damageRadius
            && DepartureDue(remainingMs, pathLength, speed, marginMs);
    }
} }
