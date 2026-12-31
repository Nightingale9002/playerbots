#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/PartyControl.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/EscapePathSafety.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BossArena.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/TankCarryPolicy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/Totem.h"
#include "Movement/MoveSpline.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/BotMovement.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/MovementPlanningTick.h"
#include "MotionGenerators/PathFinder.h"
#include "MotionGenerators/WaypointManager.h"
#include "MotionGenerators/WaypointMovementGenerator.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include <cstdlib>

namespace ai { namespace pullback
{
    static bool ScheduledApproach(Player* bot, Unit* unit);
    namespace
    {



        Point At(Unit* unit) { return {unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()}; }
        float Distance(Point a, Point b) { return SegmentDistance(a, b, b); }
        // Bounds only discard distant probes. Visibility is from the creature
        // (including its projected patrol) to the proposed player position.
        bool Detects(Player* bot, Point p, Obstacle const& obstacle, FailureDetails* failure, float scanRange = 0.f)
        {
            if (obstacle.points.empty() || Outside(p, obstacle)) return false;
            Creature* mob = bot->GetMap()->GetCreature(ObjectGuid(obstacle.sourceGuid));
            if (!mob || !mob->AI()) return false;
            // A patrol swept into range must still pass the original query
            // around this probe, using the creature's current location.
            if (scanRange > 0.f && !mob->IsWithinDist3d(p.x, p.y, p.z, scanRange)) return false;
            G3D::Vector3 const candidate(p.x, p.y, p.z);
            auto sees = [&](Point observer)
            {
                float const distance = Distance(p, observer);
                if (distance > obstacle.radius || !botmove::IdleObserver(bot, mob,
                    {observer.x, observer.y, observer.z}, obstacle.radius).Detects(candidate)) return false;
                if (failure && !failure->reason)
                {
                    RecordObstacleFailure(failure, "idle-endpoint", p, obstacle, distance);
                    failure->obstacle = observer;
                }
                return true;
            };
            if (sees(obstacle.points.front())) return true;
            for (size_t i = 1; i < obstacle.points.size(); ++i)
            {
                Point const a = obstacle.points[i-1], b = obstacle.points[i];
                G3D::Vector3 const delta(b.x-a.x, b.y-a.y, b.z-a.z);
                float const length2 = delta.squaredLength();
                if (length2 == 0.f) continue;
                float const t = G3D::Vector3(p.x-a.x, p.y-a.y, p.z-a.z).dot(delta) / length2;
                if (t > 0.f && t < 1.f && sees({a.x+t*delta.x, a.y+t*delta.y, a.z+t*delta.z})) return true;
                if (sees(b)) return true;
            }
            return false;
        }

        bool IdleClear(Player* bot, Point p, std::vector<Obstacle> const& obstacles, FailureDetails* failure = nullptr,
            float scanRange = 0.f)
        {
            for (auto const& obstacle : obstacles)
                if (Detects(bot, p, obstacle, failure, scanRange)) return false;
            return true;
        }

        std::vector<hazard::Hazard> LiveRouteHazards(Player* bot)
        {
            std::vector<hazard::Hazard> result;
            PlayerbotAI* ai = bot->GetPlayerbotAI();
            if (!ai) return result;
            auto const hazards = ai->GetAiObjectContext()->GetValue<std::list<HazardPosition>>("hazards")->Get();
            for (auto const& entry : hazards)
                if (entry.first.getMapId() == bot->GetMapId()) result.push_back(entry.info);
            return result;
        }

