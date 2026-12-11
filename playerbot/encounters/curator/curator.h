#pragma once
#include "playerbot/BossBurstPolicy.h"
#include "playerbot/playerbot.h"
#include <cstdint>

namespace ai::curator
{
    constexpr uint32 MapId = 532, Boss = 15691;
    inline bool IsBoss(Unit const* unit)
    { return unit && unit->GetMapId() == MapId && unit->GetEntry() == Boss; }
    bool IsFlare(Unit const* unit);
    Creature* ActiveBoss(Player* bot);
    bool BurnPhase(Player* bot, Unit* boss);
    bool DoomWindow(Unit* boss, uint32 doomSpell);
    bool UpdateFocus(PlayerbotAI* ai);
    Unit* FocusTarget(Player* bot);
    void NoteBurstHeld(Player* bot, char const* action);
    bossburst::Decision BurstDecision(Player* bot);
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions);
}
