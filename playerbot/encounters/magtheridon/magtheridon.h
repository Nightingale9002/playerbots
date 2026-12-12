#pragma once

#include "playerbot/HazardModel.h"
#include <vector>

class PlayerbotAI;
namespace ai::encountergroup { struct ReadyMember; }

namespace ai::magtheridon
{
    constexpr uint32 MapId = 544;
    void ReadyCheck(Player* leader, std::vector<encountergroup::ReadyMember> const& roster);
    bool ReadyForCheck(Player* player);
    bool Handles(Unit const* target);
    bool ReadyToPull(Player* player, Unit* target);
    bool Tick(PlayerbotAI* ai);
    bool UpdateFocus(PlayerbotAI* ai);
    bool AllowsAttack(Player* player, Unit* target);
    bool AllowsSpell(Player* player, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask);
    bool AssignedBanish(Player* player, Unit* caster, Unit* target, SpellEntry const* spell);
    bool OwnsHealing(Player* player);
    Player* AssignedTank(Player* player, Unit* target);
    bool IgnoresFlee(Unit const* source);
    Player* AssignedPatient(Player* healer);
    uint32 AppendHazards(Player* player, std::list<hazard::Hazard>& hazards, uint8 kinds);
}