        bool LiveHazardRouteSafe(Player* bot, Movement::PointsArray const& path, FailureDetails* failure = nullptr)
        {
            if (path.empty()) return false;
            bool const endpointSafe = hazard::SafeFromStoredHazardsAt(bot, path.back().x, path.back().y, path.back().z, true);
            if (!endpointSafe && !failure) return false;
            if (!bot->GetPlayerbotAI()) return endpointSafe;
            auto const routeHazards = LiveRouteHazards(bot);
            auto record = [&](char const* reason, Point probe, Point center, hazard::Hazard const& info, float distance)
            {
                if (!failure || failure->reason) return;
                failure->reason = reason;
                failure->probe = probe;
                failure->obstacle = center;
                failure->distance = distance;
                failure->radius = hazard::Reach(info);
                failure->sourceGuid = info.source.GetRawValue();
            };
            if (!endpointSafe)
            {
                auto const& end = path.back();
                for (auto const& info : routeHazards)
                    if (hazard::HazardBlocks(bot, info, end.x, end.y, end.z))
                    {
                        record("hazard-endpoint", {end.x, end.y, end.z}, {info.x, info.y, info.z}, info,
                            std::hypot(end.x - info.x, end.y - info.y));
                        break;
                    }
                return false;
            }
            if (!botmove::HazardRouteSafe(bot, routeHazards, path))
            {
                if (failure && !failure->reason)
                { failure->reason = "hazard-route"; failure->probe = {path.back().x,path.back().y,path.back().z}; }
                return false;
            }
            return true;
        }
        bool PermittedIdleHostile(Player* bot, Unit* unit, bool movementOnly = false)
        {
            return bot && bot->IsInWorld() && bot->GetPlayerbotAI() && unit && unit->IsCreature()
                && unit->IsInWorld() && unit->IsAlive() && unit->IsInMap(bot) && bot->CanAttack(unit)
                && !unit->IsCrowdControlled() && !unit->HasBreakableByDamageCrowdControlAura()
                && !unit->HasAuraType(SPELL_AURA_MOD_ROOT)
                && (movementOnly
                    ? !PossibleAttackTargetsValue::ProtectStar(unit, bot)
                        && !PossibleAttackTargetsValue::ProtectBreakableCC(unit, bot)
                    : targetadmission::AllowsAttack(bot, unit));
        }
        // A player-selected opener may have unlinked guards. Exempt their
        // aggro circles during the approach only, never from attack checks.
        Unit* ManualApproachTarget(Player* bot)
        {
            if (!bot || !bot->IsInWorld() || !bot->GetPlayerbotAI() || !bot->GetMap()->IsDungeon())
                return nullptr;
            auto* motion = bot->GetMotionMaster();
            MovementOwner requested = motion->RequestedBotMovementOwner();
            auto moving = [&](MovementOwner owner) {
                return requested == owner || (requested == MovementOwner::Native && motion->OwnsBotMovement(owner));
            };
            Player* puller = bot;
            if (!moving(MovementOwner::ManualPull))
            {
                if (!bot->GetPlayerbotAI()->IsFollowingPlayerPull() || !PlayerbotAI::IsTank(bot)
                    || bot->IsInCombat() || !moving(MovementOwner::Follow)) return nullptr;
                auto plan = tanksplit::GetPullPlan(bot);
                if (!plan.started || !plan.puller || !plan.target) return nullptr;
                puller = bot->GetMap()->GetPlayer(plan.puller);
                if (!puller || !puller->GetPlayerbotAI() || puller->GetGroup() != bot->GetGroup()) return nullptr;
                auto* order = PullStrategy::Get(puller->GetPlayerbotAI());
                if (!order || !order->HasAcceptedPlayerPull() || order->IsPlayerPullback()
                    || !order->GetTarget() || order->GetTarget()->GetObjectGuid() != plan.target) return nullptr;
            }
            auto* pull = PullStrategy::Get(puller->GetPlayerbotAI());
            if (!pull || !pull->HasPendingManualPull() || !pull->HasPullStarted()) return nullptr;
            Unit* primary = pull->GetTarget();
            return pull->IsManualPullTarget(primary) && !primary->IsInCombat()
                && PermittedIdleHostile(bot,primary,true) ? primary : nullptr;
        }

        // These four linked actors have boss scripts, so the normal unlinked
        // guard rule excludes them. Only the bound outer pull admits the others.
        bool ScreensSharkkis(Player* bot, Unit* primary, Unit* unit)
        {
            if (bot->GetMapId() != karathress::Map || primary->GetEntry() != karathress::Hunter
                || (unit->GetEntry() != karathress::Boss && unit->GetEntry() != karathress::Priest
                    && unit->GetEntry() != karathress::Shaman)) return false;
            auto council = encountergroup::CouncilState(bot);
            return council && karathress::BoundActor(*council,bot,karathress::Hunter) == primary
                && karathress::BoundActor(*council,bot,unit->GetEntry()) == unit;
        }

        bool ScreensOpener(Player* bot, Unit* primary, Unit* unit)
        {
            return primary && unit && !unit->IsInCombat() && (unit == primary
                || (unit->IsWithinDistInMap(primary,unit->GetAttackDistance(bot))
                    && (!partypos::IsBossLike(unit) || ScreensSharkkis(bot,primary,unit))
                    && PermittedIdleHostile(bot,unit,true)));
        }
        // Only inspect the current native spline. Never infer another waypoint
        // after a stop, a transport transition or the end of this movement.
        void AppendPatrol(Unit* unit, Obstacle& obstacle)
        {
            if (unit->GetTransport() || !unit->movespline || unit->movespline->Finalized()) return;
            auto const& move = *unit->movespline;
            auto const& spline = move._Spline();
            constexpr int32 until = 3000;
            for (int i = move._currentSplineIdx(); i < spline.last(); ++i)
            {
                int32 const begin = move.ComputeTimeToIndex(i), end = move.ComputeTimeToIndex(i + 1);
                if (begin >= until) break;
                if (end <= begin || end <= 0) continue;
                G3D::Vector3 point;
                spline.evaluate_percent(i, float(std::min(end, until) - begin) / float(end - begin), point);
                obstacle.points.push_back({point.x, point.y, point.z});
                if (end >= until) break;
            }
        }

