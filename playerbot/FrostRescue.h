#pragma once

class Player;
class Unit;
struct SpellEntry;

namespace ai::frostrescue
{
    constexpr unsigned Nova = 122, Freeze = 33395, Elemental = 510;
    bool GroupRoot(Player* bot, SpellEntry const* spell);
    bool NeedsRoot(Player* bot, SpellEntry const* spell, Unit* enemy);
    bool SafeHit(Player* bot, SpellEntry const* spell, Unit* enemy);
}
