#pragma once

#include <algorithm>
#include <cmath>

// Shared by the live encounter planner and the geometry regression tests.
namespace quagmirran
{
    inline bool IsEntry(unsigned entry) { return entry == 17942 || entry == 19894; }

    inline float AngleDifference(float a, float b)
    {
        return std::fabs(std::atan2(std::sin(a - b), std::cos(a - b)));
    }

    // SpellNotifierCreatureAndPlayer::Visit(PUSH_CONE), NPC -> player:
    // target combat reach, not the boss's melee reach or offensive spell range.
    inline bool InRadius(float dx, float dy, float dz, float radius, float targetReach)
    {
        float const limit = radius + targetReach;
        return dx * dx + dy * dy + dz * dz <= limit * limit
            && std::fabs(dz) - targetReach <= radius * 0.5f;
    }

    inline bool InCone(float dx, float dy, float dz, float radius, float targetReach,
        float facing, float cone)
    {
        if (!InRadius(dx, dy, dz, radius, targetReach)) return false;
        return dx * dx + dy * dy < 0.0001f
            || AngleDifference(std::atan2(dy, dx), facing) <= std::fabs(cone) * 0.5f;
    }

    inline bool RadialSegment(float ax, float ay, float bx, float by, float bearing)
    {
        float const tolerance = 3.14159265358979323846f / 90.0f;
        if (AngleDifference(std::atan2(ay, ax), bearing) > tolerance
            || AngleDifference(std::atan2(by, bx), bearing) > tolerance) return false;
        // Squared radial distance must not decrease anywhere on the segment.
        return ax*(bx-ax) + ay*(by-ay) >= -0.01f;
    }

    // A tracked target cannot dodge by circling the boss. Moving radially out
    // keeps the beam on the same bearing instead of sweeping it across allies.
    inline bool Unsafe(float dx, float dy, float dz, float radius, float targetReach,
        float facing, float targetBearing, float cone, bool selected)
    {
        return selected ? InRadius(dx, dy, dz, radius, targetReach)
            : InCone(dx, dy, dz, radius, targetReach, facing, cone)
                || InCone(dx, dy, dz, radius, targetReach, targetBearing, cone);
    }
}
