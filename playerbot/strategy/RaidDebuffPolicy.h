#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

class Player;
class Unit;

namespace ai { namespace raiddebuff {
    enum CurseSlot { Elements, Recklessness, Doom, Agony, Weakness, Tongues, CurseCount };

    inline char const* CurseName(int slot)
    {
        static char const* const names[] = { "curse of the elements", "curse of recklessness",
            "curse of doom", "curse of agony", "curse of weakness", "curse of tongues" };
        return slot >= 0 && slot < CurseCount ? names[slot] : nullptr;
    }

    struct Warlock { uint64_t guid; unsigned known; };
    struct Curse { int slot; uint64_t caster; int remaining; };
    struct Assignment { uint64_t guid; int slot; };

    // Existing human/absent-caster curses reserve their slots. Preserve a bot's
    // current duty when it is still among the required highest-priority slots.
    inline std::vector<Assignment> Assign(std::vector<Warlock> warlocks,
        std::vector<Curse> const& curses, CurseSlot damageCurse = Doom)
    {
        std::sort(warlocks.begin(), warlocks.end(), [](Warlock const& a, Warlock const& b)
            { return a.guid < b.guid; });
        std::vector<Assignment> result;
        for (Warlock const& w : warlocks) result.push_back({w.guid, -1});
        bool reserved[CurseCount] = {}, desired[CurseCount] = {};
        for (Curse const& curse : curses)
        {
            bool member = false;
            for (Warlock const& w : warlocks) if (w.guid == curse.caster) member = true;
            if (!member && curse.remaining > 0 && curse.slot >= 0 && curse.slot < CurseCount)
                reserved[curse.slot] = true;
        }
        unsigned count = 0;
        for (int slot = 0; slot < CurseCount && count < warlocks.size(); ++slot)
        {
            if (reserved[slot]) continue;
            // One damage curse slot. Preserve the chosen curse's real owner and cooldown.
            if ((slot == Doom || slot == Agony) && slot != damageCurse) continue;
            bool known = false;
            for (Warlock const& w : warlocks) if (w.known & (1u << slot)) known = true;
            if (known) { desired[slot] = true; ++count; }
        }
        std::function<bool(int, std::vector<bool>&)> place = [&](int slot, std::vector<bool>& visited)
        {
            for (int preserve = 1; preserve >= 0; --preserve)
              for (int occupied = 0; occupied <= 1; ++occupied)
                for (std::size_t i = 0; i < warlocks.size(); ++i)
                {
                    bool owner = false;
                    for (Curse const& curse : curses)
                        if (curse.slot == slot && curse.caster == warlocks[i].guid && curse.remaining > 0) owner = true;
                    if (owner != bool(preserve) || (result[i].slot >= 0) != bool(occupied)
                        || visited[i] || !(warlocks[i].known & (1u << slot))) continue;
                    visited[i] = true;
                    int const previous = result[i].slot;
                    if (previous < 0 || place(previous, visited)) { result[i].slot = slot; return true; }
                }
            return false;
        };
        for (int slot = 0; slot < CurseCount; ++slot)
            if (desired[slot]) { std::vector<bool> visited(warlocks.size()); place(slot, visited); }
        return result;
    }

    // Doom must detonate inside Evocation, with two seconds at either edge.
    // For 60s Doom / 20s Evocation this opens 58s before the next Evocation.
    inline bool DoomWindow(uint32_t untilEvocation, int evocationDuration, int doomDuration)
    {
        return evocationDuration > 4000 && doomDuration > 0
            && int64_t(doomDuration) >= int64_t(untilEvocation) + 2000
            && int64_t(doomDuration) <= int64_t(untilEvocation) + evocationDuration - 2000;
    }

    // A cast by the old engine must obey the same assignment as the FSM.
    bool AllowsAutomaticCurse(Player* bot, Unit* target, char const* name);
} }
