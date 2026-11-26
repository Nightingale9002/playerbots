#pragma once
#include "Entities/ObjectGuid.h"
#include <set>
#include <vector>

class Player;
class PlayerbotAI;
class Unit;

namespace ai { namespace interrupts {
    struct Memory
    {
        uint32 map = 0, instance = 0;
        std::set<ObjectGuid> casters;
        std::set<ObjectGuid> healers;
    };

    struct Decision
    {
        Unit* target = nullptr;
        uint32 spell = 0;
        char const* name = nullptr;
    };

    std::vector<char const*> SpellNames(Player* bot);
    bool IsInterruptSpell(Player* bot, uint32 spell);
    // Rebuild from native cooldown/cast state. No failed-attempt reservations.
    Decision Select(PlayerbotAI* ai);
} }
