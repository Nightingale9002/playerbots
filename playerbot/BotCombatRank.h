#pragma once

#include "Entities/Creature.h"

namespace ai::combatrank
{
    // Hellfire Warders use world-boss rank for core mechanics, but are trash
    // for party tactics. Leave the creature template and native immunities intact.
    inline bool IsTrashOverride(Creature const* creature)
    {
        return creature->GetEntry() == 18829;
    }

    inline uint32 Rank(Creature const* creature)
    {
        if (IsTrashOverride(creature)) return CREATURE_ELITE_ELITE;
        return creature->GetCreatureInfo()->Rank;
    }

    inline bool IsWorldBoss(Creature const* creature)
    {
        return !IsTrashOverride(creature) && creature->IsWorldBoss();
    }
}
