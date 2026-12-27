#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/playerbot.h"
#include "playerbot/BotMovement.h"
#include "playerbot/PartySupply.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/tempest_keep/the_eye/the_eye.h"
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

        constexpr uint32 Wrath = 33045;
        constexpr float PostX = 447.f, PostY = -362.6f;
        bool InRoom(Player* bot)
        {
            return bot && bot->IsInWorld() && bot->GetMapId() == Eye && bot->GetGroup()
                && bot->IsWithinDist2d(RoomX, RoomY, RoomRadius);
        }

        bool InFight(Player* bot)
        {
            if (!InRoom(bot) || !bot->IsAlive() || !bot->IsInCombat()) return false;
            auto* instance = bot->GetMap()->GetInstanceData();
            return instance && instance->GetData(TYPE_SOLARIAN) == IN_PROGRESS;
        }

        // Choose the same two players during ready and combat. Death never
        // promotes an unprotected member into a vacant receiving position.
        struct Pair
        {
            Player* first = nullptr;
            Player* second = nullptr;

            void Add(Player* p)
            {
                if (!first || p->GetGUIDLow() < first->GetGUIDLow())
                {
                    second = first;
                    first = p;
                }
                else if (!second || p->GetGUIDLow() < second->GetGUIDLow()) second = p;
            }
        };

        Pair Posts(Player* bot, Pair* healers = nullptr)
        {
            Pair mages;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->GetPlayerbotAI() || p->IsGameMaster() || !p->IsInMap(bot)) continue;
                if (p->getClass() == CLASS_MAGE) mages.Add(p);
                else if (healers && p->getClass() == CLASS_PALADIN && PlayerbotAI::IsHeal(p))
                    healers->Add(p);
            }
            return mages;
        }

        int Post(Player* bot)
        {
            if (bot->getClass() != CLASS_MAGE) return 0;
            Pair const pair = Posts(bot);
            if (!pair.second) return 0;
            return bot == pair.first ? 1 : bot == pair.second ? 2 : 0;
        }

        Creature* Active(Player* bot)
        {
            if (!bot || !bot->IsInWorld() || bot->GetMapId() != Eye || !bot->IsInCombat()
                || !bot->IsWithinDist2d(RoomX, RoomY, RoomRadius)) return nullptr;
            // The Eye does not store Solarian in the instance creature store.
            Creature* boss = GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f);
            return boss && partypos::EngagedByParty(bot, boss) ? boss : nullptr;
        }

        bool BringingAgent(Player* bot)
        {
            bool followed = false;
            for (Unit* attacker : bot->getAttackers())
            {
                if (!attacker || !attacker->IsAlive() || attacker->GetVictim() != bot) continue;
                if (attacker->GetEntry() == Boss && attacker->HasAura(Transform)) return false;
                if (attacker->GetEntry() == Agent && !attacker->IsCrowdControlled()) followed = true;
            }
            return followed;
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

    bool ArcaneGearFor(Player* bot)
    {
        return InRoom(bot) && Post(bot) && GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f);
    }

    Player* SoakPatient(Player* bot)
    {
        if (!InFight(bot) || bot->getClass() != CLASS_PALADIN || !PlayerbotAI::IsHeal(bot)) return nullptr;
        Pair healers;
        Pair const pair = Posts(bot, &healers);
        if (!pair.second) return nullptr;
        Player* p = bot == healers.first ? pair.first : bot == healers.second ? pair.second : nullptr;
        // Free both healers for Missiles until the first handoff and between chains.
        return p && p->IsAlive() && (p->HasAura(Wrath) || p->HasAura(33044) || MissilePulse(p)) ? p : nullptr;
    }

    bool OwnsPost(Player* bot)
    {
        return InFight(bot) && (Post(bot) || bot->HasAura(Wrath) || BringingAgent(bot));
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (bot->getClass() == CLASS_WARLOCK && !bot->IsInCombat() && InRoom(bot)
            && partysupply::Available(bot) && !bot->IsMoving() && !bot->IsNonMeleeSpellCasted(false)
            && !bot->HasGCD(nullptr) && partysupply::ReadySoulstone(bot) && !partysupply::OpeningWindow(bot))
        {
            Pair const mages = Posts(bot);
            if (mages.second && GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f))
                for (Player* p : {mages.first, mages.second})
                    if (p->IsAlive() && !partysupply::SoulstoneBound(p) && partysupply::TrySoulstone(ai, p))
                        return true;
        }
        if (!InFight(bot)) return false;
        int const post = Post(bot);
        bool const carrier = !post && bot->HasAura(Wrath);
        // 33048 selects the closest other player. Stand off from the pair
        // even while delivering, then immediately clear their handoff lane.
        bool const clear = !post && !carrier && bot->IsWithinDist2d(PostX, PostY, 8.f);
        // Agents chase random players. Bring their victims to the same side
        // of the room without dragging the Wrath pair or cutting off a heal.
        bool const regroup = !post && !carrier && !clear && BringingAgent(bot);
        if (!post && !carrier && !clear && !regroup) return false;
        if (!post && !regroup && !Posts(bot).second) return false;
        if (regroup && (bot->IsNonMeleeSpellCasted(false) || SoakPatient(bot))) return false;
        float const x = post ? PostX : carrier ? PostX - 3.f : 432.f;
        float const y = post ? PostY + (post == 1 ? -0.4f : 0.4f) : carrier ? PostY : -354.f;
        if (!partypos::SafeFromHazards(bot, x, y)) return false;
        if (partypos::ReachedPoint2d(bot, x, y, regroup ? 4.f : 0.45f))
        {
            if (!regroup && bot->IsMoving()) botmove::Stop(bot);
            return carrier;
        }
        if (bot->IsNonMeleeSpellCasted(false)) bot->InterruptNonMeleeSpells(false);
        botmove::MoveTo(bot, x, y, 17.5f, {false, 0.45f});
        return true;
    }

    bool AllowsTarget(Unit const* target)
    {
        return !target || target->GetEntry() != Boss || target->GetMapId() != Eye
            || target->GetVisibility() != VISIBILITY_OFF;
    }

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
        // Reappearance does not despawn the agents. Keep the normal area
        // rotation available through the overlap, including during invisibility.
        if (!InFight(bot)) return nullptr;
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