        // PathFinder accepts circles. Cover each swept segment with overlapping
        // circles, widening them just enough to close the gaps at their edges.
        void AppendCircles(Obstacle const& obstacle, std::vector<hazard::Hazard>& zones,
            Movement::PointsArray const* route)
        {
            if (obstacle.points.empty()) return;
            hazard::Hazard circle{};
            circle.kind = hazard::HazardKind::IdleMobCircle;
            circle.source = ObjectGuid(obstacle.sourceGuid);
            auto add = [&](Point p, float radius)
            {
                circle.x = p.x; circle.y = p.y; circle.z = p.z; circle.radius = radius;
                zones.push_back(circle);
            };
            float const radius = obstacle.radius;
            add(obstacle.points.front(), radius);
            for (size_t i = 1; i < obstacle.points.size(); ++i)
            {
                auto const a = obstacle.points[i-1], b = obstacle.points[i];
                float const length = Distance(a, b);
                if (length <= 0.f) continue;
                unsigned const steps = std::max(1u, unsigned(std::ceil(length / std::max(1.f, radius * 0.5f))));
                float const r = std::hypot(radius, length / (2.f * steps));
                zones.back().radius = std::max(zones.back().radius, r);
                for (unsigned j = 1; j <= steps; ++j)
                {
                    float const t = float(j) / steps;
                    add({a.x+(b.x-a.x)*t, a.y+(b.y-a.y)*t, a.z+(b.z-a.z)*t}, r);
                }
                // A widened circle cannot extend the creature's real detection
                // range. Include the closest interior patrol position for a
                // grazing route. Project onto the plane normal to the patrol;
                // the two ends are already represented above. No LOS here.
                if (!route) continue;
                G3D::Vector3 const origin(a.x, a.y, a.z);
                G3D::Vector3 const axis = (G3D::Vector3(b.x, b.y, b.z) - origin) / length;
                float best = radius * radius, along = 0.f;
                for (size_t k = 1; k < route->size(); ++k)
                {
                    auto const from = (*route)[k-1] - origin, delta = (*route)[k] - (*route)[k-1];
                    auto const side = delta - axis * delta.dot(axis);
                    float const len2 = side.squaredLength();
                    float const t = len2 > 1e-8f ? std::clamp(-from.dot(side) / len2, 0.f, 1.f) : 0.5f;
                    auto const offset = from + delta * t;
                    float const u = offset.dot(axis);
                    if (u <= 0.f || u >= length) continue;
                    float const d2 = (offset - axis * u).squaredLength();
                    if (d2 <= best) { best = d2; along = u; }
                }
                if (along > 0.f && along != std::round(along * steps / length) * length / steps)
                {
                    auto const center = origin + axis * along;
                    // Keep the end last for the next leg's radius adjustment.
                    add({center.x, center.y, center.z}, radius);
                    std::iter_swap(zones.end() - 1, zones.end() - 2);
                }
            }
        }

        void AppendCircles(std::vector<Obstacle> const& obstacles, std::vector<hazard::Hazard>& zones,
            Movement::PointsArray const* route)
        {
            for (auto const& obstacle : obstacles) AppendCircles(obstacle, zones, route);
        }

        // Endpoints are checked separately, including the precise closest
        // point on each patrol segment. Use the same patrol centers as native
        // detours; LOS is evaluated only on overlapping runs of the route.
        bool RouteSafe(Player* bot, Movement::PointsArray const& path, std::vector<Obstacle> const& obstacles,
            FailureDetails* failure = nullptr)
        {
            if (path.empty()) return false;
            std::vector<hazard::Hazard> patrol;
            for (auto const& obstacle : obstacles)
            {
                if (obstacle.points.empty()) continue;
                Creature* mob = bot->GetMap()->GetCreature(ObjectGuid(obstacle.sourceGuid));
                if (!mob || !mob->AI()) continue;
                auto clear = [&](Point center)
                {
                    botmove::IdleObserver const observer(bot, mob, {center.x, center.y, center.z}, obstacle.radius);
                    G3D::Vector3 hit;
                    if (botmove::ClearsIdleObserver(observer, path, &hit, true)) return true;
                    Point const probe{hit.x, hit.y, hit.z};
                    if (failure && !failure->reason)
                    {
                        RecordObstacleFailure(failure, "idle-route", probe, obstacle, Distance(probe, center));
                        failure->obstacle = center;
                    }
                    return false;
                };
                if (obstacle.points.size() == 1)
                {
                    if (!clear(obstacle.points.front())) return false;
                    continue;
                }
                patrol.clear();
                AppendCircles(obstacle, patrol, &path);
                for (auto const& zone : patrol)
                    if (!clear({zone.x, zone.y, zone.z})) return false;
            }
            return true;
        }

