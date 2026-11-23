#pragma once

#include "playerbot/playerbot.h"

namespace ai::vexallus
{
    constexpr uint32 MapId = 585;
    constexpr uint32 Boss = 24744;
    constexpr uint32 PureEnergy = 24745;
    constexpr uint32 OverloadAura = 44352;
    constexpr uint32 OverloadDamage = 44353;

    inline bool IsOverload(Unit const* source, uint32 spell)
    {
        return source->GetMapId() == MapId && source->GetEntry() == Boss
            && (spell == OverloadAura || spell == OverloadDamage);
    }

    inline bool AllowsTarget(Unit const* target, Player const* bot)
    {
        if (target->GetMapId() != MapId || target->GetEntry() != PureEnergy || !target->IsInMap(bot))
            return true;

        ObjectGuid const summoner = target->GetSpawnerGuid();
        if (summoner.GetEntry() != Boss)
            return true;

        Creature* boss = bot->GetMap()->GetCreature(summoner);
        return !boss || !boss->IsAlive() || !boss->IsInCombat() || !boss->HasAura(OverloadAura);
    }
}
