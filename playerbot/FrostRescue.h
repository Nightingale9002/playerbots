#pragma once

class Player;
class Unit;
struct SpellEntry;

namespace ai::frostrescue
{
    constexpr unsigned Nova = 122, Freeze = 33395, Elemental = 510, Summon = 31687;
    bool SummoningForRescue(Player* bot);
    bool GroupRoot(Player* bot, SpellEntry const* spell);
    bool NeedsRoot(Player* bot, SpellEntry const* spell, Unit* enemy);
    bool SafeHit(Player* bot, SpellEntry const* spell, Unit* enemy);
}

namespace ai::dpsfsm
{
    double EstimateFrostboltDps(Player* bot, Unit* target, SpellEntry const* bolt);
}
