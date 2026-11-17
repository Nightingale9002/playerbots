#pragma once

#include "AI/ScriptDevAI/include/sc_creature.h"
#include "AI/ScriptDevAI/base/escort_ai.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/PlayerbotAIConfig.h"

namespace ai
{
    // Only an active escort belonging to this party is an extra friendly target.
    inline bool IsPartyEscort(Player* player, Unit* unit)
    {
        if (!player || !unit || !player->IsInWorld() || !unit->IsInWorld()
            || !unit->IsAlive() || !unit->IsInMap(player)
            || !sServerFacade.IsFriendlyTo(player, unit))
            return false;

        Creature* creature = dynamic_cast<Creature*>(unit);
        npc_escortAI* escort = creature ? dynamic_cast<npc_escortAI*>(creature->AI()) : nullptr;
        if (!escort || !escort->HasEscortState(STATE_ESCORT_ESCORTING))
            return false;

        ObjectGuid owner = escort->GetEscortPlayerGuid();
        if (owner)
            return owner == player->GetObjectGuid()
                || (player->GetGroup() && player->GetGroup()->IsMember(owner));

        // Instance events (e.g. Thrall after a checkpoint) can resume without
        // a player GUID. They are shared by the players in that same instance.
        return player->GetMap()->IsDungeon();
    }
}
