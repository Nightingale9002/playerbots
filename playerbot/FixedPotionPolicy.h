#pragma once

#include "Common.h"

class PlayerbotAI;

namespace ai::potions
{
    inline constexpr uint32 Healing = 22829;
    inline constexpr uint32 Mana = 22832;
    inline constexpr uint32 Haste = 22838;
    inline constexpr uint32 Destruction = 22839;
    inline constexpr uint32 Items[] = {Healing, Mana, Haste, Destruction};

    constexpr bool IsFixed(uint32 itemId)
    {
        return itemId == Healing || itemId == Mana || itemId == Haste || itemId == Destruction;
    }

    // Native item and strict spell admission, before any reaction interrupts a cast.
    bool CanUse(PlayerbotAI* ai, uint32 itemId);
    // Executes the existing item-cheat path without interrupting a current cast.
    bool Use(PlayerbotAI* ai, uint32 itemId);
}