        constexpr float PositionScanRange = 45.f;
        std::vector<Obstacle> LiveObstacles(Player* bot, Movement::PointsArray const* path = nullptr,
            Unit* permittedIdleTarget = nullptr, bool navigation = false, Point const* destination = nullptr,
            float searchRadius = 0.f)
        {
            std::vector<Obstacle> obstacles;
            PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
            bool const gauntletAdvance = akilzon::GauntletTankAdvance(bot)
                || akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding;
            bool const gauntletRanged = akilzon::GauntletRangedPosition(bot);
            if (!ai || !bot->IsInWorld()) return obstacles;
            Unit* const manual = ManualApproachTarget(bot);
            Unit* opening = nullptr;
            if (!permittedIdleTarget && bot->GetMap()->IsDungeon())
                if (PullStrategy* pull = PullStrategy::Get(ai); pull && (pull->IsPullPendingToStart() || pull->HasPullStarted()))
                    if (Unit* target = pull->GetTarget(); PermittedIdleHostile(bot, target, true)) opening = target;
            Unit* const approachTarget = opening || permittedIdleTarget || gauntletRanged ? nullptr : AdmittedApproachTarget(bot);
            if (!navigation && !opening && (!gauntletAdvance && !gauntletRanged && !permittedIdleTarget && !approachTarget
                && ((!bot->IsInCombat() && !kargath::Active(bot)) || !sPlayerbotAIConfig.combatMoveSafetyEnabled)))
                return obstacles;
            Unit* const permitted = permittedIdleTarget
                ? (PermittedIdleHostile(bot, permittedIdleTarget) ? permittedIdleTarget : nullptr)
                : opening ? opening : approachTarget;
            uint32 const pack = permitted && (permittedIdleTarget || opening)
                ? bot->GetMap()->GetSpawnManager().GetGroupIdForObject(permitted->GetObjectGuid()) : 0;
            struct Nearby
            {
                Player* bot;
                Point center;
                float range;
                WorldObject const& GetFocusObject() const { return *bot; }
                bool operator()(Unit* unit) const
                {
                    return unit && unit->IsCreature() && unit->IsInWorld() && unit->IsAlive()
                        && !unit->IsInCombat() && unit->IsInMap(bot) && unit->AI()
                        && unit->IsWithinDist3d(center.x, center.y, center.z, range)
                        && NeedsAggroClearance(unit) && !partypos::EngagedByParty(bot, unit);
                }
            };
            std::set<ObjectGuid> seen;
            float const range = navigation ? 80.f : PositionScanRange + searchRadius;
            auto scan = [&](Point center)
            {
                std::list<Unit*> units;
                Nearby check{bot, center, range};
                MaNGOS::UnitListSearcher<Nearby> searcher(units, check);
                Cell::VisitAllObjects(center.x, center.y, bot->GetMap(), searcher, range);
                for (Unit* unit : units)
                {
                    if (!seen.insert(unit->GetObjectGuid()).second) continue;
                    // Native encounter summons are intended combatants even
                    // before their first AttackStart has entered combat.
                    if (nightbane::IsSummonedSkeleton(bot, unit)) continue;
                    // Only the map's registered spawn group proves association. Each
                    // member retains its own control/protection/attack admission gate.
                    if (unit == opening || ScreensOpener(bot,manual,unit)) continue;
                    if ((unit == permitted || (pack
                        && bot->GetMap()->GetSpawnManager().GetGroupIdForObject(unit->GetObjectGuid()) == pack
                        && !partypos::IsBossLike(unit)))
                        && PermittedIdleHostile(bot, unit)) continue;
                    // Only this stage's explicitly scheduled native pairs are
                    // intended pulls. Other idle enemies remain obstacles.
                    if ((gauntletAdvance || navigation) && ScheduledApproach(bot, unit)) continue;
                    if (navigation && !static_cast<Creature*>(unit)->CanAggro()) continue;
                    Obstacle obstacle;
                    obstacle.sourceGuid = unit->GetObjectGuid().GetRawValue();
                    obstacle.sourceEntry = unit->GetEntry();
                    obstacle.points.push_back(At(unit));
                    // Fixed eagle-road slots were checked against native aggro
                    // distances. The generic five-yard padding would reject
                    // the right-wall route despite clearing the unopened pair.
                    float const margin = gauntletAdvance || gauntletRanged
                        ? std::min(1.0f, sPlayerbotAIConfig.combatMoveSafetyMargin)
                        : sPlayerbotAIConfig.combatMoveSafetyMargin;
                    float const attack = unit->GetAttackDistance(botmove::IdleSight::Mover(bot));
                    if (navigation && attack <= 0.f) continue;
                    obstacle.radius = attack + (navigation && !bot->IsInCombat() ? botmove::MoveOptions{}.tolerance : margin);
                    if (bot->GetMap()->IsDungeon()) AppendPatrol(unit, obstacle);
                    Bound(obstacle);
                    obstacles.push_back(std::move(obstacle));
                }
            };
            Point center = destination ? *destination : At(botmove::IdleSight::Mover(bot));
            scan(center);
            if (path)
                for (size_t i = 1; i < path->size(); ++i)
                {
                    auto const& a = (*path)[i - 1]; auto const& b = (*path)[i];
                    if (navigation && Distance(center, {b.x,b.y,b.z}) <= 30.f) continue;
                    uint32 const steps = std::max(1u, uint32(std::ceil(Distance({a.x,a.y,a.z}, {b.x,b.y,b.z}) / 20.0f)));
                    for (uint32 n = 1; n <= steps; ++n)
                    {
                        float const t = float(n) / steps;
                        Point const probe{a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t};
                        if (navigation && Distance(center, probe) <= 30.f) continue;
                        center = probe;
                        scan(center);
                    }
                }
            return obstacles;
        }

        // Retry only a rejected leg. FindGroundRoute owns the bounded native
        // obstacle query; the original requested endpoint and permissions stay fixed.
        bool TryGroundDetour(Player* bot, Movement::PointsArray const& original,
            std::vector<Obstacle> const& obstacles, bool ignoreIdleAdds, Unit* permittedIdleTarget,
            Movement::PointsArray& result)
        {
            if (original.size() < 2 || !movementplanning::Frame::Allowed() || !bot->GetPlayerbotAI()
                || bot->isRealPlayer() || bot->GetTransport()) return false;
            auto const& end = original.back();
            if (!hazard::SafeFromStoredHazardsAt(bot, end.x, end.y, end.z, true)) return false;

            auto zones = LiveRouteHazards(bot);
            AppendCircles(obstacles, zones, &original);
            if (!botmove::UsesGroundObstacles(bot, zones) && MovementRoom(bot).AllowsPath(original)) return false;
            Movement::PointsArray candidate;
            G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            if (!botmove::FindGroundRoute(bot, zones, start, end, candidate) || candidate.size() < 2)
                return false;
            if (!MovementRoom(bot).AllowsPath(candidate) || !janalai::FirewallPathSafe(bot, candidate)) return false;

            // A bend can enter a different pack's search area. Rescan the new
            // polyline, not just the units visible from the rejected one.
            if (!ignoreIdleAdds)
            {
                auto const nearby = LiveObstacles(bot, &candidate, permittedIdleTarget);
                auto const& finish = candidate.back();
                if (!IdleClear(bot, {finish.x,finish.y,finish.z}, nearby) || !RouteSafe(bot, candidate, nearby)) return false;
            }
            if (!LiveHazardRouteSafe(bot, candidate)) return false;
            result.swap(candidate);
            return true;
        }



    }

