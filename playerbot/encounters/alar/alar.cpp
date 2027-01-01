#include "playerbot/encounters/alar/alar.h"
#include "playerbot/BotMovement.h"
#include "playerbot/SpreadGeometry.h"
#include "Entities/Pet.h"
#include "Spells/Spell.h"
#include "playerbot/EncounterStateStore.h"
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
        // The phase-one death blast (34341) hits within 8 yd. Stay in
        // melee on the same ledge, outside that blast, before the last hit.
        constexpr Point BlastPost[] = {{335.5f,71,19.04f}, {400.2f,32,19.94f},
            {401,-32.5f,19.94f}, {333.5f,-72.5f,18.96f}};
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
        constexpr Point Outside{305,-1,-2.63f};

        // Approach from the side where the tank landed. A fixed pickup across
        // the room sends both bears through the blast just as Rebirth hits.
        Point RebirthPost(Player* bot, Player* lead, Player* collector)
        {
            Point const centre{333.589f, -.768249f, Outside.z};
            if (bot == lead || bot == collector || PlayerbotAI::IsTank(bot))
            {
                float const bearing = std::atan2(bot->GetPositionY() - centre.y, bot->GetPositionX() - centre.x);
                return spread::InnerRingPoint(centre, bot == lead ? 19.f : bot == collector ? 29.f : 23.f,
                    bearing, 0, 1);
            }
            // Leave the centre clear of rebirth knockback. Use stable slots
            // within each role so a death does not rotate everyone else.
            auto lane = [](Player* p)
            {
                if (PlayerbotAI::IsHeal(p)) return 1;
                if (p->GetPlayerbotAI() && p->GetPlayerbotAI()->IsMelee(p)) return 2;
                return 0;
            };
            int const role = lane(bot);
            unsigned index = 0, count = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == lead || p == collector || p->IsGameMaster() || !p->IsInMap(bot)
                    || PlayerbotAI::IsTank(p) || lane(p) != role)
                    continue;
                ++count;
                if (p->GetGUIDLow() < bot->GetGUIDLow()) ++index;
            }
            if (!count) return Outside;
            if (role == 2)
                return spread::InnerRingPoint(centre, 21.f, .81f, index, count);
            if (role == 1)
                return spread::InnerRingPoint(centre, 19.f, .2443461f, index, count);
            return spread::InnerRingPoint(centre, 27.f, 0.f, index, count);
        }

        Point CollectorPost(unsigned platform)
        {
            Point const& line = Support[platform];
            float const dx = EmberPost.x - line.x, dy = EmberPost.y - line.y;
            float const scale = 21.f / std::hypot(dx, dy);
            return {line.x + dx * scale, line.y + dy * scale, EmberPost.z};
        }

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
            // The script stands up before Rebirth actually hits.
            Spell* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (boss->getStandState() == UNIT_STAND_STATE_DEAD
                || (cast && cast->m_spellInfo->Id == 34342 && cast->getState() != SPELL_STATE_FINISHED))
                return {Stage::Rebirth};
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
            bool bridge = false;
            bool stageNext = false;
        };

        struct PlatformSides
        {
            ObjectGuid north, south, collector;
            ObjectGuid otherNorth, otherSouth;
            uint32 group = 0;
            uint32 platformStart = 0;
            unsigned platform = 4;
            bool retreating = false, bridge = false;
        };

        Duty Assign(Player* bot, Creature* boss, Scene scene)
        {
            // Resolve live actors every tick. The opening pair owns alternating
            // platforms; changing position during Quills must not swap their duties.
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
            if (scene.stage == Stage::Platform || scene.stage == Stage::Retreat)
            {
                encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(boss->GetMap()),
                    boss->GetInstanceId(), boss->GetGUIDLow()};
                auto sides = encounterstate::SharedStore<PlatformSides>().Get(key, WorldTimer::getMSTime());
                uint32 const group = bot->GetGroup()->GetId();
                if (sides->group != group)
                {
                    *sides = PlatformSides{};
                    sides->group = group;
                }
                auto resolve = [&](ObjectGuid guid) -> Player*
                {
                    for (Player* tank : tanks)
                        if (tank->GetObjectGuid() == guid) return tank;
                    return nullptr;
                };
                if (!boss->IsInCombat())
                {
                    sides->platform = 4;
                    sides->bridge = sides->retreating = false;
                    if (!resolve(sides->north) || !resolve(sides->south)
                        || (!sides->collector.IsEmpty() && !resolve(sides->collector)))
                    {
                        *sides = PlatformSides{};
                        sides->group = group;
                    }
                }
                if (sides->north.IsEmpty() && tanks.size() >= 2)
                {
                    Player* first = nullptr;
                    Player* second = nullptr;
                    Player* paladin = nullptr;
                    for (Player* tank : tanks)
                    {
                        if (tank->getClass() == CLASS_PALADIN && !paladin) paladin = tank;
                        if (tank->getClass() != CLASS_DRUID) continue;
                        if (!first) first = tank;
                        else if (!second) second = tank;
                    }
                    if (second && (paladin || tanks.size() == 2))
                    {
                        sides->north = first->GetObjectGuid();
                        sides->south = second->GetObjectGuid();
                        if (paladin) sides->collector = paladin->GetObjectGuid();
                        sLog.outString("[ALAR-POST] inst=%u group=%u platforms=1/3:%u,2/4:%u collector=%u",
                            boss->GetInstanceId(), group, first->GetGUIDLow(), second->GetGUIDLow(), paladin ? paladin->GetGUIDLow() : 0u);
                    }
                }
                if (!sides->north.IsEmpty())
                {
                    if (sides->collector.IsEmpty())
                        for (Player* tank : tanks)
                            if (tank->getClass() == CLASS_PALADIN)
                            {
                                sides->collector = tank->GetObjectGuid();
                                break;
                            }
                    Player* first = resolve(sides->north);
                    Player* second = resolve(sides->south);
                    if (first || second)
                    {
                        d.lead = first ? first : second;
                        d.next = first ? second : nullptr;
                        d.collector = resolve(sides->collector);
                    }
                }
                else if (d.next && boss->IsInCombat())
                {
                    // Preserve the original side selection for non-standard groups.
                    if (scene.stage == Stage::Retreat && !sides->retreating)
                    {
                        bool const reverse = d.next->GetPositionY() > d.lead->GetPositionY();
                        sides->otherNorth = (reverse ? d.next : d.lead)->GetObjectGuid();
                        sides->otherSouth = (reverse ? d.lead : d.next)->GetObjectGuid();
                    }
                    if (sides->otherNorth == d.next->GetObjectGuid() && sides->otherSouth == d.lead->GetObjectGuid())
                        std::swap(d.lead, d.next);
                }
                if (scene.stage == Stage::Retreat)
                {
                    sides->retreating = true;
                    sides->platform = 4;
                }
                else if (sides->retreating)
                {
                    sides->bridge = true;
                    sides->retreating = false;
                }
                if (scene.stage == Stage::Platform && sides->bridge)
                {
                    Player* landing = scene.platform == 3 && d.next ? d.next : d.lead;
                    if ((scene.platform != 0 && scene.platform != 3)
                        || (scene.landed && landing->CanReachWithMeleeAttack(boss))) sides->bridge = false;
                    d.bridge = sides->bridge;
                }
                if (scene.stage == Stage::Platform && boss->IsInCombat())
                {
                    uint32 const now = boss->GetMap()->GetCurrentMSTime();
                    if (sides->platform != scene.platform)
                    {
                        sides->platform = scene.platform;
                        sides->platformStart = now;
                    }
                    // Platform moves are 30-35 s apart, measured from takeoff.
                    // Don't turn the surviving relief tank around if even a
                    // straight run back would miss the earliest departure.
                    if (!d.next && d.lead && scene.landed && scene.platform < 3
                        && !sides->north.IsEmpty() && !sides->south.IsEmpty()
                        && !d.lead->CanReachWithMeleeAttack(boss))
                    {
                        Point const& next = Lip[scene.platform + 1];
                        float const back = d.lead->GetDistance2d(boss->GetPositionX(), boss->GetPositionY());
                        float const left = std::max(0.f, 30.f - .001f * WorldTimer::getMSTimeDiff(sides->platformStart, now));
                        d.stageNext = d.lead->GetDistance2d(next.x, next.y) < back && back > left * d.lead->GetSpeed(MOVE_RUN);
                    }
                }
            }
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
                    // A tank still on the gallery cannot relieve the floor tank.
                    return std::make_tuple(p->GetPositionZ() > 3.f, p->HasAura(Melt), p == d.collector, boss->GetDistance(p));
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

        struct FireMove
        {
            ObjectGuid tank;
            uint32 checked = 0, moveAt = 0, logAt = 0;
            Point center{}, seat{};
            bool moving = false;
        };

        // Flame Patch 20602 channels 35380; its damage spell 35383 has a six-yard radius.
        void ClearFire(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            if (boss->GetVictim() != bot || bot->HasAura(Melt) || bot->IsFalling() || ai->IsJumping()) return;
            uint32 const now = WorldTimer::getMSTime();
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(boss->GetMap()),
                boss->GetInstanceId(), boss->GetGUIDLow()};
            auto state = encounterstate::SharedStore<FireMove>().Get(key, now);
            auto& s = *state;
            if (s.tank != bot->GetObjectGuid() || WorldTimer::getMSTimeDiff(s.checked, now) > 2500)
            {
                s = FireMove{};
                s.tank = bot->GetObjectGuid();
            }
            if (!s.checked || WorldTimer::getMSTimeDiff(s.checked, now) >= 500)
            {
                s.checked = now;
                CreatureList fires;
                GetCreatureListWithEntryInGrid(fires, boss, 20602, 65.f);
                fires.remove_if([](Creature* p) { return !p->IsAlive() || !p->HasAura(35380); });
                // A dive or charge can strand the boss beyond the firing
                // line without leaving fire underneath him. Pull back once
                // the tank has contact, then keep the chosen safe seat.
                float const radial = std::hypot(boss->GetPositionX() - 333.f, boss->GetPositionY());
                bool const displaced = radial > 18.f && bot->CanReachWithMeleeAttack(boss);
                if (fires.empty() && !displaced && !s.moving) return;
                auto clear = [&](float x, float y, float margin)
                {
                    for (Creature* fire : fires)
                        if (std::hypot(fire->GetPositionX() - x, fire->GetPositionY() - y) <= 6.f + margin)
                            return false;
                    return true;
                };
                float const bx = boss->GetPositionX(), by = boss->GetPositionY();
                float const reach = boss->GetCombinedCombatReach(bot, true);
                constexpr float step = 6.2831853f / 12;
                auto open = [&](float x, float y)
                {
                    int count = 0;
                    for (int i = 0; i < 12; ++i)
                        if (clear(x + reach * std::cos(step*i), y + reach * std::sin(step*i), 1.f)) ++count;
                    return count;
                };
                auto usable = [&](Point const& c, Point const& t)
                {
                    if (!clear(c.x, c.y, spread::BossCarryTolerance) || !clear(t.x, t.y, 2.f)
                        || !partypos::SafeFromHazards(bot, t.x, t.y) || !partypos::SafeFromHazards(bot, c.x, c.y))
                        return false;
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                        if (Player* h = ref->getSource(); h && h->IsAlive() && h->IsInWorld() && h->IsInMap(bot)
                            && !h->IsGameMaster() && !h->HasCharmer() && PlayerbotAI::IsHeal(h)
                            && h->GetDistance2d(t.x, t.y) <= 36.f && h->IsWithinLOS(t.x, t.y, t.z + bot->GetCollisionHeight()))
                            return true;
                    return false;
                };
                // Finish the chosen pull instead of continually moving the goal with the boss.
                if (s.moving && (partypos::ReachedPoint2d(boss, s.center.x, s.center.y, spread::BossCarryTolerance)
                    || !usable(s.center, s.seat) || open(s.center.x, s.center.y) < 8))
                    s.moving = false;
                if (!s.moving)
                {
                    bool const burning = !clear(bx, by, 0.f);
                    if (!displaced && !burning && open(bx, by) > 6) return;
                    // Compare firing positions before committing to a side.
                    // Do not pull toward players who already have to leave fire.
                    std::vector<Player*> shooters;
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* p = ref->getSource();
                        if (p && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && !p->IsGameMaster()
                            && !p->HasCharmer() && !PlayerbotAI::IsTank(p) && !PlayerbotAI::IsHeal(p)
                            && p->GetPlayerbotAI() && !p->GetPlayerbotAI()->IsMelee(p)
                            && clear(p->GetPositionX(), p->GetPositionY(), 1.f))
                            shooters.push_back(p);
                    }
                    float const bearing = std::atan2(bot->GetPositionY() - by, bot->GetPositionX() - bx);
                    float best = 1e9f;
                    for (float r : {8.f, 14.f, 20.f, 26.f})
                    {
                        for (int i = 0; i < 12; ++i)
                        {
                            float const dx = std::cos(bearing + i*step), dy = std::sin(bearing + i*step);
                            Point c{bx + r*dx, by + r*dy, EmberPost.z};
                            Point t{c.x + reach*dx, c.y + reach*dy, EmberPost.z};
                            if (std::hypot(t.x - 333.f, t.y) > 48.f || std::hypot(c.x - 333.f, c.y) > 48.f) continue;
                            int const free = open(c.x, c.y);
                            float const offset = std::hypot(c.x - 333.f, c.y);
                            if (displaced && !burning && offset > radial - 5.f) continue;
                            float score = bot->GetDistance2d(t.x, t.y) + 2.f*(12 - free)
                                + 3.f * std::max(0.f, offset - 10.f);
                            for (Player* p : shooters)
                                score += std::max(0.f, p->GetDistance2d(c.x, c.y) - 30.f - boss->GetCombatReach());
                            if (free < 8 || score >= best || !partypos::TerrainOK(bot->GetMap(), 0.f, c.x, c.y, c.z)
                                || !partypos::TerrainOK(bot->GetMap(), 0.f, t.x, t.y, t.z) || !usable(c, t)) continue;
                            best = score;
                            s.center = c;
                            s.seat = t;
                            s.moving = true;
                        }
                        if (!displaced && best <= r) break;
                    }
                }
            }
            if (!s.moving) return;
            encounterposition::FixedBossPoint point;
            point.boss = boss;
            point.center = s.center;
            point.seat = s.seat;
            point.steerHazards = true;
            encounterposition::DriveBossToPoint(ai, bot, point, MovementOwner::BossMechanic, s.moveAt, s.logAt);
        }

        bool QuillShot(Player* bot, Creature* boss, Scene scene)
        {
            return scene.stage == Stage::Retreat && boss->HasAura(Quills)
                && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot)
                && bot->GetPlayerbotAI() && !bot->GetPlayerbotAI()->IsMelee(bot)
                && bot->GetPositionZ() <= 3.f;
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

        bool ChargePerch(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            constexpr uint32 charge = 16979;
            if (bot->getClass() != CLASS_DRUID || bot->CanReachWithMeleeAttack(boss)
                || (bot->GetShapeshiftForm() != FORM_BEAR && bot->GetShapeshiftForm() != FORM_DIREBEAR)
                || !bot->HasSpell(charge) || !bot->IsSpellReady(charge) || bot->HasGCD(nullptr)
                || ai->SkillIssuedThisTick() || !bot->IsWithinLOSInMap(boss, true)) return false;

            if (!movementplanning::Frame::Allowed() || !bot->CanAttack(boss)) return false;
            // Use the same collision point as MotionMaster::MoveCharge. Never
            // charge across the lower room or onto a different gallery segment.
            ::Position end;
            boss->GetFirstCollisionPosition(end, boss->GetCombatReach(), boss->GetAngle(bot));
            if (end.z < 14.f || !partypos::SafeFromHazards(bot, end.x, end.y)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
            botmove::Face(bot, boss);
            return ai->CanCastSpell(charge, boss, EFFECT_MASK_ALL)
                && botmove::Reserve(bot, MovementOwner::BossMechanic) && ai->CastSpell(charge, boss);
        }

        bool Secured(Player* bot, Unit* ember)
        {
            return bot->getClass() == CLASS_PALADIN && ember->GetVictim() == bot
                && tanksplit::HasSecuredMob(*ember, *bot, tanksplit::ThreatLead(*ember, *bot));
        }

        unsigned SupportSide(Player* bot, unsigned platform)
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

        Point SupportPost(Player* bot, unsigned platform)
        {
            // At the end platforms the collector bridges directly under the
            // ledge, then brings the Embers back through the old firing line.
            // Stay east of that corridor, within 40 yd of the upper lip.
            unsigned const side = SupportSide(bot, platform);
            if (side == 0) return {355,37,-2.38f};
            if (side == 3) return {354,-38,-2.38f};
            return Support[side];
        }

        Point const& NearestFloor(Player* bot)
        {
            auto distance = [bot](Point p) { return bot->GetDistance2d(p.x, p.y); };
            return *std::min_element(Floor, Floor + 4,
                [&](Point a, Point b) { return distance(a) < distance(b); });
        }

        bool Move(Player* bot, Point goal, bool descend, float tolerance = 1.5f, Point const* jumpPost = nullptr)
        {
            // A floor post can be in fire while the actual jump lands well
            // short of it. JumpTo checks its own landing, walking still requires a safe goal.
            bool const safeGoal = partypos::SafeFromHazards(bot, goal.x, goal.y);
            bool const dropping = descend && bot->GetPositionZ() > 3.f;
            if (!safeGoal && !(dropping && jumpPost)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (!botmove::Reserve(bot, MovementOwner::BossMechanic)) return false;
            if (safeGoal && partypos::ReachedPoint2d(bot, goal.x, goal.y, tolerance))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }

            // Running to the floor via a ramp from the far lip takes >100 yd.
            // JumpAction owns collision, trajectory, landing and fall handling.
            if (dropping)
            {
                Point const& low = jumpPost ? *jumpPost : NearestFloor(bot);
                auto tryDrop = [bot](Point const& aim)
                {
                    return botmove::JumpTo(bot, aim.x, aim.y, aim.z, false,
                        [bot](WorldPosition const& p, std::vector<WorldPosition> const&)
                        {
                            return p.getZ() < bot->GetPositionZ() - 2.f && partypos::SafeFromHazards(bot, p.getX(), p.getY());
                        });
                };
                if (tryDrop(low)) return true;
                // Under the gallery the nearest direction can hit the ceiling.
                // During ground recovery also try the adjacent same-side post.
                if (jumpPost)
                {
                    unsigned const side = bot->GetPositionY() < 0.f ? 2u : 1u;
                    Point const& adjacent = jumpPost == &Floor[side] ? Floor[side == 1 ? 0 : 3] : Floor[side];
                    if (tryDrop(adjacent)) return true;
                }
            }
            if (!safeGoal) return false;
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

    void DescribeDuties(Player* scope, Creature* boss, std::map<unsigned, std::string>& duties)
    {
        Scene scene = boss->IsInCombat() ? Observe(boss) : Scene{Stage::Platform};
        if (scene.stage == Stage::Rebirth || scene.stage == Stage::Diving) return;
        Duty d = Assign(scope, boss, scene);
        auto tell = [&](Player* p, char const* text)
        {
            if (p) duties[p->GetGUIDLow()] = text;
        };
        if (scene.stage == Stage::Ground)
        {
            tell(d.lead, "接住奥，熔化护甲后交接。");
            for (auto r=scope->GetGroup()->GetFirstMember(); r; r=r->next())
                if (Player* p=r->getSource(); p && p!=d.lead && p!=d.collector && p->IsAlive()
                    && p->IsInMap(scope) && PlayerbotAI::IsTank(p))
                    tell(p, "准备换嘲，接替中了熔化护甲的坦克。");
        }
        else
        {
            // Assign swaps lead and next on even-numbered perches.
            if (scene.stage == Stage::Platform && scene.platform % 2 && d.next)
                std::swap(d.lead, d.next);
            tell(d.lead, d.next ? "接一、三号台，火羽结束后回接。" : "独自接当前平台，另一坦回来后恢复轮换。");
            tell(d.next, "接二、四号台，火羽结束后回接。");
        }
        tell(d.collector, "留在下层接余烬。");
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

    bool PreferShadow(Player* bot)
    {
        // Match the ready-check room before the first attack and keep the
        // same sacrifice through platform changes, dives and Ember swaps.
        if (!bot || bot->GetMapId() != Eye || !bot->IsInWorld() || !bot->GetGroup()) return false;
        if (bot->IsInCombat()) return Active(bot) != nullptr;
        if (!bot->IsWithinDist2d(333.f, 0.f, 90.f)) return false;
        auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(Alar, true) : nullptr;
        return boss && boss->IsAlive();
    }

    bool ReadyForCheck(Player* bot, Unit* target, bool move)
    {
        if (!bot || !bot->GetGroup() || !target || target->GetEntry() != Alar || !target->IsCreature()
            || !bot->IsInMap(target) || target->IsInCombat()) return false;
        Duty const d = Assign(bot, static_cast<Creature*>(target), Scene{Stage::Platform});
        if (!d.lead) return false;
        bool const upstairs = bot == d.lead || bot == d.next;
        unsigned const platform = bot == d.next ? 1u : 0u;
        Point const floor = bot == d.collector ? CollectorPost(0) : SupportPost(bot, 0);
        Point const& goal = upstairs ? PlatformPost(bot, platform) : floor;
        bool const final = !upstairs || &goal == Gallery + 3 * platform;
        float const tolerance = upstairs && final ? botmove::MoveOptions{}.tolerance : 1.5f;
        if (final && partypos::ReachedPoint2d(bot, goal.x, goal.y, tolerance)
            && partypos::SafeFromHazards(bot, goal.x, goal.y)) return true;
        if (move && movementplanning::Frame::Allowed() && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->CanMove()
            && !bot->IsNonMeleeSpellCasted(false, false, true) && !bot->GetPlayerbotAI()->IsJumping()
            && !(bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic) && bot->IsMoving()))
            Move(bot, goal, !upstairs, tolerance);
        return false;
    }

    bool HasTankDuty(Player* bot)
    {
        Creature* boss = Active(bot);
        if (!boss) return false;
        Duty const d = Assign(bot, boss, Observe(boss));
        return bot == d.lead || bot == d.next || bot == d.collector;
    }

    bool WisdomCollector(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || !PlayerbotAI::IsTank(bot)) return false;
        Creature* boss = Active(bot);
        return boss && Assign(bot, boss, Observe(boss)).collector == bot;
    }

    bool MeleeWindow(Unit* ember)
    {
        // Leave time to clear the 15-yard blast before the ranged finish.
        return ember && ember->GetEntry() == Ember && ember->IsAlive() && ember->GetHealthPercent() > 35.f;
    }

    namespace
    {
        // The collector works below the gallery. A stationary Ember above
        // the raid can hit downwards, but the tank cannot hit back from
        // underneath. Reconsider it as soon as it descends or is in reach.
        bool OnCollectorFloor(Player* tank, Unit* add)
        {
            return add->GetPositionZ() <= 3.f || tank->CanReachWithMeleeAttack(add);
        }

        bool Loose(Player* tank, Unit* add)
        {
            return add->IsAlive() && add->IsInCombat() && add->IsInMap(tank) && tank->CanAttack(add)
                && OnCollectorFloor(tank, add) && !Secured(tank, add) && partypos::EngagedByParty(tank, add);
        }

        bool NeedsPickup(Player* bot)
        {
            CreatureList adds;
            GetCreatureListWithEntryInGrid(adds, bot, Ember, 90.f);
            for (Creature* add : adds)
                if (Loose(bot, add)) return true;
            return false;
        }

        // Pair nearby healers with each tank. A distant collector must not
        // pull every healer away from the boss tank after Ember Blast.
        Player* CoverageTarget(Player* bot, Duty const& duty)
        {
            if (!duty.lead || !duty.collector || duty.collector->getClass() != CLASS_PALADIN)
                return nullptr;
            if (bot->IsWithinDistInMap(duty.lead, 32.f) && bot->IsWithinDistInMap(duty.collector, 32.f))
                return nullptr;
            std::vector<Player*> healers;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (p && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && !p->IsGameMaster()
                    && !p->HasCharmer() && !p->IsBeingTeleported() && p->GetPositionZ() <= 3.f
                    && PlayerbotAI::IsHeal(p)) healers.push_back(p);
            }
            for (Player* target : {duty.lead, duty.collector, duty.lead, duty.collector})
            {
                if (healers.empty()) break;
                if (target->GetPositionZ() > 3.f || target->IsFalling() || target->hasUnitState(UNIT_STAT_PROPELLED))
                    continue;
                auto rank = [target](Player* h) { return std::make_pair(h->GetDistance(target), h->GetGUIDLow()); };
                auto it = std::min_element(healers.begin(), healers.end(),
                    [&](Player* a, Player* b) { return rank(a) < rank(b); });
                if (*it == bot) return bot->IsWithinDistInMap(target, 32.f) ? nullptr : target;
                healers.erase(it);
            }
            return nullptr;
        }

        // Keep healers within Righteous Defense range but outside Ember Blast.
        // On the ground the firing line follows the raid, not the room center.
        void StageCollector(Player* bot, Scene scene)
        {
            // A blast can throw the collector beyond the healing line. Do not
            // chase an unsecured Ember farther out while returning to the raid.
            bool const outside = bot->GetDistance2d(333.218f, -.5324f) > 48.f;
            if (!outside && NeedsPickup(bot)) return;
            if (scene.stage == Stage::Platform)
            {
                Move(bot, CollectorPost(scene.platform), false, 2.f);
                return;
            }
            std::vector<Player*> line, bossTanks;
            float x = 0.f, y = 0.f;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == bot || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                    || p->HasCharmer() || p->IsGameMaster() || p->IsBeingTeleported()
                    || p->GetPositionZ() > 3.f) continue;
                if (PlayerbotAI::IsTank(p))
                {
                    bossTanks.push_back(p);
                    continue;
                }
                if (!PlayerbotAI::IsHeal(p) && (!p->GetPlayerbotAI() || p->GetPlayerbotAI()->IsMelee(p))) continue;
                line.push_back(p);
                x += p->GetPositionX();
                y += p->GetPositionY();
            }
            if (line.empty()) return;
            x /= line.size();
            y /= line.size();
            auto score = [&](Point const& point)
            {
                float cost = bot->GetDistance2d(point.x, point.y);
                // Keep both the current tank and the next Melt replacement
                // clear of a 15 yd blast, allowing for the trailing Ember.
                for (Player* tank : bossTanks)
                    cost += 12.f * std::max(0.f, 21.f - tank->GetDistance2d(point.x, point.y));
                bool covered = false;
                for (Player* p : line)
                {
                    float const dist = p->GetDistance2d(point.x, point.y);
                    if (dist < 17.f) cost += 12.f * (17.f - dist);
                    if (!PlayerbotAI::IsHeal(p)) continue;
                    if (dist > 27.f) cost += 2.f * (dist - 27.f);
                    else if (!covered && p->IsWithinLOS(point.x, point.y, point.z + bot->GetCollisionHeight()))
                        covered = true;
                }
                return covered ? cost : 1.e6f;
            };
            Point pick{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
            float best = outside ? 1.e6f : score(pick);
            if (best <= 0.f) return;
            for (unsigned i = 0; i < 12; ++i)
            {
                float const angle = i * (6.2831853f / 12);
                Point test{x + 21.f * std::cos(angle), y + 21.f * std::sin(angle), EmberPost.z};
                if (std::hypot(test.x - 333.218f, test.y + .5324f) > 48.f) continue;
                float const cost = score(test);
                if (cost >= best || !partypos::TerrainOK(bot->GetMap(), 0.f, test.x, test.y, test.z)
                    || !partypos::SafeFromHazards(bot, test.x, test.y)) continue;
                best = cost;
                pick = test;
            }
            if (!partypos::ReachedPoint2d(bot, pick.x, pick.y, 2.f)) Move(bot, pick, false, 2.f);
        }

        Unit* Focus(Player* bot, Creature* boss, Scene scene)
        {
            bool const quills = QuillShot(bot, boss, scene);
            bool const dive = scene.stage == Stage::Diving && boss->GetPositionZ() > 3.f;
            bool const spare = quills || dive;
            if (!bot->GetPlayerbotAI() || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
                || (!spare && scene.stage != Stage::Ground && scene.stage != Stage::Platform)) return nullptr;
            bool const melee = bot->GetPlayerbotAI()->IsMelee(bot);
            if (spare && (melee || bot->GetPositionZ() > 3.f
                || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))) return nullptr;
            bool const hunter = bot->getClass() == CLASS_HUNTER;
            auto canShoot = [bot](Unit* target)
            {
                float maximum = 0.f, minimum = 0.f;
                if (!bot->GetPlayerbotAI()->GetSpellRange("auto shot", &maximum, &minimum, target)) return false;
                float const d2 = bot->GetDistance(target, true, DIST_CALC_NONE);
                return d2 >= minimum * minimum && d2 <= maximum * maximum
                    && bot->CanAttack(target) && bot->IsWithinLOSInMap(target, true);
            };
            bool const shootingBoss = hunter && (Ready(scene) || quills) && canShoot(boss);
            if (shootingBoss && (scene.stage != Stage::Platform || !bot->GetPet())) return nullptr;
            bool const support = !melee && !hunter;
            // Shadow Word: Pain and Vampiric Touch can finish an Ember long
            // after the low-health collector has called a damage stop.
            if (support && ((!spare && scene.stage != Stage::Ground) || bot->getClass() == CLASS_PRIEST)) return nullptr;
            Duty const duty = Assign(bot, boss, scene);
            Player* tank = duty.collector;
            // Keep finishers off the moving pack during the post-Quills handoff.
            if (!tank || duty.bridge) return nullptr;
            Unit* focus = nullptr;
            unsigned pressure = 0;
            for (Unit* add : tank->getAttackers())
            {
                if (add->GetEntry() != Ember || !add->IsAlive() || !add->IsInMap(bot)
                    || !bot->CanAttack(add) || !OnCollectorFloor(tank, add) || !Secured(tank, add)) continue;
                if (hunter && !canShoot(add)) continue;
                ++pressure;
                if (!focus || std::make_pair(add->GetHealth(), add->GetGUIDLow())
                    < std::make_pair(focus->GetHealth(), focus->GetGUIDLow())) focus = add;
            }
            if (!focus || (!hunter && melee && !MeleeWindow(focus))) return nullptr;
            // A dying Ember can cover a healthy one. Clear it at range before
            // sending the pet back in. Keep the tank and blast checks below.
            if (shootingBoss)
            {
                if (MeleeWindow(focus) || !bot->GetPet()->IsAlive()) return nullptr;
                bool blocked = false;
                for (Unit* add : tank->getAttackers())
                {
                    if (add->GetEntry() == Ember && add->IsAlive() && add->IsInMap(bot)
                        && add->GetHealthPercent() > 50.f && OnCollectorFloor(tank, add)
                        && Secured(tank, add) && focus->GetDistance2d(add->GetPositionX(), add->GetPositionY()) < 16.f
                        && !partypos::SafeFromHazards(bot, add->GetPositionX(), add->GetPositionY()))
                    {
                        blocked = true;
                        break;
                    }
                }
                if (!blocked) return nullptr;
            }
            if (spare)
            {
                // No pursuit. Avoid detonating an Ember during Quills.
                if ((quills && focus->GetHealthPercent() <= 50.f)
                    || !bot->IsWithinDistInMap(focus, 30.f) || !bot->IsWithinLOSInMap(focus, true)
                    || focus->GetDistance2d(bot->GetPositionX(), bot->GetPositionY()) < 16.f) return nullptr;
            }
            // A second wave is overlapping the first. Help from the firing
            // line, without dragging casters into the pack or away from Al'ar.
            if (support && !spare && (pressure < 3 || !bot->IsWithinDistInMap(focus, 30.f)
                || !bot->IsWithinLOSInMap(focus, true))) return nullptr;
            // Leave room for the death blast and incoming swings. Stop
            // direct damage before the last volley is already in flight.
            if (!MeleeWindow(focus) && tank->GetHealth() < 11000u) return nullptr;
            // Reserve the last casts while a boss tank is still close.
            // Projectiles from the prior volley can land after target swaps.
            bool const finishing = focus->GetHealthPercent() <= 20.f;
            if (finishing || ((dive || scene.stage == Stage::Ground) && focus->GetHealthPercent() <= 50.f))
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* p = ref->getSource();
                    if (!p || p == tank || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                        || p->IsGameMaster()) continue;
                    if (finishing)
                        if (Pet* pet = p->GetPet(); pet && pet->IsAlive() && pet->IsInMap(bot)
                            && focus->GetDistance2d(pet->GetPositionX(), pet->GetPositionY()) < 15.f)
                            return nullptr;
                    bool const bossTank = (dive || scene.stage == Stage::Ground) && PlayerbotAI::IsTank(p);
                    if ((finishing || bossTank)
                        && focus->GetDistance2d(p->GetPositionX(), p->GetPositionY()) < (bossTank ? 18.f : 15.f))
                        return nullptr;
                }
            return focus;
        }
    }

    Unit* EmberFocus(Player* bot)
    {
        Creature* boss = Active(bot);
        Unit* add = boss ? Focus(bot, boss, Observe(boss)) : nullptr;
        return add && PossibleAttackTargetsValue::AllowsDamageTarget(add, bot) ? add : nullptr;
    }

    Unit* PetEmber(Player* bot)
    {
        if (!bot || bot->GetMapId() != Eye || bot->getClass() != CLASS_HUNTER || !bot->GetPet()) return nullptr;
        Creature* boss = Active(bot);
        if (!boss) return nullptr;
        Scene const scene = Observe(boss);
        if (scene.stage != Stage::Platform) return nullptr;
        Duty const duty = Assign(bot, boss, scene);
        Player* tank = duty.collector;
        if (!tank || duty.bridge) return nullptr;
        Unit* best = nullptr;
        for (Unit* add : tank->getAttackers())
        {
            if (add->GetEntry() != Ember || !add->IsAlive() || !add->IsInMap(bot)
                || add->GetPositionZ() > 3.f || add->GetHealthPercent() <= 50.f
                || !bot->GetPet()->CanAttack(add) || !Secured(tank, add)
                || !partypos::SafeFromHazards(bot, add->GetPositionX(), add->GetPositionY())) continue;
            if (!best || std::make_pair(add->GetHealth(), add->GetGUIDLow())
                < std::make_pair(best->GetHealth(), best->GetGUIDLow())) best = add;
        }
        return best;
    }

    bool RecallPet(Player* bot, Unit* target)
    {
        if (!bot || bot->GetMapId() != Eye || !bot->GetPet() || !bot->IsInCombat()) return false;
        Creature* boss = Active(bot);
        if (!boss) return false;
        Scene const scene = Observe(boss);
        Unit* const current = bot->GetPet()->GetVictim();
        if (current && current->GetEntry() == Ember && current->GetHealthPercent() <= 50.f) return true;
        if (scene.stage == Stage::Platform && bot->getClass() == CLASS_HUNTER)
        {
            Unit* add = target ? target : current;
            return !add || add->GetEntry() != Ember || add != PetEmber(bot);
        }
        Unit* const intended = target ? target : bot->GetVictim();
        if (intended && intended->GetEntry() == Ember && intended->GetHealthPercent() <= 50.f) return true;
        if (scene.stage == Stage::Retreat || scene.stage == Stage::Diving)
            return !intended || intended->GetEntry() != Ember || intended != Focus(bot, boss, scene)
                || !partypos::SafeFromHazards(bot, intended->GetPositionX(), intended->GetPositionY());
        if (scene.stage == Stage::Rebirth)
            return true;
        // A ground pet chasing the flying boss reaches the gallery too
        // late to get back before Quills. Stay available for floor adds.
        Unit* enemy = target ? target : bot->GetVictim();
        // The generic recall already handles the pet's current position.
        // Once clear, don't immediately send it back into the same patch.
        if (scene.stage == Stage::Ground && enemy && enemy->IsInMap(bot)
            && (enemy == boss || enemy->GetEntry() == Ember) && !bot->GetPet()->GetVictim()
            && !partypos::SafeFromHazards(bot, enemy->GetPositionX(), enemy->GetPositionY()))
            return true;
        if (enemy && enemy->GetEntry() == Ember)
            return enemy->GetPositionZ() > 3.f || !MeleeWindow(enemy);
        return scene.stage == Stage::Platform;
    }

    bool HoldConsecration(Player* bot)
    {
        if (!WisdomCollector(bot)) return false;
        CreatureList adds;
        GetCreatureListWithEntryInGrid(adds, bot, Ember, 12.f);
        bool pickup = false;
        for (Unit* add : adds)
        {
            if (!add->IsAlive() || !add->IsInCombat()) continue;
            if (!MeleeWindow(add)) return true;
            if (Loose(bot, add)) pickup = true;
        }
        return !pickup;
    }

    bool OwnsPost(Player* bot)
    {
        Creature* boss = Active(bot);
        if (!boss) return false;
        if (boss->getStandState() == UNIT_STAND_STATE_DEAD) return true;
        if (!boss->HasAura(Flight) || EmberFocus(bot)) return false;
        if (Assign(bot, boss, Observe(boss)).collector == bot && NeedsPickup(bot)) return false;
        return !bot->GetVictim() || bot->GetVictim()->GetEntry() != Ember;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        Creature* boss = Active(bot);
        if (!boss) return false;
        Scene const scene = Observe(boss);
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const cover = scene.stage == Stage::Ground && !tank && PlayerbotAI::IsHeal(bot);
        Duty const d = tank || cover ? Assign(bot, boss, scene) : Duty{};
        if (bot->GetVictim() == boss && ((!Ready(scene) && !QuillShot(bot, boss, scene)) || (tank && (d.lead != bot || !CanEngage(bot, boss, scene)))))
            bot->AttackStop();
        Unit* const carried = bot->GetVictim();
        if (carried && carried->GetEntry() == Ember
            && (tank ? (d.collector != bot || scene.stage == Stage::Retreat
                       || !OnCollectorFloor(bot, carried) || Secured(bot, carried))
                     : carried != Focus(bot, boss, scene)))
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
            // Charge locks the displayed target before impact, even when the
            // tank has already taunted. Start moving during the inbound dash.
            if (!tank && boss->HasAura(35412) && boss->HasTarget(bot->GetObjectGuid())
                && !ai->IsJumping() && !bot->IsFalling() && !bot->hasUnitState(UNIT_STAT_PROPELLED)
                && !bot->GetMotionMaster()->IsBotKnockback())
            {
                auto const impact = boss->movespline->Finalized()
                    ? G3D::Vector3(boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ())
                    : boss->movespline->FinalDestination();
                float const x = bot->GetPositionX(), y = bot->GetPositionY();
                if (std::hypot(x - impact.x, y - impact.y) < 17.f)
                {
                    float const bearing = std::hypot(x - impact.x, y - impact.y) > 6.f
                        ? std::atan2(y - impact.y, x - impact.x)
                        : std::atan2(-.5324f - impact.y, 333.218f - impact.x);
                    for (float offset : {0.f, .65f, -.65f, 1.3f, -1.3f})
                    {
                        Point const goal{impact.x + 19.f * std::cos(bearing + offset),
                            impact.y + 19.f * std::sin(bearing + offset), Outside.z};
                        if (std::hypot(goal.x - 333.218f, goal.y + .5324f) > 48.f
                            || !partypos::SafeFromHazards(bot, goal.x, goal.y)) continue;
                        if (bot->IsNonMeleeSpellCasted(false, false, true))
                            bot->InterruptNonMeleeSpells(false);
                        if (Move(bot, goal, false)) return true;
                        if (!movementplanning::Frame::Allowed()) break;
                    }
                }
            }
            // A dive can throw ranged DPS beyond target acquisition on the
            // lower floor. Rejoin through a safe post before normal casting.
            if (!tank && !PlayerbotAI::IsHeal(bot) && !ai->IsMelee(bot)
                && !bot->IsWithinDistInMap(boss, 45.f) && !bot->IsNonMeleeSpellCasted(false)
                && !ai->IsJumping() && !bot->IsFalling() && !bot->hasUnitState(UNIT_STAT_PROPELLED)
                && !EmberFocus(bot))
            {
                Point const* post = nullptr;
                float best = bot->GetDistance2d(boss->GetPositionX(), boss->GetPositionY());
                for (Point const& p : Support)
                {
                    float const left = bot->GetDistance2d(p.x, p.y);
                    if (left >= best || boss->GetDistance2d(p.x, p.y) > 40.f
                        || !partypos::SafeFromHazards(bot, p.x, p.y)) continue;
                    post = &p;
                    best = left;
                }
                if (post && Move(bot, *post, false)) return true;
            }
            // If the collector was knocked across the floor, close from
            // both sides until the healer is in Righteous Defense range.
            if (!tank && PlayerbotAI::IsHeal(bot) && !bot->IsFalling() && !ai->IsJumping()
                && !bot->hasUnitState(UNIT_STAT_PROPELLED) && !bot->IsNonMeleeSpellCasted(false))
                for (Unit* add : bot->getAttackers())
                    if (add->GetEntry() == Ember && add->GetVictim() == bot && add->IsAlive())
                    {
                        Player* collector = d.collector;
                        if (collector && collector->getClass() == CLASS_PALADIN
                            && collector->GetPositionZ() <= 3.f && !collector->IsFalling()
                            && !collector->hasUnitState(UNIT_STAT_PROPELLED)
                            && !bot->IsWithinDistInMap(collector, 32.f))
                        {
                            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                            if (botmove::Reserve(bot, MovementOwner::BossMechanic))
                                return botmove::MoveTo(bot, collector, 23.f);
                        }
                        break;
                    }
            if (bot == d.lead) ClearFire(ai, bot, boss);
            if (cover && !bot->IsNonMeleeSpellCasted(false) && !ai->IsJumping() && !bot->IsFalling()
                && !bot->hasUnitState(UNIT_STAT_PROPELLED))
            {
                if (Player* target = CoverageTarget(bot, d))
                {
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    if (botmove::Reserve(bot, MovementOwner::BossMechanic))
                        botmove::MoveTo(bot, target, 28.f);
                }
            }
            // Close the gap after a dive or target change. Only approach a
            // secured, healthy Ember selected through the normal threat gate.
            if (!tank && !cover && ai->IsMelee(bot) && !bot->IsFalling() && !ai->IsJumping()
                && !bot->hasUnitState(UNIT_STAT_PROPELLED) && !bot->IsNonMeleeSpellCasted(false))
            {
                Unit* target = EmberFocus(bot);
                if (!target && boss->GetVictim() && boss->GetVictim()->IsPlayer()
                    && PlayerbotAI::IsTank(static_cast<Player*>(boss->GetVictim()))
                    && PossibleAttackTargetsValue::AllowsDamageTarget(boss, bot))
                    target = boss;
                if (target && !bot->IsWithinDistInMap(target, 12.f)
                    && partypos::SafeFromHazards(bot, target->GetPositionX(), target->GetPositionY()))
                {
                    MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                    if (botmove::Reserve(bot, MovementOwner::BossMechanic))
                        botmove::MoveTo(bot, target, 3.f);
                }
            }
            if (bot == d.collector && !ai->IsJumping() && !bot->IsFalling()
                && !bot->hasUnitState(UNIT_STAT_PROPELLED))
                StageCollector(bot, scene);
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
        {
            Move(bot, RebirthPost(bot, d.lead, d.collector), true);
            return true;
        }
        if (scene.stage == Stage::Retreat)
        {
            if (QuillShot(bot, boss, scene))
            {
                if (EmberFocus(bot) || bot->IsNonMeleeSpellCasted(false)) return false;
                // Close only the horizontal gap during the high hover.
                Point const centre{boss->GetPositionX(), boss->GetPositionY(), Outside.z};
                if (!partypos::ReachedPoint2d(bot, centre.x, centre.y, 5.f))
                    return Move(bot, centre, false, 5.f);
                return false;
            }
            // The two possible landings after Quills are 0 and 3. Stage each
            // tank on its own safe side until a real destination is visible.
            if (bot == d.collector && (!carried || (carried->GetEntry() == Ember && Secured(bot, carried))))
                return Move(bot, EmberPost, true);
            if (bot != d.lead && bot != d.next && bot->GetDistance2d(333.218f, -0.5324f) < 53.f)
                return false;
            Point const goal = d.lead == bot ? Ramp[0] : d.next == bot ? Ramp[1] : Outside;
            // From the outer blast post an immediate jump can land on
            // the same ledge. Approach its inner edge, not the gallery ramp.
            if ((bot == d.lead || bot == d.next) && bot->GetPositionZ() > 14.f)
            {
                if (bot->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return true;
                for (unsigned i = 0; i < 4; ++i)
                {
                    Point edge = Lip[i];
                    // The second hover point lies just beyond the upper navmesh.
                    if (i == 1) edge.x += 1.f;
                    if (bot->GetDistance2d(edge.x, edge.y) > 16.f) continue;
                    if (partypos::ReachedPoint2d(bot, edge.x, edge.y, 3.f))
                        return Move(bot, goal, true, 1.5f, &Floor[i]);
                    return Move(bot, edge, true, 1.f, &Floor[i]);
                }
            }
            return Move(bot, goal, true);
        }
        if (d.lead == bot || d.next == bot)
        {
            // Melee range alone can leave the tank hidden behind the ledge.
            unsigned const post = (scene.platform + (d.next == bot || d.stageNext ? 1 : 0)) % 4;
            Point const& goal = PlatformPost(bot, post);
            if (bot->hasUnitState(UNIT_STAT_PROPELLED)) return true;
            bool const final = &goal == Gallery + 3 * post;
            if (bot == d.lead && scene.landed && final && boss->GetHealthPercent() <= 4.f
                && bot->CanReachWithMeleeAttack(boss))
            {
                Move(bot, BlastPost[post], false, 1.f);
                return false;
            }
            if (bot == d.lead && !d.stageNext && scene.landed && final && ChargePerch(ai, bot, boss)) return true;
            return Move(bot, goal, false, final ? botmove::MoveOptions{}.tolerance : 1.5f);
        }

        // Stay below the upper ring. Give the collector the normal pickup
        // movement even before it has a victim; never reserve its floor post.
        if (bot->GetPositionZ() > 3.f) return Move(bot, Floor[scene.platform], true);
        if (bot == d.collector)
        {
            // Secured Embers can follow. A loose one still takes priority.
            // Cover the landing from below only until the bear reaches melee.
            if (d.bridge && !NeedsPickup(bot))
                return Move(bot, Floor[scene.platform], false);
            StageCollector(bot, scene);
            return false;
        }
        if (EmberFocus(bot)) return false;
        if (bot->GetVictim() && bot->GetVictim()->GetEntry() == Ember) return false;
        // Losing the threat margin pauses damage, not the melee post.
        // Quills, low-health blast zones and other hazards take precedence.
        if (!tank && ai->IsMelee(bot) && !PlayerbotAI::IsHeal(bot))
        {
            Duty const post = Assign(bot, boss, scene);
            if (post.collector && !post.bridge)
                for (Unit* ember : post.collector->getAttackers())
                    if (MeleeWindow(ember) && ember->GetVictim() == post.collector
                        && OnCollectorFloor(post.collector, ember) && bot->CanReachWithMeleeAttack(ember))
                        return false;
        }
        // Creature melee reach ignores vertical separation. The drop points
        // are directly under the perches, so keep the raid at the inner posts.
        Move(bot, SupportPost(bot, scene.platform), false);
        return false;
    }

    bool AllowsTarget(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != Eye || (target->GetEntry() != Alar && target->GetEntry() != Ember)) return true;
        Creature* boss = Active(bot);
        if (!boss) return true;
        Scene const scene = Observe(boss);
        if (target == boss && !Ready(scene) && !QuillShot(bot, boss, scene)) return false;
        // A dying Ember can knock its tank across the room into the quill ring.
        if (target->GetEntry() == Ember && scene.stage == Stage::Retreat && PlayerbotAI::IsTank(bot)) return false;
        if (!PlayerbotAI::IsTank(bot))
        {
            if (target->GetEntry() == Ember) return target == Focus(bot, boss, scene);
            return target != boss || scene.stage != Stage::Platform || !bot->GetPlayerbotAI()
                || !bot->GetPlayerbotAI()->IsMelee(bot) || PlayerbotAI::IsHeal(bot);
        }
        Duty const d = Assign(bot, boss, scene);
        if (target == boss) return bot == d.lead && CanEngage(bot, boss, scene);
        return bot == d.collector && OnCollectorFloor(bot, target)
            && (!Secured(bot, target) || (!d.bridge && MeleeWindow(target) && !HoldConsecration(bot)));
    }

    bool FreeRangedDamage(Player* bot, Unit* target)
    {
        // Phase one selects reachable melee targets ahead of ranged threat.
        // The opening pickup, attack admission and elite AoE gates still apply.
        return target && target->GetEntry() == Alar && target->GetMapId() == Eye
            && target->HasAura(Flight) && Active(bot) == target
            && (Ready(Observe(static_cast<Creature*>(target))) || target->HasAura(Quills))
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
            {
                if (Loose(bot, add) && PossibleAttackTargetsValue::AllowsDamageTarget(add, bot))
                    targets.push_back(add);

                // Righteous Defense is cast on the ally, not at the Ember's
                // elevation. Request only a taunt, never a chase up the ramp.
                if (bot->getClass() != CLASS_PALADIN || OnCollectorFloor(bot, add)
                    || !add->IsAlive() || !add->IsInCombat() || !bot->CanAttack(add)) continue;
                Unit* ally = add->GetVictim();
                if (!ally || ally == bot || !ally->IsPlayer() || !ally->IsAlive()
                    || static_cast<Player*>(ally)->GetGroup() != bot->GetGroup()
                    || !ally->getAttackers().count(add) || ally->getAttackers().count(boss)
                    || boss->GetVictim() == ally || !bot->IsWithinDistInMap(ally, 40.f)
                    || !bot->IsWithinLOSInMap(ally, true)) continue;
                if (!handoff || add->GetGUIDLow() < handoff->GetGUIDLow()) handoff = add;
            }
            auto rank = [bot](Unit* u)
            {
                Unit* v = u->GetVictim();
                bool const healer = v && v->IsPlayer() && PlayerbotAI::IsHeal(static_cast<Player*>(v));
                return std::make_tuple(v == bot, !healer, bot->GetDistance(u), u->GetGUIDLow());
            };
            std::sort(targets.begin(), targets.end(), [&](Unit* a, Unit* b) { return rank(a) < rank(b); });
        }
        return true;
    }
}
