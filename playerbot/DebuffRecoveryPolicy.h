#pragma once

#include <cstdint>

namespace ai::debuff_recovery
{
    enum class Action : std::uint32_t
    {
        None = 0, Stoneform = 1, DivineShield = 2, IceBlock = 4, BlessingOfProtection = 8,
        CloakOfShadows = 16
    };
    constexpr std::uint32_t AllActions = 31;

    struct Rule
    {
        std::uint32_t map = 0, boss = 0, debuff = 0, minStacks = 1, actionMask = 0;
    };

    inline bool Threshold(Rule const& rule, std::uint32_t stacks)
    {
        return rule.minStacks > 0 && stacks >= rule.minStacks;
    }

    // The school and mechanic paths honor NO_IMMUNITIES. Core dispel immunity
    // purges by dispel type directly; these are distinct native mechanisms.
    inline bool NativeClear(bool negative, bool purges, bool noImmunities,
        std::uint32_t schoolMask, std::uint32_t schoolImmunity,
        bool dispelMatches, bool mechanicMatches)
    {
        return negative && purges && (dispelMatches || (!noImmunities
            && ((schoolMask & schoolImmunity) || mechanicMatches)));
    }

    inline bool LeaseActive(std::uint32_t started, std::uint32_t now, std::uint32_t duration)
    {
        return std::uint32_t(now - started) < duration;
    }
}
