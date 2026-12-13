#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ServerFacade.h"
#include "Entities/DynamicObject.h"
#include <algorithm>
#include <set>

namespace enemyground
{
    // Magic Dampening Field harms players and protects the enemies inside it.
    inline bool AvoidAndPullGround(uint32 map, uint32 spell)
    {
        return map == 585 && spell == 44475;
    }

    // Return the tank-centre exclusion radius before the common hazard margin.
    // Persistent ground retains an existing aura out to the beneficiary's reach;
    // periodic field buffs instead stop refreshing at the cast's centre radius.
    inline float TankRadius(Player* bot, WorldObject const* source, float radius, bool* pending = nullptr)
    {
        if (pending) *pending = false;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
            || !PlayerbotAI::IsTank(bot) || !source || !source->IsInWorld() || !source->IsInMap(bot)) return 0.0f;
        DynamicObject const* ground = dynamic_cast<DynamicObject const*>(source);
        Unit const* caster = ground ? ground->GetCaster() : dynamic_cast<Unit const*>(source);
        if (!caster || (!ground && !caster->IsAlive())
            || !sServerFacade.IsHostileTo(bot, const_cast<Unit*>(caster))) return 0.0f;

        std::set<Unit*> targets(bot->getAttackers().begin(), bot->getAttackers().end());
        if (bot->GetVictim()) targets.insert(bot->GetVictim());
        bool const dampeningField = ground && AvoidAndPullGround(bot->GetMapId(), ground->GetSpellId());
        if (dampeningField)
            for (HostileReference* ref = bot->getHostileRefManager().getFirst(); ref; ref = ref->next())
                if (ThreatManager* threat = ref->getSource())
                    targets.insert(threat->getOwner());
        float result = 0.0f;
        for (Unit* target : targets)
        {
            if (!target || target == source || !target->IsCreature() || !target->IsAlive() || !target->IsInWorld()
                || !target->IsInMap(bot) || (target != caster && !caster->IsFriend(target))) continue;
            Unit* victim = target->GetVictim();
            // A caster can retain its selected threat target without a melee attack link.
            if (!victim && dampeningField)
                if (HostileReference* selected = target->getThreatManager().getCurrentVictim())
                    victim = selected->getTarget();
            if (victim != bot) continue;
            float const exit = radius + (ground ? target->GetCombatReach() + ground->GetCombatReach()
                : (caster->IsMoving() && !caster->IsWalking() ? AOE_LEEWAY : 0.0f));
            // The full re-chase threshold matters: a creature can stop before
            // reaching the half-reach endpoint used when a new chase is built.
            result = std::max(result, exit + target->GetCombinedCombatReach(bot, true));
            if (pending && source->GetDistance(target, true, DIST_CALC_NONE) <= exit * exit) *pending = true;
        }
        return result;
    }
}
