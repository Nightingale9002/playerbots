#pragma once
#include "Entities/ObjectGuid.h"
#include <set>
#include <vector>

class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;

namespace ai { namespace interrupts {
    struct Memory
    {
        uint32 map = 0, instance = 0;
        std::set<ObjectGuid> healers;
    };

    struct Decision
    {
        Unit* target = nullptr;
        uint32 spell = 0;
        char const* name = nullptr;
        bool healing = false;
    };

    std::vector<char const*> SpellNames(Player* bot);
    bool IsInterruptSpell(Player* bot, uint32 spell);
    // Only an active, purely damaging hostile cast may yield. Never cancels it.
    bool CanYieldDamageCast(Unit* caster);
    // Recompute concrete owners from every active native cast. Only ordinary
    // GCD and a purely damaging current cast may be projected by this probe.
    Decision Reservation(PlayerbotAI* ai);
    // Only the exact synchronous planning probe may project an encounter's
    // firing time; actual emission retains every encounter timing rule.
    bool IsPlanningProbe(Unit* caster, SpellEntry const* spell, Unit* target);
    // Ordinary emission must preserve the assigned skill and its caster's
    // shared category; only that skill on its due target may spend it.
    bool AllowsSpellUse(PlayerbotAI* ai, uint32 spell, Unit* target);
    // Preserve an assigned player skill's GCD only near its firing window.
    // Pet GCDs and zero-GCD spells do not hold the owner's ordinary offense.
    bool ShouldHoldForInterrupt(PlayerbotAI* ai);
    // Rebuild from native cooldown/cast state. No failed-attempt reservations.
    Decision Select(PlayerbotAI* ai, std::vector<Unit*> const* encounterCasts = nullptr);
} }
