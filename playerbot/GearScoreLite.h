#pragma once

#include <cmath>
#include <cstdint>

// GearScoreLite shipped with the TBC client: informationLite.lua + GearScoreLite.lua.
// This is a score, NOT a spec-quality/throughput estimate. Preserve each Lua floor.
namespace playerbot { namespace gearscore {
struct SlotRule { double modifier; bool enchantable; };
inline SlotRule Rule(unsigned inventoryType)
{
    switch (inventoryType)
    {
        case 17: return {2.0, true}; // two-hand weapon
        case 13: case 14: case 21: case 22: return {1.0, true};
        case 23: return {1.0, false}; // held in off-hand
        case 1: case 5: case 7: case 20: return {1.0, true};
        case 3: case 8: case 10: return {0.75, true};
        case 6: return {0.75, false};
        case 9: case 16: return {0.5625, true};
        case 2: case 11: case 12: return {0.5625, false};
        case 15: return {0.3164, true};
        case 25: case 26: case 28: return {0.3164, false};
        default: return {0.0, false};
    }
}
inline std::uint32_t ItemScore(unsigned level, unsigned quality, unsigned inventoryType,
    bool permanentEnchant = false, unsigned filledGems = 0)
{
    SlotRule const slot = Rule(inventoryType);
    if (slot.modifier == 0.0) return 0;
    double qualityScale = 1.0;
    if (quality == 5) { qualityScale = 1.3; quality = 4; }
    else if (quality <= 1) { qualityScale = 0.005; quality = 2; }
    if (quality < 2 || quality > 4) return 0;
    double a, b;
    if (level > 81)
    {
        a = quality == 4 ? 26.0 : quality == 3 ? 0.75 : 8.0;
        b = quality == 4 ? 1.2 : quality == 3 ? 1.8 : 2.0;
    }
    else
    {
        a = quality == 4 ? 1.3 : quality == 3 ? 1.84 : 4.0;
        b = quality == 4 ? 1.3 : quality == 3 ? 1.6 : 2.0;
    }
    double const base = std::floor((double(level) - a) / b * slot.modifier * 2.97 * qualityScale);
    if (base <= 0.0) return 0;
    // The addon counts the four gem link fields, not just the three socket slots.
    int const count = int(filledGems) - (!permanentEnchant && slot.enchantable ? 1 : 0);
    double const bonusPercent = std::floor(2.0 * slot.modifier * 100.0 * count) / 100.0;
    return std::uint32_t(std::floor(base * (1.0 + bonusPercent / 100.0)));
}
inline double EquippedContribution(std::uint32_t itemScore, unsigned classId, unsigned slot)
{
    if (classId == 3)
    {
        if (slot == 15 || slot == 16) return itemScore * 0.3164;
        if (slot == 17) return itemScore * 5.3224;
    }
    return itemScore;
}
} }
