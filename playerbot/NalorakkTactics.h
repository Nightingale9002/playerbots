#pragma once

#include <cstdint>
#include <functional>

class Player;
class Unit;
class Creature;
class PlayerbotAI;

namespace ai::nalorakk
{
    // 42389 triggers this Nature-school bleed vulnerability aura.
    constexpr std::uint32_t MangleAura = 44955;
    constexpr std::uint32_t BearFormAura = 42377, LaceratingSlashAura = 42395, RendFleshAura = 42397;

    struct TankDebuffs
    {
        bool mangle = false;
        bool bleed = false;
    };

    inline int PreferredBearTank(unsigned cycle, int paladin)
    {
        // Two external protections cover the first two cycles. Switch before
        // cycle three's troll Mangle, so the paladin can cleanse its bear bleeds.
        return paladin < 0 || paladin > 1 ? -1 : cycle <= 2 ? 1 - paladin : paladin;
    }

    // Index 0 normally prefers troll duty; existing debuffs repair a reversed
    // assignment. An explicit bear role stays fixed, with the same safety veto.
    inline int SelectTank(bool bear, TankDebuffs first, TankDebuffs second, int preferredBear = -1)
    {
        int troll = 0;
        if (preferredBear == 0 || preferredBear == 1) troll = 1 - preferredBear;
        else if (first.mangle != second.mangle) troll = first.mangle ? 0 : 1;
        else if (first.bleed != second.bleed) troll = first.bleed ? 1 : 0;
        int const chosen = bear ? 1 - troll : troll;
        TankDebuffs const tanks[] = { first, second };
        return (bear ? tanks[chosen].mangle : tanks[chosen].bleed) ? -1 : chosen;
    }

    struct BopRecovery
    {
        std::uint64_t boss = 0;
        std::uint32_t at = 0;
    };

    // Execution stays on the FSM's ordinary native cast/budget path.
    using SpellReady = std::function<bool(Player*, std::uint32_t, Unit*)>;
    using InstantCast = std::function<std::uint32_t(char const*, Unit*)>;
    using BubbleRecovery = std::function<std::uint32_t(Unit*)>;

    Creature* ActiveBoss(Player* bot);
    Player* AssignedTank(Player* bot, Creature* boss);
    bool SurgeReturning(Creature* boss);
    bool DeferPickup(Player* bot, Unit* target);
    bool AllowsDamage(Player* bot, Unit* target);
    bool AllowsPainSuppression(Player* caster, Unit* target);
    bool TryProtection(PlayerbotAI* ai, BopRecovery& recovery, SpellReady const& ready,
        InstantCast const& cast, BubbleRecovery const& bubble);
}