    void AppendRouteObstacles(Player* bot, Movement::PointsArray const* path, std::vector<hazard::Hazard>& zones)
    {
        if (bot && bot->IsInWorld() && !bot->isRealPlayer() && bot->GetMap()->IsDungeon()
            && (!bot->IsInCombat() || sPlayerbotAIConfig.combatMoveSafetyEnabled))
            AppendCircles(LiveObstacles(bot, path, nullptr, true), zones, path);
    }

    static bool ScheduledApproach(Player* bot, Unit* unit)
    {
        // An incoming defense wave already has a route through our gate.
        // Permit the approach only, retaining marks, roots and breakable CC.
        if (encountercombat::CommittedWaveTarget(bot, unit))
            return PermittedIdleHostile(bot, unit, true);
        if (!akilzon::GauntletPermitsApproach(bot, unit)) return false;
        // A released follower may traverse the scheduled pull without permission to attack it.
        bool const following = akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding
            && bot != akilzon::GauntletTank(bot);
        return PermittedIdleHostile(bot, unit, following);
    }

    bool AdmittedEncounterApproach(Player* bot, Unit* unit)
    {
        return ScreensOpener(bot,ManualApproachTarget(bot),unit) || ScheduledApproach(bot,unit);
    }

    bool NeedsAggroClearance(Unit* unit)
    {
        if (!unit) return false;
        if (unit->GetTypeId() != TYPEID_UNIT || unit->IsInCombat()) return true;
        if (targetpolicy::IgnoresAdd(PossibleAttackTargetsValue::IgnoreModeOf(unit)))
            return false;
        Creature* creature = static_cast<Creature*>(unit);
        UnitAI* ai = creature->AI();
        if (!ai || ai->GetReactState() != REACT_PASSIVE)
            return true;
        // Passive totems can deal scripted area damage, which the hazard layer checks.
        if (creature->IsTotem() && static_cast<Totem const*>(creature)->GetTotemType() == TOTEM_PASSIVE)
            return false;
        return ai->IsMeleeEnabled() || ai->IsCombatMovement();
    }




    void HoldDpsPosition(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported()
            || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot) || !bot->GetGroup()) return;

