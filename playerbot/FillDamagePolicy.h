#pragma once
#include <algorithm>
namespace ai { namespace filldamage {
    inline float Expected(float damage, float critPercent, float critMultiplier,
        float missPercent, float resistancePercent)
    {
        auto fraction = [](float p) { return std::max(0.0f, std::min(1.0f, p / 100.0f)); };
        return std::max(0.0f, damage) * (1.0f + fraction(critPercent) * (critMultiplier - 1.0f))
            * (1.0f - fraction(missPercent)) * (1.0f - fraction(resistancePercent));
    }
    inline float Score(float damage, int castMs, int gcdMs, float weight)
    {
        return damage * std::max(0.0f, weight) * 1000.0f / std::max(1, std::max(castMs, gcdMs));
    }
} }
