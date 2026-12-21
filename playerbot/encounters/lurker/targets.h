#pragma once
#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "Entities/Player.h"
#include "Entities/Creature.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <tuple>

namespace ai::lurker
{
    inline unsigned GuardianRoute(Unit* target)
    {
        if (!target || target->GetEntry() != 21873 || target->GetMapId() != MapId
            || target->GetSpawnerGuid().GetEntry() != Boss) return 0;
        unsigned const path = target->GetMotionMaster()->GetPathId();
        return path < 3 ? path + 1 : 0;
    }

    inline bool SubmergedPost(Player* bot, Post& post, Creature*& boss)
    {
        return bot->GetMapId() == MapId && encountergroup::LurkerPost(bot, post, boss)
            && boss && boss->HasAura(28819);
    }

    // The summon script removes player immunity at waypoint 6. MotionMaster
    // retains the route ID when the waypoint generator is cleared there.
    template<class Admit>
    inline Creature* AddFocus(Player* bot, Creature* boss, Post post, Admit admit)
    {
        CreatureList nearby;
        GetCreatureListWithEntryInGrid(nearby, boss, {21873, 21865}, 75.0f);
        Creature* best = nullptr;
        std::tuple<unsigned, float, ObjectGuid> score;
        for (Creature* add : nearby)
        {
            if (add->GetSpawnerGuid() != boss->GetObjectGuid() || !add->IsAlive() || !add->IsInCombat()
                || add->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER) || !bot->CanAttack(add)) continue;
            if (post.pickup)
            {
                if (GuardianRoute(add) == post.pickup && admit(add)) return add;
                continue;
            }
            unsigned const path = add->GetMotionMaster()->GetPathId();
            bool const local = add->GetEntry() == 21865 && post.OnIsland()
                && path / 2 == post.Island();
            // All seats on one island use the same health/GUID ordering.
            auto const rank = std::make_tuple(local ? 0u : 1u,
                local ? add->GetHealthPercent() : bot->GetDistance(add), add->GetObjectGuid());
            if ((!best || rank < score) && admit(add)) { best = add; score = rank; }
        }
        return best;
    }
}