        // Keep DPS from following a manual pull out of position. A tank's
        // movement does not revoke admitted casts, Auto Shot or pet attacks.
        uint32 const now = WorldTimer::getMSTime();
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!tank || !tank->IsInWorld() || !tank->IsAlive() || tank->IsBeingTeleported()
                || !tank->IsInMap(bot) || !tank->GetPlayerbotAI() || !PlayerbotAI::IsTank(tank)) continue;
            auto const& state = ai::combatmovement::StateOf(tank);
            if (state.manualPullbackSet && state.manualPullbackUntil
                && tank->GetMapId() == state.manualPullbackMap
                && tank->GetInstanceId() == state.manualPullbackInstance
                && int32(now - state.manualPullbackUntil) < 0)
            {
                bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Opening);
                return;
            }
        }
    }

    Unit* AdmittedApproachTarget(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || PlayerbotAI::IsTank(bot)) return nullptr;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        if (!ai) return nullptr;
        Unit* target = bot->GetVictim();
        if (!target)
            target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!PermittedIdleHostile(bot, target) || AttackAction::ShouldControlThreat(ai, bot, target)
            || dpsfsm::WaitingForPreparation(ai, target)) return nullptr;
        // A cached DPS target is not an order to pull a reset boss.
        if (bot->GetMap()->IsDungeon() && !target->IsInCombat() && partypos::IsBossLike(target)) return nullptr;
        return target;
    }
    bool CombatPositionDiagnosticDue(Player* bot, bool consume)
    {
        uint32 const now = WorldTimer::getMSTime();
        uint32& logged = ai::combatmovement::StateOf(bot).combatPositionLogged;
        if (logged && WorldTimer::getMSTimeDiff(logged, now) < 5000) return false;
        if (consume) logged = now ? now : 1;
        return true;
    }
    void RoomLimit::Apply(PathFinder& finder) const
    {
        finder.SetGroundStepAllowed(step);
    }

    RoomLimit MovementRoom(Player* bot)
    {
        if (!bot) return {};
        auto bounded = [bot](char const* pointFailure, char const* pathFailure, auto contains) -> RoomLimit {
            return {bot->GetPositionX(), bot->GetPositionY(), pointFailure, pathFailure, contains,
                [contains](float, float, float x, float y) { return contains(x, y); }};
        };
        if (float const radius = vashj::DeckLimit(bot); radius > 0.f)
            return bounded("vashj-deck", "vashj-deck-route",
                [radius](float x, float y) { return vashj::InsideDeck(radius, x, y); });
        // Keep the ground tank out of the two pillar lanes. Outside the lane
        // allow inward steps after knockbacks without constraining phoenix pickup.
        if (bot->GetMapId() == 550 && bot->IsInCombat() && bot->GetGroup()
            && PlayerbotAI::IsTank(bot) && !the_eye_kaelthas::GravityFlight(bot))
            if (Creature* boss = the_eye_kaelthas::Prince(bot); boss && boss->GetVictim() == bot
                && bot->CanAttack(boss) && (!boss->AI() || !boss->AI()->GetCombatScriptStatus()))
            {
                return {bot->GetPositionX(), bot->GetPositionY(), "kael-lane", "kael-lane-route",
                    [](float, float y) { return std::abs(y) <= 20.f; },
                    [](float, float y, float, float ny) { return std::abs(ny) <= std::max(20.f, std::abs(y)); }};
            }
        if (malacrass::HallActive(bot))
        {
            // Before entry neither axis may stray farther towards the pillars.
            return {bot->GetPositionX(), bot->GetPositionY(), "malacrass-hall", "malacrass-hall-route",
                malacrass::InHall, [](float x, float y, float nx, float ny) {
                    return nx >= std::min(x, malacrass::HallLeft) && nx <= std::max(x, malacrass::HallRight)
                        && ny >= std::min(y, malacrass::HallFront) && ny <= std::max(y, malacrass::HallEntrance);
                }};
        }
        if (auto arena = bossarena::OccupiedBounds(bot))
        {
            if (arena->footprint)
                return bounded("arena-endpoint", "arena-route", arena->footprint);
            return bounded("arena-endpoint", "arena-route",
                [a = *arena](float x, float y) { return bossarena::Inside(a, x, y); });
        }
        return {};
    }

    static bool EncounterBoundsAllow(Player* bot, float x, float y, float z, FailureDetails* failure)
    {
        auto fail = [&](char const* reason)
        {
            if (failure && !failure->reason)
            { failure->reason = reason; failure->probe = {x, y, z}; }
            return false;
        };
        auto const room = MovementRoom(bot);
        if (!room.Allows(x, y)) return fail(room.pointFailure);
        if (!janalai::FirewallPointSafe(bot, x, y)) return fail("janalai-firewall");
        return true;
    }

    bool PositionSafe(Player* bot, float x, float y, float z, FailureDetails* failure)
    {
        Point const point{x,y,z};
        return EncounterBoundsAllow(bot,x,y,z,failure)
            && IdleClear(bot, point, LiveObstacles(bot, nullptr, nullptr, false, &point), failure);
    }

    std::function<bool(float,float)> FormationPositionCheck(Player* leader, std::list<Unit*> const& nearby,
        float centerX, float centerY, float radius)
    {
        // Match SafeFromIdleHostiles: the member anchors the search, the
        // leader supplies the original aggro rules and probe height.
        float const z = leader->GetPositionZ();
        Point const center{centerX, centerY, z};
        // Pad only the broad phase for float rounding at large map coordinates.
        auto obstacles = LiveObstacles(leader, nullptr, nullptr, false, &center, radius + 0.01f);
        std::vector<hazard::Hazard> idle;
        for (Unit* unit : nearby)
        {
            hazard::Hazard h;
            if (hazard::IdleMobHazard(leader, unit, h)) idle.push_back(h);
        }
        return [leader, z, obstacles = std::move(obstacles), idle = std::move(idle)](float x, float y)
        {
            if (!EncounterBoundsAllow(leader, x, y, z, nullptr)) return false;
            if (!IdleClear(leader, {x,y,z}, obstacles, nullptr, PositionScanRange)) return false;
            for (auto const& h : idle)
                if (hazard::HazardBlocks(leader, h, x, y, z)) return false;
            return true;
        };
    }

    std::function<bool(float,float)> IdlePositionCheck(Player* bot, std::list<Unit*> const& nearby)
    {
        auto obstacles = LiveObstacles(bot);
        std::set<uint64> seen;
        for (auto const& obstacle : obstacles) seen.insert(obstacle.sourceGuid);
        for (Unit* unit : nearby)
        {
            hazard::Hazard h;
            if (!unit || !unit->IsCreature() || !seen.insert(unit->GetObjectGuid().GetRawValue()).second
                || !hazard::IdleMobHazard(bot,unit,h)) continue;
            Obstacle obstacle;
            obstacle.sourceGuid = unit->GetObjectGuid().GetRawValue();
            obstacle.sourceEntry = unit->GetEntry();
            obstacle.points.push_back(At(unit));
            obstacle.radius = unit->GetAttackDistance(bot);
            Bound(obstacle);
            obstacles.push_back(std::move(obstacle));
        }
        return [bot, obstacles=std::move(obstacles)](float x,float y)
        {
            float z = bot->GetPositionZ();
            if (!partypos::TerrainOK(bot->GetMap(), z, x, y, z)) return false;
            return EncounterBoundsAllow(bot,x,y,z,nullptr) && IdleClear(bot,{x,y,z},obstacles);
        };
    }
    static bool CheckMove(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath, bool ignoreIdleAdds,
        Unit* permittedIdleTarget, FailureDetails* failure, bool* complete, Movement::PointsArray* supplied)
    {
        if (complete) *complete = false;
        if (checkedPath) checkedPath->clear();
        if (failure) *failure = FailureDetails();
        auto fail = [&](char const* reason)
        {
            if (failure && !failure->reason)
            { failure->reason = reason; failure->probe = {x, y, z}; }
            return false;
        };
        if (permittedIdleTarget && !PermittedIdleHostile(bot, permittedIdleTarget)) return fail("target-permission");
        Unit* const approachTarget = permittedIdleTarget ? nullptr : AdmittedApproachTarget(bot);
        bool const gauntletAdvance = akilzon::GauntletTankAdvance(bot);
        bool const gauntletRanged = akilzon::GauntletRangedPosition(bot);
        bool const janalaiActive = janalai::ActiveInstance(bot) != nullptr;
        auto const room = MovementRoom(bot);
        if (!room.Allows(x, y)) return fail(room.pointFailure);
        if (!janalai::FirewallPointSafe(bot, x, y)) return fail("janalai-firewall");
        // A requested route must contain checked points even before this bot enters combat.
        if (!supplied && !checkedPath && !janalaiActive && !gauntletAdvance && !gauntletRanged && !ignoreIdleAdds && !permittedIdleTarget && !approachTarget && !room.step && !kargath::Active(bot)
            && (!bot || !bot->IsInWorld() || !bot->IsInCombat()
                || !sPlayerbotAIConfig.combatMoveSafetyEnabled)) return true;
        Movement::PointsArray generated;
        auto& path = supplied ? *supplied : generated;
        bool reached = false;
        if (!supplied)
        {
            PathFinder finder(bot);
            room.Apply(finder);
            if (!finder.calculate(x, y, z) || !finder.IsPathExecutable())
                return fail("navmesh");
            generated = finder.getPath();
            reached = finder.IsPathComplete();
        }
        if (path.empty()) return fail("empty-path");
        if (!room.AllowsPath(path))
        {
            // A stored route can outlive entry into the room. Rebuild from the
            // current position, never accept an outside endpoint or stale bend.
            Movement::PointsArray alternate;
            if (!supplied || !room.Allows(path.back().x, path.back().y)
                || !TryGroundDetour(bot, path, {}, ignoreIdleAdds, permittedIdleTarget, alternate))
                return fail(room.pathFailure);
            path.swap(alternate);
        }
        if (!janalai::FirewallPathSafe(bot, path)) return fail("janalai-firewall-route");
        botmove::IdleSight sight(bot);
        std::vector<Obstacle> obstacles;
        bool safe = true;
        if (!ignoreIdleAdds)
        {
            obstacles = LiveObstacles(bot, &path, permittedIdleTarget);
            if (!IdleClear(bot, {x, y, z}, obstacles, failure)) return fail("idle-endpoint");
            auto const& end = path.back();
            if ((end.x != x || end.y != y || end.z != z)
                && !IdleClear(bot, {end.x, end.y, end.z}, obstacles, failure)) return fail("idle-path-endpoint");
            if (path.size() == 1)
            {
                if (Distance(At(bot), {end.x, end.y, end.z}) > 0.5f) return fail("single-point-path");
            }
            else
            {
                path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                safe = RouteSafe(bot, path, obstacles, failure);
            }
        }
        if (!safe || !LiveHazardRouteSafe(bot, path, failure))
        {
            Movement::PointsArray alternate;
            if ((!supplied && !checkedPath) || !TryGroundDetour(bot, path, obstacles, ignoreIdleAdds, permittedIdleTarget, alternate))
                return fail(safe ? "hazard-route" : "route");
            path.swap(alternate);
            if (failure) *failure = FailureDetails();
        }
        if (checkedPath)
            for (auto const& point : path) checkedPath->push_back({point.x, point.y, point.z});
        if (complete) *complete = reached;
        return true;
    }
    bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath, bool ignoreIdleAdds,
        Unit* permittedIdleTarget, FailureDetails* failure, bool* complete)
    {
        return CheckMove(bot, x, y, z, checkedPath, ignoreIdleAdds, permittedIdleTarget, failure, complete, nullptr);
    }
    bool ExecuteCheckedMove(Player* bot, std::vector<Point> const& route, bool complete)
    {
        if (!bot || route.size() < 2) return false;
        auto& motion = *bot->GetMotionMaster();
        if (!motion.CanChangeMovement()) return false;
        // Preserve a matching active route, including all remaining bends.
        auto const& move = *bot->movespline;
        if (!move.Finalized() && move.HasNavmeshPath() && move.IsPathComplete() == complete
            && motion.GetCurrentMovementGeneratorType() == IDLE_MOTION_TYPE
            && motion.OwnsBotMovement(motion.RequestedBotMovementOwner()))
        {
            auto const& spline = move._Spline();
            int32 i = move.GetRawPathIndex();
            if (spline.last() - i == int32(route.size() - 1)
                && std::equal(route.begin() + 1, route.end(), spline.getPoints().begin() + i + 1,
                    [](Point const& p, G3D::Vector3 const& q) { return p.x == q.x && p.y == q.y && p.z == q.z; }))
                return true;
        }
        Movement::PointsArray points;
        points.reserve(route.size());
        for (auto const& p : route) points.emplace_back(p.x, p.y, p.z);
        botmove::PathOptions options;
        options.complete = complete;
        return botmove::ExecutePath(bot, points, options);
    }

    bool AdmitExistingRoute(Player* bot, float x, float y, float z, Movement::PointsArray& path)
    {
        return bot && path.size() >= 2 && CheckMove(bot, x, y, z, nullptr, false, nullptr, nullptr, nullptr, &path);
    }
    bool PathAllowed(Player* bot, std::vector<Point> const& points, Movement::PointsArray* detour)
    {
        if (detour) detour->clear();
        if (!bot || points.size() < 2) return false;
        if (!janalai::FirewallPathSafe(bot, points)) return false;
        auto const room = MovementRoom(bot);
        if (!room.Allows(points.back().x, points.back().y)) return false;
        bool const inRoom = room.AllowsPath(points);
        Unit* const approachTarget = AdmittedApproachTarget(bot);
        if (inRoom && !approachTarget && (!bot->IsInCombat() || !sPlayerbotAIConfig.combatMoveSafetyEnabled)) return true;
        Movement::PointsArray path;
        for (Point const& p : points) path.emplace_back(p.x, p.y, p.z);
        path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        botmove::IdleSight sight(bot);
        std::vector<Obstacle> const obstacles = LiveObstacles(bot, &path);
        auto const& end = path.back();
        FailureDetails failure;
        bool const allowed = IdleClear(bot, {end.x, end.y, end.z}, obstacles, &failure)
            && ((inRoom && RouteSafe(bot, path, obstacles, &failure))
                || (detour && TryGroundDetour(bot, path, obstacles, false, nullptr, *detour)));
        if (!allowed && bot->GetMapId() == 532 && std::getenv("BOT_KARA_AUDIT"))
        {
            static thread_local std::map<uint32, uint32> logged;
            uint32 const now = WorldTimer::getMSTime();
            uint32& last = logged[bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, now) >= 2000)
            {
                last = now ? now : 1;
                sLog.outError("[KARA-PULLBACK-REJECT] tick=%u guid=%u reason=%s source=" UI64FMTD " entry=%u distance=%.3f radius=%.3f probe=%.3f,%.3f,%.3f obstacle=%.3f,%.3f,%.3f end=%.3f,%.3f,%.3f",
                    now, bot->GetGUIDLow(), failure.reason ? failure.reason : "unknown",
                    failure.sourceGuid, failure.sourceEntry, failure.distance, failure.radius,
                    failure.probe.x, failure.probe.y, failure.probe.z,
                    failure.obstacle.x, failure.obstacle.y, failure.obstacle.z, end.x, end.y, end.z);
            }
        }
        return allowed;
    }
    bool PlayerPullbackPathAllowed(Player* bot, std::vector<Point> const& points, Movement::PointsArray* detour)
    {
        if (detour) detour->clear();
        if (!bot || points.size() < 2) return false;
        if (!janalai::FirewallPathSafe(bot, points)) return false;
        auto const room = MovementRoom(bot);
        if (!room.Allows(points.back().x, points.back().y)) return false;
        bool const inRoom = room.AllowsPath(points);
        Movement::PointsArray path;
        for (Point const& point : points) path.emplace_back(point.x, point.y, point.z);
        path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        return (inRoom && LiveHazardRouteSafe(bot, path))
            || (detour && TryGroundDetour(bot, path, {}, true, nullptr, *detour));
    }
    bool MoveFacingEnemy(Player* tank, std::vector<Point> const& points, Unit* preferred, bool lateral,
        Movement::PathOrigin origin, bool complete)
    {
        if (!tank || !tank->IsInWorld() || tank->GetTransport() || points.size() < 2)
            return false;

        auto const attackingTank = [tank](Unit* enemy)
        {
            return enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(tank)
                && enemy->GetVictim() == tank;
        };
        Unit* enemy = attackingTank(preferred) ? preferred : tank->GetVictim();
        if (!attackingTank(enemy))
        {
            enemy = nullptr;
            for (Unit* attacker : tank->getAttackers())
                if (attackingTank(attacker) && (!enemy || tank->GetDistance(attacker) < tank->GetDistance(enemy)))
                    enemy = attacker;
        }
        if (!enemy && preferred && preferred->IsAlive() && preferred->IsInWorld() && preferred->IsInMap(tank))
            enemy = preferred;

        auto& motion = *tank->GetMotionMaster();
        if (!motion.CanChangeMovement()) return false;
        auto const& destination = points.back();
        if (!lateral && enemy && !tank->movespline->Finalized() && tank->movespline->isFacingTarget()
            && tank->movespline->GetFacing().target == enemy->GetObjectGuid().GetRawValue()
            && (tank->movespline->FinalDestination() - G3D::Vector3(destination.x, destination.y, destination.z)).squaredLength() < 0.25f)
            return true;

        Movement::PointsArray path;
        for (Point const& point : points)
            path.emplace_back(point.x, point.y, point.z);
        botmove::PathOptions options;
        options.origin = origin;
        options.complete = complete;
        if (lateral)
        {
            std::vector<tankcarry::Point> route, threats;
            for (auto const& point : points) route.push_back({point.x, point.y, point.z});
            for (Unit* attacker : tank->getAttackers())
                if (attackingTank(attacker) && attacker->CanReachWithMeleeAttack(tank)
                    && PossibleAttackTargetsValue::IsMeleeAttacker(attacker))
                    threats.push_back({attacker->GetPositionX(), attacker->GetPositionY(), attacker->GetPositionZ()});
            tankcarry::Point anchor;
            if (enemy) anchor = {enemy->GetPositionX(), enemy->GetPositionY(), enemy->GetPositionZ()};
            auto const facing = tankcarry::ChooseFacing(route, threats, tank->GetOrientation(), enemy ? &anchor : nullptr);
            options.orientation = facing.orientation;
        }
        else if (enemy)
        {
            options.face = enemy;
        }
        // The core follows the complete checked route with forward/strafe packets.
        // Enemy facing is preferred only while it permits movement without backing up.
        options.playerMovement = true;
        return botmove::ExecutePath(tank, path, options);
    }




} }
