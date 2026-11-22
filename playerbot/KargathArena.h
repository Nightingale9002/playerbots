#pragma once

#include "playerbot/BossArena.h"
#include "playerbot/strategy/TankSplit.h"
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

    inline Unit* ActiveBoss(Player const* bot)
    {
        if (!Active(bot))
            return nullptr;
        auto const* instance = dynamic_cast<ScriptedInstance const*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_KARGATH_BLADEFIST, true) : nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat() ? boss : nullptr;
    }

    inline void TankPoint(Player* tank, Unit* boss, float& x, float& y, float& z)
    {
        float const offset = 0.5f * boss->GetCombinedCombatReach(tank, true)
            + boss->GetObjectBoundingRadius() + tank->GetObjectBoundingRadius();
        x = BossX + offset * std::cos(BossOrientation);
        y = BossY + offset * std::sin(BossOrientation);
        z = BossZ;
        tank->UpdateAllowedPositionZ(x, y, z);
    }

    inline bool IsEncounterSummon(Player const* bot, Unit const* target)
    {
        ObjectGuid source = target->GetSpawnerGuid();
        if (!source) source = target->GetOwnerGuid();
        if (!source) return false;
        if (Unit* boss = ActiveBoss(bot))
            if (source == boss->GetObjectGuid()) return true;
        // The three guard spells are cast by the encounter's portal.
        Creature* portal = bot->GetMap()->GetCreature("SHH_WARCHIEFS_PORTAL");
        return portal && source == portal->GetObjectGuid();
    }

    inline bool AllowsTarget(Player const* bot, Unit const* target)
    {
        if (!bot || !target || !target->IsCreature() || bot->GetMapId() != 540
            || target->GetEntry() == NPC_KARGATH_BLADEFIST)
            return true;

        bool const assassin = target->GetEntry() == 17695 || target->GetEntry() == 20580;
        if (assassin && !target->IsInCombat())
        {
            auto const room = bossarena::Get(540, NPC_KARGATH_BLADEFIST);
            if (room && bossarena::Inside(*room, bot->GetPositionX(), bot->GetPositionY()))
                return false;
        }

        if (!Active(bot)) return true;
        Player* player = const_cast<Player*>(bot);
        if (IsEncounterSummon(bot, target) && !PlayerbotAI::IsTank(player) && !PlayerbotAI::IsHeal(player))
            return false;
        auto const bounds = Bounds(bot);
        if (bounds && !bossarena::Inside(*bounds, target->GetPositionX(), target->GetPositionY()))
            return false;
        return !assassin || target->IsInCombat();
    }

    inline bool IsRescueTarget(Player* tank, Unit const* target)
    {
        Unit* victim = target ? target->GetVictim() : nullptr;
        return victim && victim != tank && target->IsInCombat() && tank->IsInGroup(victim)
            && (victim->GetTypeId() != TYPEID_PLAYER || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
    }

    inline bool NeedsImmediatePickup(Player* tank, Unit* target)
    {
        return target && (IsRescueTarget(tank, target) || (target->GetVictim() == tank
            && target->getThreatManager().getThreat(tank) < tanksplit::kMinimumThreat));
    }

    inline bool DeferRearPickup(Player* tank, Unit* target)
    {
        if (!target) return false;
        Unit* boss = ActiveBoss(tank);
        return boss && boss != target && boss->GetVictim() == tank && !NeedsImmediatePickup(tank, target)
            && (!tank->HasInArc(target)
                || !tank->HasInArcAt(tank->GetPositionX(), tank->GetPositionY(), tank->GetAngle(target), boss));
    }
}
