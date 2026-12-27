#include "playerbot/encounters/alar/alar.h"
#include "playerbot/BotMovement.h"
#include "playerbot/MovementPlanningTick.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace ai::alar
{
    namespace
    {
        constexpr unsigned Eye = 550, Alar = 19514, Ember = 19551;
        constexpr unsigned Flight = 31514, Quills = 34229, Melt = 35410, Dive = 35367;
        using Point = spread::Point;
        // Upper lip and lower fire team. The inner posts are inside the ring
        // of 24 quill impacts (radius 92 around 333.218,-0.5324, splash 35).
        constexpr Point Lip[] = {{335.5f,59,18}, {388.2f,32,20}, {389,-32.5f,20}, {333.5f,-60.5f,18}};
        // Upper gallery bends outwards between the perches. Give the shared
        // planner a nearby post on the same walkable ledge, not a chord
        // through the lower room. Each adjacent navmesh leg is under 37 yd.
        constexpr Point Gallery[] = {Lip[0], {364,78,19}, {389,66,20},
            Lip[1], {420,16,20}, {420,-16,20}, Lip[2], {389,-67,20}, {364,-79,19}, Lip[3]};

        constexpr Point Ramp[] = {{299,38,-2.63f}, {299,-38,-2.63f}};
        constexpr Point Ascent[][3] = {
            {Ramp[0], {285,47,1.46f}, {307,65,12.11f}},
            {Ramp[1], {285,-47,0.92f}, {307,-65,11.91f}}
        };

        Point const& PlatformPost(Player* bot, unsigned platform)
        {
            auto dist = [bot](Point p) { return bot->GetDistance2d(p.x, p.y); };
            // The floor also has walkable mesh directly beneath each lip.
            // Enter by the nearer end of the requested gallery section and
            // finish an ascent already in progress even if the boss moves.
            if (bot->GetPositionZ() < 14.f)
            {
                unsigned const side = bot->GetPositionZ() > 0.f ? (bot->GetPositionY() < 0.f) : (platform >= 2);
                auto const* ramp = Ascent[side];
                if (dist(ramp[0]) > 18.f && dist(ramp[1]) > 18.f && dist(ramp[2]) > 18.f)
                    return ramp[0];
                // On the lower floor a shortcut to the second bend passes
                // underneath the ramp. Keep the first bend as the path goal.
                if (bot->GetPositionZ() <= 0.f) return ramp[1];
                auto const* nearPost = std::min_element(ramp, ramp + 3,
                    [&](Point a, Point b) { return dist(a) < dist(b); });
                return nearPost == ramp + 2 ? Gallery[side ? 9 : 0] : nearPost[1];
            }
            auto const* nearest = std::min_element(Gallery, Gallery + 10,
                [&](Point a, Point b) { return dist(a) < dist(b); });
            auto const* goal = Gallery + 3 * platform;
            if (nearest == goal) return *goal;
            return nearest < goal ? nearest[1] : nearest[-1];
        }
        constexpr Point Floor[] = {{334,48,-2.63f}, {376,24,-2.63f}, {376,-24,-2.63f}, {334,-48,-2.63f}};
        // Keep healers back from the wall so the lip does not occlude the tank.
        constexpr Point Support[] = {{335,32,-2.38f}, {365,20,-2.38f}, {365,-20,-2.38f}, {334,-32,-2.38f}};
        constexpr Point EmberPost{338,0,-2.63f};
        // Rebirth knocks back within 15 yd. Keep the pickup closest but outside.
        constexpr Point EmberRebirth{334,-29,-2.63f};
        constexpr Point Pickup{314,-1,-2.63f}, Outside{305,-1,-2.63f};

        Creature* Active(Player* bot)
        {
            if (!bot || bot->GetMapId() != Eye || !bot->GetGroup() || !bot->IsInWorld()
                || !bot->IsAlive() || bot->IsBeingTeleported()) return nullptr;
            auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss = instance ? instance->GetSingleCreatureFromStorage(Alar, true) : nullptr;
            if (!boss || !boss->IsAlive() || !boss->IsInCombat() || boss->GetCombatManager().IsInEvadeMode())
                return nullptr;
            return boss->getThreatManager().HasThreat(bot) || partypos::EngagedByParty(bot, boss) ? boss : nullptr;
        }

        enum class Stage { Platform, Retreat, Rebirth, Ground, Diving };
        struct Scene
        {
            Stage stage;
            unsigned platform = 0;
            bool landed = false;
        };

        Scene Observe(Creature* boss)
        {
            // Flight is applied on aggro and removed by RemoveAllAurasOnDeath.
            // Diving also goes to the high centre, but never has Flight.
            if (boss->getStandState() == UNIT_STAND_STATE_DEAD) return {Stage::Rebirth};
            if (!boss->HasAura(Flight))
                return {boss->HasAura(Dive) || boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)
                    ? Stage::Diving : Stage::Ground};
            bool const landed = boss->movespline->Finalized();
            auto const end = landed ? G3D::Vector3(boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ())
                : boss->movespline->FinalDestination();
            if (!boss->HasAura(Quills))
                for (unsigned i = 0; i < 4; ++i)
                    if (std::hypot(end.x - Lip[i].x, end.y - Lip[i].y) < 8.f)
                        return {Stage::Platform, i, landed};
            return {Stage::Retreat};
        }

        struct Duty
        {
            Player* lead = nullptr;
            Player* next = nullptr;
            Player* collector = nullptr;
        };

        Duty Assign(Player* bot, Creature* boss, Scene scene)
        {
            // Keep the marked MT, then a second platform tank. Prefer a spare
            // paladin for Embers. Recompute from living members on each decision.
            std::vector<Player*> tanks;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (p && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && !p->IsGameMaster()
                    && !p->IsBeingTeleported() && PlayerbotAI::IsTank(p)) tanks.push_back(p);
            }
            if (tanks.empty()) return {};
            auto rank = [main = bot->GetGroup()->GetMainTankGuid()](Player* p)
            {
                return std::make_tuple(p->GetObjectGuid() != main, p->getClass() == CLASS_PALADIN, p->GetGUIDLow());
            };
            std::sort(tanks.begin(), tanks.end(), [&](Player* a, Player* b) { return rank(a) < rank(b); });
            Duty d{tanks[0], tanks.size() > 1 ? tanks[1] : nullptr, tanks.size() > 2 ? tanks.back() : nullptr};
            if (scene.stage == Stage::Platform)
            {
                if (d.next && scene.platform % 2) std::swap(d.lead, d.next);
            }
            else if (scene.stage == Stage::Ground)
            {
                // Do not taunt back on aura expiry. If both are melted keep the
                // current tank until a clean replacement actually exists.
                auto holder = std::find(tanks.begin(), tanks.end(), boss->GetVictim());
                auto rankClean = [&](Player* p)
                {
                    return std::make_tuple(p->HasAura(Melt), p == d.collector, boss->GetDistance(p));
                };
                auto clean = std::min_element(tanks.begin(), tanks.end(),
                    [&](Player* a, Player* b) { return rankClean(a) < rankClean(b); });
                if (holder != tanks.end() && ((!(*holder)->HasAura(Melt) && *holder != d.collector) || (*clean)->HasAura(Melt)))
                    d.lead = *holder;
                else d.lead = *clean;
                if (d.lead == d.collector || !d.collector)
                    d.collector = tanks[0] != d.lead ? tanks[0] : tanks.size() > 1 ? tanks[1] : nullptr;
            }
            return d;
        }

        bool Ready(Scene scene)
        {
            return scene.stage == Stage::Ground || (scene.stage == Stage::Platform && scene.landed);
        }

        // A rescue chase from below the gallery cuts through the lower hall.
        // Let the platform route own the approach until melee can connect.
        bool CanEngage(Player* bot, Creature* boss, Scene scene)
        {
            return Ready(scene) && (scene.stage != Stage::Platform || bot->CanReachWithMeleeAttack(boss));
        }

        bool Secured(Player* bot, Unit* ember)
        {
            return bot->getClass() == CLASS_PALADIN && ember->GetVictim() == bot
                && tanksplit::HasSecuredMob(*ember, *bot, tanksplit::ThreatLead(*ember, *bot));
        }

        unsigned SupportPost(Player* bot, unsigned platform)
        {
            // Crossing between the end platforms takes longer than a wounded
            // tank can survive. Keep one Holy paladin covering each end.
            if (bot->getClass() != CLASS_PALADIN || !PlayerbotAI::IsHeal(bot)) return platform;
            bool lower = false, higher = false;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == bot || p->getClass() != CLASS_PALADIN || !p->IsAlive()
                    || !p->IsInWorld() || !p->IsInMap(bot) || p->IsGameMaster()
                    || p->IsBeingTeleported() || !PlayerbotAI::IsHeal(p)) continue;
                if (p->GetGUIDLow() < bot->GetGUIDLow()) lower = true;
                else higher = true;
            }
            return lower == higher ? platform : lower ? 3u : 0u;
        }

        Point const& NearestFloor(Player* bot)
        {
            auto distance = [bot](Point p) { return bot->GetDistance2d(p.x, p.y); };
            return *std::min_element(Floor, Floor + 4,
                [&](Point a, Point b) { return distance(a) < distance(b); });
        }

        bool Move(Player* bot, Point goal, bool descend, float tolerance = 1.5f, Point const* jumpPost = nullptr)
        {
            if (!partypos::SafeFromHazards(bot, goal.x, goal.y)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (!botmove::Reserve(bot, MovementOwner::BossMechanic)) return false;
            if (partypos::ReachedPoint2d(bot, goal.x, goal.y, tolerance))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }

            // Running to the floor via a ramp from the far lip takes >100 yd.
            // JumpAction owns collision, trajectory, landing and fall handling.
            if (descend && bot->GetPositionZ() > 3.f)
            {
                Point const& low = jumpPost ? *jumpPost : NearestFloor(bot);
                if (botmove::JumpTo(bot, low.x, low.y, low.z, false,
                    [bot](WorldPosition const& p, std::vector<WorldPosition> const&)
                    {
                        return p.getZ() < bot->GetPositionZ() - 2.f && partypos::SafeFromHazards(bot, p.getX(), p.getY());
                    })) return true;
            }
            char const* failure = nullptr;
            bool const moving = encounterposition::MoveToPoint(bot, goal, {}, nullptr, tolerance, false,
                &failure, spread::RouteEnd::Advance);
            if (!moving && failure && PlayerbotAI::IsTank(bot) && movementplanning::Frame::Allowed())
            {
                static thread_local uint32 lastReport = 0;
                uint32 const now = WorldTimer::getMSTime();
                if (!lastReport || WorldTimer::getMSTimeDiff(lastReport, now) >= 5000)
                {
                    lastReport = now;
                    sLog.outError("[ALAR-ROUTE] inst=%u guid=%u from=%.1f,%.1f,%.1f to=%.1f,%.1f,%.1f failure=%s",
                        bot->GetInstanceId(), bot->GetGUIDLow(), bot->GetPositionX(), bot->GetPositionY(),
                        bot->GetPositionZ(), goal.x, goal.y, goal.z, failure);
                }
            }
            return moving;
        }

        bool AfterDive(PlayerbotAI* ai, Creature* boss, bool pickup)
        {
            // 35181 is shared at the instant Al'ar teleports. The visual also
            // has a cast time at the high centre, before its aura exists.
            // Only react to the grounded, untargetable phoenix after impact.
            if (boss->HasAura(Dive) || !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)
                || boss->GetPositionZ() > 3.f)
                return false;
            Player* bot = ai->GetBot();
            if (ai->IsJumping() || bot->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)
                || bot->GetMotionMaster()->IsBotKnockback() || bot->GetPositionZ() > 3.f)
                return false;

            // 35369 hits within 15 yd. Approach its edge with the boss tanks
            // only. Never drag a distant Ember pack back through the raid.
            float const x = boss->GetPositionX(), y = boss->GetPositionY();
            float const dx = bot->GetPositionX() - x, dy = bot->GetPositionY() - y;
            float const range = std::hypot(dx, dy);
            bool const escape = range < 16.5f;
            if (!escape && (!pickup || range <= 18.f)) return false;
            float const bearing = range > 0.1f ? std::atan2(dy, dx) : std::atan2(-0.77f - y, 333.59f - x);
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (!botmove::Reserve(bot, MovementOwner::BossMechanic)) return false;
            // Use exact routes: a partial route against the west wall may
            // still end inside the blast. Try either side of an obstruction.
            for (float offset : {0.f, 0.5f, -0.5f})
            {
                Point const goal{x + 17.5f * std::cos(bearing + offset),
                    y + 17.5f * std::sin(bearing + offset), boss->GetPositionZ()};
                if (!partypos::SafeFromHazards(bot, goal.x, goal.y)) continue;
                if (escape && bot->IsNonMeleeSpellCasted(false, false, true))
                    bot->InterruptNonMeleeSpells(false);
                if (botmove::MoveTo(bot, goal.x, goal.y, goal.z, {false, 0.5f})) return true;
                if (!movementplanning::Frame::Allowed()) break;
            }
            return false;
        }
    }

    Player* CombatTank(Player* bot, Unit* target)
    {
        // Resolve the same duty as TankTargets without re-entering attack
        // admission. The ready-check assignment still owns the initial pull.
        if (!target || target->GetEntry() != Alar || !target->IsCreature()
            || !target->IsInCombat() || target != Active(bot)) return nullptr;
        Creature* boss = static_cast<Creature*>(target);
        Scene const scene = Observe(boss);
        if (!Ready(scene)) return nullptr;
        Player* lead = Assign(bot, boss, scene).lead;
        return lead && CanEngage(lead, boss, scene) ? lead : nullptr;
    }

    Player* OpeningTank(Player* bot, Unit* target)
    {
        if (!target || target->GetEntry() != Alar || !target->IsCreature() || target->GetMapId() != Eye
            || target->IsInCombat() || !bot || !bot->GetGroup() || !bot->IsInMap(target)) return nullptr;
        // The ranged opener can be the tank already assigned to the next perch.
        // The first pickup and hunter redirect belong to the first platform.
        return Assign(bot, static_cast<Creature*>(target), Scene{Stage::Platform}).lead;
    }

    bool WisdomCollector(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || !PlayerbotAI::IsTank(bot)) return false;
        Creature* boss = Active(bot);
        return boss && Assign(bot, boss, Observe(boss)).collector == bot;
    }

    bool HoldConsecration(Player* bot)
    {
        if (!WisdomCollector(bot)) return false;
        // Do not refresh a ground effect over a secured Ember while picking
        // up another. Existing ticks and reflected damage resolve normally.
        for (Unit* add : bot->getAttackers())
            if (add->GetEntry() == Ember && add->IsAlive() && bot->IsWithinDistInMap(add, 8.f)
                && Secured(bot, add)) return true;
        return false;
    }

    bool OwnsPost(Player* bot)
    {
        Creature* boss = Active(bot);
        if (!boss) return false;
        if (boss->getStandState() == UNIT_STAND_STATE_DEAD) return true;
        return boss->HasAura(Flight) && (!bot->GetVictim() || bot->GetVictim()->GetEntry() != Ember);
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        Creature* boss = Active(bot);
        if (!boss) return false;
        Scene const scene = Observe(boss);
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const cover = scene.stage == Stage::Ground && !tank
            && bot->getClass() == CLASS_PALADIN && PlayerbotAI::IsHeal(bot);
        Duty const d = tank || cover ? Assign(bot, boss, scene) : Duty{};
        if (bot->GetVictim() == boss && (!Ready(scene) || (tank && (d.lead != bot || !CanEngage(bot, boss, scene)))))
            bot->AttackStop();
        Unit* const carried = bot->GetVictim();
        if (carried && carried->GetEntry() == Ember
            && (d.collector != bot || scene.stage == Stage::Retreat || Secured(bot, carried)))
            bot->AttackStop();
        if (!partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
            return false;
        if (scene.stage == Stage::Diving)
            return AfterDive(ai, boss, tank && bot != d.collector && (bot == d.lead || bot == d.next));
        if (scene.stage == Stage::Ground)
        {
            // Ember Blast can strand the collector and ranged players on the
            // upper gallery. Let the knockback finish before rejoining the floor.
            if (bot->GetPositionZ() > 3.f)
            {
                if (ai->IsJumping() || bot->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return true;
                // From the west wall the lower firing posts can be beyond
                // JumpTowards sight range. The ramp foot is on the same floor.
                Point const* low = &NearestFloor(bot);
                for (Point const& foot : Ramp)
                    if (bot->GetDistance2d(foot.x, foot.y) < bot->GetDistance2d(low->x, low->y)
                        && partypos::SafeFromHazards(bot, foot.x, foot.y))
                        low = &foot;
                return Move(bot, *low, true, 1.5f, low);
            }
            // After a dive, the two tanks can be on opposite sides of the
            // raid. Regain range on both before the next heal without
            // interrupting a cast or following either tank onto the gallery.
            if (cover && d.lead && d.collector && d.collector->getClass() == CLASS_PALADIN
                && (bot->GetDistance(d.collector) > 32.f || bot->GetDistance(d.lead) > 32.f)
                && !bot->IsNonMeleeSpellCasted(false) && !ai->IsJumping() && !bot->IsFalling()
                && !bot->hasUnitState(UNIT_STAT_PROPELLED))
            {
                Point const middle{(d.lead->GetPositionX() + d.collector->GetPositionX()) * 0.5f,
                    (d.lead->GetPositionY() + d.collector->GetPositionY()) * 0.5f, EmberPost.z};
                Move(bot, middle, false);
            }
            // The southern post is only for Rebirth. Once grounded, regroup
            // near the healers after each pickup or Dive Bomb escape. Leave
            // movement free for a loose Ember and for ordinary fire avoidance.
            if (bot == d.collector && bot->getClass() == CLASS_PALADIN
                && (!carried || (carried->GetEntry() == Ember && carried->GetVictim() == bot))
                && !ai->IsJumping() && !bot->IsFalling() && !bot->hasUnitState(UNIT_STAT_PROPELLED)
                && !partypos::ReachedPoint2d(bot, EmberPost.x, EmberPost.y, 4.f))
                Move(bot, EmberPost, false);
            // The off tank must be close enough for a melee taunt when Melt
            // lands. Leave charge recovery and fire avoidance to normal combat.
            if (tank && bot != d.lead && bot != d.collector && !bot->CanReachWithMeleeAttack(boss)
                && partypos::SafeFromHazards(bot, boss->GetPositionX(), boss->GetPositionY()))
            {
                MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                if (botmove::Reserve(bot, MovementOwner::BossMechanic))
                    return botmove::MoveTo(bot, boss, 4.f);
            }
            return false;
        }
        if (ai->IsJumping()) return true;
        if (scene.stage == Stage::Rebirth)
            return Move(bot, d.lead == bot ? Pickup : d.collector == bot ? EmberRebirth : Outside, true);
        if (scene.stage == Stage::Retreat)
        {
            // The two possible landings after Quills are 0 and 3. Stage each
            // tank on its own safe side until a real destination is visible.
            if (bot != d.lead && bot != d.next && bot->GetDistance2d(333.218f, -0.5324f) < 53.f)
                return false;
            Point const goal = d.lead == bot ? Ramp[0] : d.next == bot ? Ramp[1] : Outside;
            return Move(bot, goal, true);
        }
        if (d.lead == bot || d.next == bot)
        {
            // Melee range alone can leave the tank hidden behind the ledge.
            unsigned const post = (scene.platform + (d.next == bot ? 1 : 0)) % 4;
            Point const& goal = PlatformPost(bot, post);
            return Move(bot, goal, false, &goal == Gallery + 3 * post ? 0.4f : 1.5f);
        }

        // Stay below the upper ring. Give the collector the normal pickup
        // movement even before it has a victim; never reserve its floor post.
        if (bot->GetPositionZ() > 3.f) return Move(bot, Floor[scene.platform], true);
        if (bot == d.collector)
        {
            // Once an Ember is secured, bring it away from the fire team.
            // An unclaimed add still gets normal tank pickup and movement.
            if (carried && carried->GetEntry() == Ember && carried->GetVictim() == bot)
                Move(bot, EmberPost, false);
            return false;
        }
        if (bot->GetVictim() && bot->GetVictim()->GetEntry() == Ember) return false;
        // Creature melee reach ignores vertical separation. The drop points
        // are directly under the perches, so keep the raid at the inner posts.
        Move(bot, Support[SupportPost(bot, scene.platform)], false);
        return false;
    }

    bool AllowsTarget(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != Eye || (target->GetEntry() != Alar && target->GetEntry() != Ember)) return true;
        Creature* boss = Active(bot);
        if (!boss) return true;
        Scene const scene = Observe(boss);
        if (target == boss && !Ready(scene)) return false;
        // A dying Ember can knock its tank across the room into the quill ring.
        if (target->GetEntry() == Ember && scene.stage == Stage::Retreat) return false;
        if (!PlayerbotAI::IsTank(bot))
        {
            // Keep DPS on Al'ar. Detonating the held pack at Rebirth
            // knocks the collector out of reach of the next Dive Bomb adds.
            if (target->GetEntry() == Ember) return false;
            return target != boss || scene.stage != Stage::Platform || !bot->GetPlayerbotAI()
                || !bot->GetPlayerbotAI()->IsMelee(bot) || PlayerbotAI::IsHeal(bot);
        }
        Duty const d = Assign(bot, boss, scene);
        return target == boss ? bot == d.lead && CanEngage(bot, boss, scene) : bot == d.collector && !Secured(bot, target);
    }

    bool FreeRangedDamage(Player* bot, Unit* target)
    {
        // Phase one selects reachable melee targets ahead of ranged threat.
        // The opening pickup, attack admission and elite AoE gates still apply.
        return target && target->GetEntry() == Alar && target->GetMapId() == Eye
            && target->HasAura(Flight) && Active(bot) == target
            && Ready(Observe(static_cast<Creature*>(target)))
            && !PlayerbotAI::IsTank(bot) && !target->CanReachWithMeleeAttack(bot);
    }

    bool Priority(Player* bot, Unit* target)
    {
        return target && target->GetEntry() == Ember && target->GetMapId() == Eye
            && target->IsAlive() && target->IsInCombat() && Active(bot);
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets, Unit*& handoff)
    {
        Creature* boss = Active(bot);
        if (!boss) return false;
        Scene const scene = Observe(boss);
        Duty const d = Assign(bot, boss, scene);
        handoff = nullptr;
        if (d.lead == bot && CanEngage(bot, boss, scene) && bot->CanAttack(boss)
            && PossibleAttackTargetsValue::AllowsDamageTarget(boss, bot))
        {
            targets.push_back(boss);
            if (boss->GetVictim() && boss->GetVictim() != bot) handoff = boss;
        }
        if (d.collector == bot && scene.stage != Stage::Retreat)
        {
            CreatureList embers;
            GetCreatureListWithEntryInGrid(embers, bot, Ember, 90.f);
            for (Creature* add : embers)
                if (add->IsAlive() && add->IsInCombat() && bot->CanAttack(add)
                    && partypos::EngagedByParty(bot, add) && PossibleAttackTargetsValue::AllowsDamageTarget(add, bot))
                    targets.push_back(add);
            auto rank = [bot](Unit* u) { return std::make_tuple(u->GetVictim() == bot, bot->GetDistance(u), u->GetGUIDLow()); };
            std::sort(targets.begin(), targets.end(), [&](Unit* a, Unit* b) { return rank(a) < rank(b); });
        }
        return true;
    }
}
