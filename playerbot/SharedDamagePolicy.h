#pragma once

#include <cmath>
#include <cstdint>
#include "playerbot/SpreadGeometry.h"

namespace ai::shareddamage
{
    enum class Center { Destination, Target, Caster };
    enum class Phase { Preparing, Casting, Impact };

    struct Rule
    {
        uint32_t map, entry, heroicEntry, spell, heroicSpell, aura, heroicAura;
        Center center;
    };

    inline constexpr Rule Rules[] =
    {
        { 552, 20898, 21598, 36837, 38903, 38855, 38901, Center::Destination },
    };

    inline bool EnabledMap(uint32_t map)
    {
        for (Rule const& rule : Rules)
            if (rule.map == map) return true;
        return false;
    }

    inline Rule const* FindRule(uint32_t map, uint32_t entry)
    {
        for (Rule const& rule : Rules)
            if (rule.map == map && (rule.entry == entry || rule.heroicEntry == entry)) return &rule;
        return nullptr;
    }

    inline bool IsSharedSpell(uint32_t map, uint32_t entry, uint32_t spell)
    {
        Rule const* rule = FindRule(map, entry);
        return rule && (spell == rule->spell || spell == rule->heroicSpell);
    }

    inline bool IsExclusionAura(uint32_t map, uint32_t entry, uint32_t aura)
    {
        Rule const* rule = FindRule(map, entry);
        return rule && (aura == rule->aura || aura == rule->heroicAura);
    }

    struct Area
    {
        float x = 0, y = 0, z = 0, radius = 0;
    };

    inline bool Contains(Area const& area, float x, float y, float z, float margin = 0.5f)
    {
        float const radius = area.radius - margin;
        float const dx = x - area.x, dy = y - area.y, dz = z - area.z;
        return radius > 0 && dx * dx + dy * dy + dz * dz <= radius * radius;
    }

    inline bool CanArrive(float pathLength, float speed, uint32_t remainingMs)
    {
        return speed > 0 && remainingMs > 150 && pathLength >= 0 && std::isfinite(pathLength)
            && pathLength * 1000.0f <= speed * float(remainingMs - 150);
    }

    inline bool HoldsImpact(bool spellAlive, bool finished, bool pendingDamage)
    {
        return spellAlive && !finished && pendingDamage;
    }

    inline std::vector<spread::Point> DetourPoints(spread::Point const& source,
        spread::Point const& start, spread::Point const& goal, float radius, int direction)
    {
        float const begin = std::atan2(start.y - source.y, start.x - source.x);
        float delta = std::remainder(std::atan2(goal.y - source.y, goal.x - source.x) - begin, 2 * spread::Pi);
        if (direction > 0 && delta < 0) delta += 2 * spread::Pi;
        if (direction < 0 && delta > 0) delta -= 2 * spread::Pi;
        uint32_t const steps = std::max(1u, uint32_t(std::ceil(std::abs(delta) / (spread::Pi / 8))));
        std::vector<spread::Point> points;
        for (uint32_t step = 0; step <= steps; ++step)
        {
            float const fraction = float(step) / float(steps);
            float const angle = begin + delta * fraction;
            points.push_back({ source.x + radius * std::cos(angle), source.y + radius * std::sin(angle),
                start.z + (goal.z - start.z) * fraction });
        }
        points.push_back(goal);
        return points;
    }
}
