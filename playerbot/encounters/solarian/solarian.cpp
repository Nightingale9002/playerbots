#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/playerbot.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/BotSpecialization.h"
#include "Entities/Item.h"
#include "playerbot/PartySupply.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/tempest_keep/the_eye/the_eye.h"
#include "Spells/SpellAuras.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include <algorithm>
#include <cmath>
#include <cstring>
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

            unsigned firstRank = 0, secondRank = 0;

            void Add(Player* p, unsigned rank)
            {
                if (!first || rank < firstRank || (rank == firstRank && p->GetGUIDLow() < first->GetGUIDLow()))
                {
                    second = first;
                    secondRank = firstRank;
                    first = p;
                    firstRank = rank;
                }
                else if (!second || rank < secondRank || (rank == secondRank && p->GetGUIDLow() < second->GetGUIDLow()))
                {
                    second = p;
                    secondRank = rank;
                }
            }
        };

        bool Available(Player* p, Player* bot, bool fighting)
        {
            return p && p->GetPlayerbotAI() && !p->isRealPlayer() && !p->IsGameMaster()
                && p->IsInMap(bot) && p->IsAlive()
                && (fighting ? InRoom(p) : p->IsWithinDist2d(RoomX, RoomY, RoomRadius + 25.f)) && !p->HasCharmer()
                && !p->IsBeingTeleported();
        }

        Player* Collector(Player* bot, bool fighting)
        {
            Pair tanks;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!Available(p, bot, fighting) || !PlayerbotAI::IsTank(p) || (fighting && WearingArcaneSet(p))) continue;
                unsigned const rank = p->getClass() == CLASS_PALADIN ? 0u
                    : p->GetObjectGuid() == bot->GetGroup()->GetMainTankGuid() ? 1u : 2u;
                tanks.Add(p, rank);
            }
            return tanks.first;
        }

        Pair Posts(Player* bot, Pair* healers = nullptr)
        {
            bool const fighting = InFight(bot);
            auto const assigned = encountergroup::SolarianReceivers(bot);
            Pair receivers;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!Available(p, bot, fighting)) continue;
                if (healers && PlayerbotAI::IsHeal(p))
                    healers->Add(p, p->getClass() == CLASS_PALADIN ? 0u : 1u);
                if (p->GetGUIDLow() != assigned.first && p->GetGUIDLow() != assigned.second) continue;
                if (!PlayerbotAI::IsTank(p) || (fighting && !WearingArcaneSet(p))) continue;
                if (p->GetGUIDLow() == assigned.first) receivers.first = p;
                if (p->GetGUIDLow() == assigned.second) receivers.second = p;
            }
            return receivers;
        }

        int Post(Player* bot)
        {
            if (!bot->GetPlayerbotAI() || bot->isRealPlayer() || !PlayerbotAI::IsTank(bot)) return 0;
            Pair const pair = Posts(bot);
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
                if (attacker->GetEntry() == Boss && (attacker->HasAura(Transform)
                    || (PlayerbotAI::IsTank(bot) && AllowsTarget(attacker)))) return false;
                if (attacker->GetEntry() == Agent && !attacker->IsCrowdControlled()) followed = true;
            }
            return followed;
        }

        enum class Seat { Free, Ranged, Gather, Collector };

        Seat Stack(Player* bot, Creature* boss)
        {
            if (!boss || boss->HasAura(Transform)) return Seat::Free;
            bool const tank = PlayerbotAI::IsTank(bot);
            bool const split = !AllowsTarget(boss);
            // Stage during the five-second split warning. Release the post
            // on reappearance unless a live Agent still needs collecting.
            if (tank && bot == Collector(bot, true))
            {
                if (split) return Seat::Collector;
                if (Creature* add = GetClosestCreatureWithEntry(bot, Agent, RoomRadius))
                    if (partypos::EngagedByParty(bot, add)) return Seat::Collector;
            }
            if (split) return Seat::Gather;
            if (!tank && (PlayerbotAI::IsHeal(bot) || !bot->GetPlayerbotAI()->IsMelee(bot))) return Seat::Ranged;
            return Seat::Free;
        }

        // Anchor the raid on the entrance side through the split and return.
        // The collector comes to the raid even if Solarian changes portal.
        constexpr float StackX = 432.f, StackY = RoomY + 24.f;

        void ShootingPost(Player* bot, Creature* boss, float& x, float& y)
        {
            if (PlayerbotAI::IsHeal(bot)) return;
            float const maximum = partypos::UsableCombatCenterRange(bot, boss, partypos::ROLE_RANGED, false);
            float const minimum = bot->getClass() == CLASS_HUNTER
                ? partypos::HunterMinimumShotCenterRange(bot, boss) : 0.f;
            float const dx = x - boss->GetPositionX(), dy = y - boss->GetPositionY();
            float const distance = std::hypot(dx, dy);
            if (minimum > 0.f && distance < minimum + 2.f)
            {
                // Step back along the entrance side even if the boss is on the stack.
                y = boss->GetPositionY() + minimum + 2.f;
            }
            else if (distance > maximum - 2.f && maximum > 2.f)
            {
                float const scale = (maximum - 2.f) / distance;
                float const tx = boss->GetPositionX() + dx * scale;
                float const ty = boss->GetPositionY() + dy * scale;
                // Keep the entire arrival circle outside the Wrath handoff lane.
                if (std::hypot(tx - PostX, ty - PostY) >= 10.f + bot->GetCombatReach())
                {
                    x = tx;
                    y = ty;
                }
            }
        }
    }

    std::pair<unsigned,unsigned> ChooseReceivers(Player* scope)
    {
        // Freeze the two spare tanks before any member refreshes gear. Do not
        // promote DPS when a tank arrives late, dies or leaves the platform.
        Player* collector = Collector(scope, false);
        if (!collector) return {};
        Pair tanks;
        for (GroupReference* ref = scope->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* p = ref->getSource();
            if (!Available(p, scope, false) || p == collector || !PlayerbotAI::IsTank(p)
                || !playerbot::UsesFixedBotGear(p) || playerbot::FixedBotGearPhase(p) != 1) continue;
            auto const* spec = playerbot::GearSpecialization(p);
            if (spec && spec->role == playerbot::Tank) tanks.Add(p, 0);
        }
        if (!tanks.second) return {};
        return {tanks.first->GetGUIDLow(), tanks.second->GetGUIDLow()};
    }

    bool WearingArcaneSet(Player* bot)
    {
        Item* badge = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET1);
        Item* cloak = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_BACK);
        return badge && badge->GetEntry() == 31113 && cloak && cloak->GetEntry() == 30831;
    }

    std::string ReadyBrief(Player* scope)
    {
        if (!scope || !scope->GetGroup() || scope->GetMapId() != Eye) return {};
        Pair healers;
        Pair const posts = Posts(scope, &healers);
        if (!posts.first || !posts.second || !healers.second) return "大星术师需要一名接怪坦、两名奥抗坦和两名专职治疗，请检查阵容。";
        auto label = [](Player* p)
        {
            auto const* spec = playerbot::GearSpecialization(p);
            return std::to_string(1 + p->GetSubGroup()) + "队" + (spec ? spec->name : "队员");
        };
        Player* const collector = Collector(scope, InFight(scope));
        if (!collector) return "大星术师缺少接怪及虚空行者坦克，请检查阵容。";
        return "接怪和虚空行者：" + label(collector) + "。奥抗一号 " + label(posts.first) + " 由" + label(healers.first) + "主刷，二号 "
            + label(posts.second) + " 由" + label(healers.second) + "主刷。";
    }

    bool ArcaneGearFor(Player* bot)
    {
        return bot && bot->GetGroup() && bot->GetMapId() == Eye && Post(bot)
            && GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f);
    }

    Player* SoakPatient(Player* bot)
    {
        if (!InFight(bot) || !PlayerbotAI::IsHeal(bot)) return nullptr;
        Pair healers;
        Pair const pair = Posts(bot, &healers);
        Player* p = bot == healers.first ? pair.first : bot == healers.second ? pair.second : nullptr;
        // Free both healers for Missiles until the first handoff and between chains.
        return p && p->IsAlive() && (p->HasAura(Wrath) || p->HasAura(33044) || MissilePulse(p)) ? p : nullptr;
    }

    bool OwnsPost(Player* bot)
    {
        return InFight(bot) && bot->GetPlayerbotAI() && (Post(bot) || bot->HasAura(Wrath)
            || BringingAgent(bot) || Stack(bot, Active(bot)) != Seat::Free);
    }

    static bool SelectTankTargets(Player* bot, Creature* boss, std::vector<Unit*>& targets);

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (bot->getClass() == CLASS_WARLOCK && !bot->IsInCombat() && InRoom(bot)
            && partysupply::Available(bot) && !bot->IsMoving() && !bot->IsNonMeleeSpellCasted(false)
            && !bot->HasGCD(nullptr) && partysupply::ReadySoulstone(bot) && !partysupply::OpeningWindow(bot))
        {
            Pair const receivers = Posts(bot);
            if (receivers.first && receivers.second && GetClosestCreatureWithEntry(bot, Boss, RoomRadius + 25.f))
                for (Player* p : {receivers.first, receivers.second})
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
        Creature* boss = !post && !carrier && !clear ? Active(bot) : nullptr;
        Seat const seat = Stack(bot, boss);
        bool const bringing = !post && !carrier && !clear && BringingAgent(bot);
        bool const regroup = bringing || seat != Seat::Free;
        if (!post && !carrier && !clear && !regroup)
        {
            // Missile targets can change before a bear lands its first swing.
            // Approach on the same assignment as the tank FSM, even without
            // a current victim. Never chase through an outstanding add duty.
            if (!boss || !AllowsTarget(boss) || !PlayerbotAI::IsTank(bot)
                || bot->CanReachWithMeleeAttack(boss) || !bot->CanAttack(boss)
                || !ai->CanMove() || ai->IsJumping() || bot->IsFalling()
                || bot->IsNonMeleeSpellCasted(false, false, true)
                || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())) return false;
            std::vector<Unit*> targets;
            if (!SelectTankTargets(bot, boss, targets) || targets.empty() || targets.front() != boss) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (botmove::Reserve(bot, MovementOwner::BossMechanic))
                botmove::MoveTo(bot, boss, bot->GetCombinedCombatReach(boss, true) * 0.7f);
            return false;
        }
        if (!post && !regroup)
        {
            Pair const receivers = Posts(bot);
            if (!receivers.first && !receivers.second) return false;
        }
        // Auto Shot and wand repeat must not indefinitely block regrouping.
        if (regroup && bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        if (Player* patient = regroup ? SoakPatient(bot) : nullptr)
        {
            float const range = partypos::UsableCombatRange(bot, patient, partypos::ROLE_HEALER, false);
            if (!bot->IsWithinDistInMap(patient, range) || !bot->IsWithinLOSInMap(patient, true)) return false;
        }
        bool const collect = seat == Seat::Collector;
        float x = post ? PostX : carrier ? PostX - 3.f : StackX;
        float y = post ? PostY + (post == 1 ? -0.4f : 0.4f) : carrier ? PostY : StackY;
        if (collect) y -= 2.f; // Two yards in front of the ranged stack.
        else if (!bringing && seat == Seat::Gather && bot->getClass() == CLASS_HUNTER)
            y += partypos::HunterMinimumShotCenterRange(bot, boss) + 3.f;
        else if (!bringing && seat == Seat::Ranged)
            ShootingPost(bot, boss, x, y);
        if (!partypos::SafeFromHazards(bot, x, y)) return false;
        MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
        float const tolerance = !regroup ? 0.45f : collect ? 1.f : 2.f;
        if (partypos::ReachedPoint2d(bot, x, y, tolerance))
        {
            // Reserve movement only. Taunts, Consecration and attacks remain live.
            if (regroup && (collect || seat == Seat::Gather || bringing)
                && partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                botmove::Hold(bot, MovementOwner::BossMechanic);
            else if (!regroup && bot->IsMoving()) botmove::Stop(bot);
            return carrier || (post && ai->IsMelee(bot));
        }
        float z;
        if (!partypos::TerrainOK(bot->GetMap(), 21.f, x, y, z)) return false;
        char const* result = nullptr;
        if (!encounterposition::MoveToPoint(bot, {x, y, z}, {}, nullptr, 0.45f, false, &result))
            return carrier || (post && ai->IsMelee(bot));
        if ((!result || std::strcmp(result, "continuing") != 0) && bot->IsNonMeleeSpellCasted(false, false, true))
            bot->InterruptNonMeleeSpells(false);
        return !collect;
    }

    bool AllowsTarget(Unit const* target)
    {
        return !target || target->GetEntry() != Boss || target->GetMapId() != Eye
            || target->GetVisibility() != VISIBILITY_OFF;
    }

    bool ClearAgent(Player* bot, Unit* target)
    {
        return target && target->GetMapId() == Eye && target->GetEntry() == Agent
            && InFight(bot) && partypos::EngagedByParty(bot, target);
    }

    bool IsWave(Unit const* target)
    {
        return target && target->GetMapId() == Eye
            && (target->GetEntry() == Agent || target->GetEntry() == Priest);
    }

    Player* AssignedTank(Player* bot, Unit* target)
    {
        if (!target || !bot || target->GetMapId() != Eye
            || (target->GetEntry() != Boss && target->GetEntry() != Agent && target->GetEntry() != Priest)
            || !InFight(bot) || !target->IsInMap(bot) || !partypos::EngagedByParty(bot, target)) return nullptr;
        return Collector(bot, true);
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        Creature* boss = Active(bot);
        return boss && InFight(bot) && SelectTankTargets(bot, boss, targets);
    }

    static bool SelectTankTargets(Player* bot, Creature* boss, std::vector<Unit*>& targets)
    {
        // The normal-geared collector handles both waves and the Voidwalker.
        // An empty owned assignment keeps resistance tanks out of generic taunts.
        if (bot != Collector(bot, true)) return true;
        if (boss->HasAura(Transform) && AllowsTarget(boss) && PossibleAttackTargetsValue::AllowsTarget(boss, bot))
        {
            targets.push_back(boss);
            return true;
        }

        CreatureList wave;
        GetCreatureListWithEntryInGrid(wave, bot, {Agent, Priest}, RoomRadius);
        for (Creature* add : wave)
            if (partypos::EngagedByParty(bot, add) && PossibleAttackTargetsValue::AllowsTarget(add, bot))
                targets.push_back(add);
        if (targets.empty())
        {
            if (AllowsTarget(boss) && PossibleAttackTargetsValue::AllowsTarget(boss, bot))
                targets.push_back(boss);
            return true;
        }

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
