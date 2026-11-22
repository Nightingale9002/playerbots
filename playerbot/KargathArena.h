#pragma once

#include "playerbot/BossArena.h"
#include "AI/ScriptDevAI/include/sc_creature.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/hellfire_citadel/shattered_halls/shattered_halls.h"

namespace ai::kargath
{
    inline bool Active(Player const* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 540)
            return false;
        InstanceData const* instance = bot->GetMap()->GetInstanceData();
        return instance && instance->GetData(TYPE_BLADEFIST) == IN_PROGRESS;
    }

    inline std::optional<bossarena::Arena> Bounds(Player const* bot)
    {
        return Active(bot) ? bossarena::Get(540, NPC_KARGATH_BLADEFIST) : std::nullopt;
    }

    inline std::optional<bossarena::Arena> OccupiedBounds(Player const* bot)
    {
        auto const bounds = Bounds(bot);
        if (bounds && bounds->hasBounds && bossarena::Inside(*bounds, bot->GetPositionX(), bot->GetPositionY()))
            return bounds;
        return std::nullopt;
    }

    inline bool AllowsTarget(Player const* bot, Unit const* target)
    {
        if (!target || !target->IsCreature() || target->GetEntry() == NPC_KARGATH_BLADEFIST || !Active(bot))
            return true;
        auto const bounds = Bounds(bot);
        if (bounds && !bossarena::Inside(*bounds, target->GetPositionX(), target->GetPositionY()))
            return false;
        // Only engage an assassin that has already joined the fight inside the room.
        bool const assassin = target->GetEntry() == 17695 || target->GetEntry() == 20580;
        return !assassin || target->IsInCombat();
    }

    inline Unit* ActiveBoss(Player* bot)
    {
        if (!Active(bot))
            return nullptr;
        auto const* instance = dynamic_cast<ScriptedInstance const*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_KARGATH_BLADEFIST, true) : nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat() ? boss : nullptr;
    }
}
