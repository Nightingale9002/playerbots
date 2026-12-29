#pragma once

#include "playerbot/HazardModel.h"
#include <array>
#include <vector>
#include <string>

class PlayerbotAI;
class Spell;
namespace ai::encountergroup { struct ReadyMember; }

namespace ai::magtheridon
{
    constexpr uint32 MapId = 544;
    void ReadyCheck(Player* leader, std::vector<encountergroup::ReadyMember> const& roster,
        void (*whisper)(Player*, unsigned, std::string const&),
        std::string (*memberName)(Player*, unsigned));
    bool ReadyForCheck(Player* player);
    bool HasPrepullPost(Player* player);
    bool Handles(Unit const* target);
    bool IsChanneler(Unit const* target);
    bool ReadyToPull(Player* player, Unit* target);
    bool Tick(PlayerbotAI* ai);
    bool UpdateFocus(PlayerbotAI* ai);
    bool AllowsAttack(Player* player, Unit* target);
    bool AllowsSpell(Player* player, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
    bool PrepareAbyssalBanish(PlayerbotAI* ai, Unit* target, uint32 spellId);
    bool CastingAbyssalBanish(Player* player);
    bool AssignedBanish(Player* player, Unit* caster, Unit* target, SpellEntry const* spell);
    bool AssignedAbyssalFear(Player* player, Unit* caster, Unit* target, SpellEntry const* spell);
    bool PreparingCollapse(Player* bot);
    bool OwnsHealing(Player* player);
    Player* AssignedTank(Player* player, Unit* target);
    bool IgnoresFlee(Unit const* source);
    // Mage-first interrupt wardens selected at ready check for Dark Mending.
    // Zero entries are returned when the encounter is not bound.
    void DarkMendingWardens(Player* player, uint32 out[2]);
    bool IsDarkMendingWarden(Player* player);
    constexpr uint32 DarkMending = 30528;
    Spell* DarkMendingCast(Unit* enemy);
    std::array<ObjectGuid, 2> FocusChannelers(Player* player);
    std::array<ObjectGuid, 2> DamageFocus(Player* player);
    Player* AssignedPatient(Player* healer);
    bool IsBossHealer(Player* bot);
    uint32 AppendHazards(Player* player, std::list<hazard::Hazard>& hazards, uint8 kinds);
}
