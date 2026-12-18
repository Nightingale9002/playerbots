#pragma once

#include "playerbot/HazardModel.h"
#include <array>
#include <vector>

class PlayerbotAI;
namespace ai::encountergroup { struct ReadyMember; }

namespace ai::magtheridon
{
    constexpr uint32 MapId = 544;
    void ReadyCheck(Player* leader, std::vector<encountergroup::ReadyMember> const& roster);
    bool ReadyForCheck(Player* player);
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
    bool OwnsHealing(Player* player);
    Player* AssignedTank(Player* player, Unit* target);
    bool IgnoresFlee(Unit const* source);
    // Mage-first interrupt wardens selected at ready check for focus-add Dark Mending (30528).
    // Zero entries are returned when the encounter is not bound.
    void DarkMendingWardens(Player* player, uint32 out[2]);
    bool IsDarkMendingWarden(Player* player);
    // True when the unit belongs to the current 1/2/2 channeler focus group.
    bool IsFocusAdd(Player* player, Unit* enemy);
    std::array<ObjectGuid, 2> DamageFocus(Player* player);
    Player* AssignedPatient(Player* healer);
    uint32 AppendHazards(Player* player, std::list<hazard::Hazard>& hazards, uint8 kinds);
}
    bool IsBossHealer(Player* bot);
