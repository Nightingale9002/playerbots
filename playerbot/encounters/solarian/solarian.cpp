#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/playerbot.h"
#include "Spells/SpellAuras.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <algorithm>
#include <tuple>

namespace ai::solarian
{
    namespace
    {
        constexpr uint32 Eye = 550, Boss = 18805, Agent = 18925, Priest = 18806, Transform = 39117;
        // boss_astromancer.cpp: fRoomCenter, outer spotlight radius 25.
        constexpr float RoomX = 432.909f, RoomY = -373.424f, RoomRadius = 70.f;

        Creature* Active(Player* bot)
        {
            if (!bot || !bot->IsInWorld() || bot->GetMapId() != Eye || !bot->IsInCombat()
                || !bot->IsWithinDist2d(RoomX, RoomY, RoomRadius)) return nullptr;
            // The Eye does not store Solarian in the instance creature store.
            Creature* boss = GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f);
            return boss && partypos::EngagedByParty(bot, boss) ? boss : nullptr;
        }

        bool HoldsBoss(Player* bot, Creature* boss)
        {
            if (encountergroup::HasAssignedOwner(bot, boss))
                return encountergroup::Owner(bot, boss) == bot;
            if (Player* owner = tanksplit::PullOwner(bot, boss)) return owner == bot;
            Unit* victim = boss->GetVictim();
            if (victim && victim->IsPlayer() && tanksplit::UsableTank(static_cast<Player*>(victim)))
                return victim == bot;
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* tank = ref->getSource(); tanksplit::UsableTank(tank) && tank->IsInMap(bot)
                        && tank->GetObjectGuid() == group->GetMainTankGuid()) return tank == bot;
            return false;
        }
    }

    bool AllowsTarget(Unit const* target)
    {
        return !target || target->GetEntry() != Boss || target->GetMapId() != Eye
            || target->GetVisibility() != VISIBILITY_OFF;
    }

    // Both summons start with 100000 threat on a random player. Waiting for
    // normal tank lead before killing them stalls the entire split.
    bool IsWave(Unit const* target)
    {
        return target && target->GetMapId() == Eye
            && (target->GetEntry() == Agent || target->GetEntry() == Priest);
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        Creature* boss = Active(bot);
        if (!boss) return false;
        if (AllowsTarget(boss) && HoldsBoss(bot, boss) && PossibleAttackTargetsValue::AllowsTarget(boss, bot))
        {
            targets.push_back(boss);
            return true;
        }

        CreatureList wave;
        GetCreatureListWithEntryInGrid(wave, bot, {Agent, Priest}, RoomRadius);
        for (Creature* add : wave)
            if (partypos::EngagedByParty(bot, add) && PossibleAttackTargetsValue::AllowsTarget(add, bot)
                && tanksplit::Decide(bot, add).take)
                targets.push_back(add);
        if (targets.empty()) return false;

        // Keep the full pack for ordinary rescue, taunt and area threat.
        auto rank = [bot](Unit* add)
        {
            Unit* victim = add->GetVictim();
            bool const held = victim && victim->IsPlayer() && PlayerbotAI::IsTank(static_cast<Player*>(victim));
            return std::make_tuple(held, add->GetEntry() != Priest, bot->GetDistance(add), add->GetGUIDLow());
        };
        auto first = std::min_element(targets.begin(), targets.end(),
            [&](Unit* a, Unit* b) { return rank(a) < rank(b); });
        std::iter_swap(targets.begin(), first);
        return true;
    }

    Unit* DamageFocus(Player* bot)
    {
        Creature* boss = Active(bot);
        if (!boss || AllowsTarget(boss)) return nullptr;
        CreatureList agents;
        GetCreatureListWithEntryInGrid(agents, bot, Agent, RoomRadius);
        Creature* best = nullptr;
        for (Creature* add : agents)
        {
            if (!partypos::EngagedByParty(bot, add) || !PossibleAttackTargetsValue::AllowsDamageTarget(add, bot))
                continue;
            if (!best || bot->GetDistanceOrder(add, best)) best = add;
        }
        return best;
    }

    Aura* MissilePulse(Unit* patient)
    {
        if (!patient || !patient->IsPlayer() || patient->GetMapId() != Eye
            || !patient->IsAlive() || !patient->IsInCombat()) return nullptr;
        // Only effect 2 triggers the one-second missiles. Wrath is a separate aura.
        Aura* pulse = patient->GetAura(33031, EFFECT_INDEX_2);
        if (!pulse || pulse->GetAuraDuration() <= 0 || !pulse->GetCasterGuid().IsCreature()
            || pulse->GetCasterGuid().GetEntry() != Boss
            || patient->IsImmuneToDamage(SPELL_SCHOOL_MASK_ARCANE)) return nullptr;
        return pulse;
    }

    bool FreeDamage(Player* bot, Unit* target)
    {
        // Normal Arcane Missiles pick a random player. Restore the tank ceiling
        // before the void transformation, even if casting delays the aura.
        return target && target->GetEntry() == Boss && target->GetMapId() == Eye
            && bot && bot->IsInCombat() && AllowsTarget(target) && target->GetHealthPercent() > 20.0f
            && !target->HasAura(Transform) && partypos::EngagedByParty(bot, target);
    }

    bool VoidPhase(Player* bot)
    {
        Creature* boss = Active(bot);
        return boss && boss->HasAura(Transform);
    }
}
