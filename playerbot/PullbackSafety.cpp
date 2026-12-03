#include "playerbot/playerbot.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PartyControl.h"
#include "playerbot/AkilzonTactics.h"
#include "playerbot/EscapePathSafety.h"
#include "playerbot/SimScenario.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/DungeonRoute.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/KargathArena.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/TankCarryPolicy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "MotionGenerators/PathFinder.h"
#include "MotionGenerators/WaypointManager.h"
#include "MotionGenerators/WaypointMovementGenerator.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"

namespace ai { namespace pullback
{
    namespace
    {
        State& OwnState(Player* bot) { return dungeonroute::StateOf(bot).combatPullback; }
        bool Valid(Player* bot, State const& state)
        {
            if (!simscenario::IsDungeonRunBot(bot) || !bot->IsAlive() || bot->IsBeingTeleported()
                || !state.active || bot->GetMapId() != state.map || bot->GetInstanceId() != state.instance
                || !bot->GetGroup() || bot->GetGroup()->GetId() != state.group) return false;
            if (encounteradds::PolicyBoss(bot)) return false;
            PlayerbotAI* ai = bot->GetPlayerbotAI();
            Unit* target = ai ? ai->GetUnit(ObjectGuid(state.target)) : nullptr;
            if (!partypos::EngagedByParty(bot, target)) return false;
            // [2026-11-17 站长口径] **拉回只在"我确实拉着它、还没进近战"时有效**：
            //   仇恨被别人（OT/换坦）拿走，或已经贴身开打，就该立刻结束拉回 ——
            //   否则拉回会一直和我自己的追击/接战抢移动权，表现就是坦克在两个点之间来回跑。
            if (!target || target->GetVictim() != bot) return false;
            if (bot->CanReachWithMeleeAttack(target)) return false;
            return true;
        }
        Player* Owner(Player* member)
        {
            if (!member || !member->IsInWorld() || !member->GetGroup()) return nullptr;
            Player* owner = nullptr;
            for (GroupReference* ref = member->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* candidate = ref->getSource();
                if (!candidate || !candidate->IsInMap(member) || !candidate->GetPlayerbotAI()) continue;
                State const& state = OwnState(candidate);
                if (Valid(candidate, state) && (!owner || candidate->GetGUIDLow() < owner->GetGUIDLow()))
                    owner = candidate;
            }
            return owner;
        }
        Point At(Unit* unit) { return {unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()}; }
        float Distance(Point a, Point b) { return SegmentDistance(a, b, b); }
        float ObstacleDistance(Point p, Obstacle const& obstacle)
        {
            float best = Distance(p, obstacle.points.front());
            for (size_t i = 1; i < obstacle.points.size(); ++i)
                best = std::min(best, SegmentDistance(p, obstacle.points[i - 1], obstacle.points[i]));
            return best;
        }
        bool EngagedByParty(Player* owner, Creature* creature)
        {
            for (GroupReference* ref = owner->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInMap(owner)) continue;
                if (creature->GetVictim() == member || creature->getThreatManager().getThreat(member) > 0)
                    return true;
                if (Pet* pet = member->GetPet())
                    if (creature->GetVictim() == pet || creature->getThreatManager().getThreat(pet) > 0)
                        return true;
            }
            return false;
        }
        void Collect(Player* owner, State& state, uint32 now)
        {
            state.obstacles.clear();
            state.routesKnown = true;
            Map* map = owner->GetMap();
            Unit* target = owner->GetPlayerbotAI()->GetUnit(ObjectGuid(state.target));
            uint32 const pack = target && target->GetTypeId() == TYPEID_UNIT
                ? map->GetSpawnManager().GetGroupIdForObject(target->GetObjectGuid()) : 0;
            // Scan the map store, not just a 30/40-yard grid around the tank:
            // a distant patroller can have a route passing through this position.
            auto& store = map->GetObjectsStore();
            static std::mutex patrolMutex;
            static std::map<std::pair<uint32, uint64>, PatrolCache> patrolGeometry;
            for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
            {
                Creature* c = it->second;
                if (!c || !c->IsAlive() || !c->IsInWorld() || c->IsCritter() || !owner->CanAttack(c)
                    || !NeedsAggroClearance(c)) continue;
                if (c == target || (pack && map->GetSpawnManager().GetGroupIdForObject(c->GetObjectGuid()) == pack)
                    || EngagedByParty(owner, c)) continue;
                Obstacle obstacle;
                obstacle.sourceGuid = c->GetObjectGuid().GetRawValue();
                obstacle.sourceEntry = c->GetEntry();
                // Include combat reach so the requested clearance is outside its body.
                obstacle.radius = CLEARANCE + c->GetCombatReach();
                obstacle.points.push_back(At(c));
                // A fighting patroller is no longer travelling its patrol route.
                // Party-engaged creatures were excluded above; other fights only
                // reserve the creature's current position, not its idle route.
                if (c->IsInCombat())
                {
                    Bound(obstacle);
                    state.obstacles.push_back(std::move(obstacle));
                    continue;
                }
                WaypointPath* patrol = nullptr;
                WaypointMovementGenerator<Creature>* waypoints = nullptr;
                for (auto motion = c->GetMotionMaster()->begin(); motion != c->GetMotionMaster()->end(); ++motion)
                    if (auto* candidate = dynamic_cast<WaypointMovementGenerator<Creature>*>(*motion))
                        waypoints = candidate;
                bool const liveWaypoints = waypoints != nullptr;
                bool const closed = !dynamic_cast<LinearWPMovementGenerator<Creature>*>(waypoints);
                auto const known = state.patrols.find(c->GetObjectGuid().GetRawValue());
                if (waypoints)
                {
                    uint32 pathId = 0;
                    WaypointPathOrigin origin = PATH_NO_PATH;
                    waypoints->GetPathInformation(pathId, origin);
                    patrol = sWaypointMgr.GetPathFromOrigin(c->GetEntry(), c->GetDbGuid(), int32(pathId), origin);
                }
                else if (known == state.patrols.end() && c->GetDefaultMovementType() == WAYPOINT_MOTION_TYPE)
                {
                    WaypointPathOrigin origin = PATH_NO_PATH;
                    patrol = sWaypointMgr.GetDefaultPath(c->GetEntry(), c->GetDbGuid(), &origin);
                }
                if (patrol)
                {
                    WaypointPath* path = patrol;
                    {
                        std::vector<Point> nodes;
                        for (auto const& node : *path)
                            nodes.push_back({node.second.x, node.second.y, node.second.z});
                        PatrolCache& cached = state.patrols[c->GetObjectGuid().GetRawValue()];
                        auto const cacheKey = std::make_pair(owner->GetMapId(), c->GetObjectGuid().GetRawValue());
                        if (!cached.initialized)
                        {
                            std::lock_guard<std::mutex> lock(patrolMutex);
                            auto previous = patrolGeometry.find(cacheKey);
                            if (previous != patrolGeometry.end()) cached = previous->second;
                        }
                        bool const unchanged = cached.initialized && cached.closed == closed && nodes.size() == cached.nodes.size()
                            && std::equal(nodes.begin(), nodes.end(), cached.nodes.begin(),
                                [](Point a, Point b) { return a.x == b.x && a.y == b.y && a.z == b.z; });
                        if (!unchanged)
                        {
                            cached.initialized = true; cached.closed = closed;
                            cached.nodes = nodes; cached.route.clear(); cached.valid = !nodes.empty();
                            size_t const legs = nodes.size() > 1 ? nodes.size() - (closed ? 0 : 1) : 0;
                            if (!nodes.empty()) cached.route.push_back(nodes.front());
                            for (size_t i = 0; i < legs && cached.valid; ++i)
                            {
                                // BuildIntPath starts each leg at the last point it
                                // actually appended, not the requested previous node.
                                Point const a = cached.route.back(), b = nodes[(i + 1) % nodes.size()];
                                PathFinder leg(c, true);
                                leg.calculate(G3D::Vector3(a.x, a.y, a.z), G3D::Vector3(b.x, b.y, b.z), true);
                                // The native executor skips the first generated point.
                                // Empty/single-point output adds no movement; a partial
                                // endpoint is where the NPC really stops. Reserve that
                                // exact geometry without authorizing a bot shortcut.
                                auto const& generated = leg.getPath();
                                for (size_t point = 1; point < generated.size(); ++point)
                                    cached.route.push_back({generated[point].x, generated[point].y, generated[point].z});
                            }
                            std::lock_guard<std::mutex> lock(patrolMutex);
                            patrolGeometry[cacheKey] = cached;
                        }
                        if (cached.valid)
                            obstacle.points.insert(obstacle.points.end(), cached.route.begin(), cached.route.end());
                        else
                            state.routesKnown = false;
                    }
                }
                else if (known != state.patrols.end())
                {
                    if (known->second.valid)
                        obstacle.points.insert(obstacle.points.end(), known->second.route.begin(), known->second.route.end());
                    else
                        state.routesKnown = false;
                }
                else if (liveWaypoints || c->GetDefaultMovementType() == WAYPOINT_MOTION_TYPE)
                    state.routesKnown = false;
                else if (c->GetDefaultMovementType() == RANDOM_MOTION_TYPE)
                {
                    Point home;
                    c->GetRespawnCoord(home.x, home.y, home.z);
                    obstacle.points.push_back(home);
                    obstacle.radius += c->GetRespawnRadius();
                }
                Bound(obstacle);
                state.obstacles.push_back(std::move(obstacle));
            }
            state.scanned = now;
        }
        bool RouteSafe(Player* bot, Movement::PointsArray const& path, std::vector<Obstacle> const& obstacles,
            bool checkHazards = true, FailureDetails* failure = nullptr)
        {
            if (path.size() < 2) return false;
            Point const start = At(bot);
            Point low = start, high = start;
            for (auto const& point : path)
            {
                low.x = std::min(low.x, point.x); high.x = std::max(high.x, point.x);
                low.y = std::min(low.y, point.y); high.y = std::max(high.y, point.y);
                low.z = std::min(low.z, point.z); high.z = std::max(high.z, point.z);
            }
            for (Obstacle const& obstacle : obstacles)
            {
                if (obstacle.bounded && (high.x < obstacle.low.x - obstacle.radius || low.x > obstacle.high.x + obstacle.radius
                    || high.y < obstacle.low.y - obstacle.radius || low.y > obstacle.high.y + obstacle.radius
                    || high.z < obstacle.low.z - obstacle.radius || low.z > obstacle.high.z + obstacle.radius)) continue;
                float floor = std::min(obstacle.radius, ObstacleDistance(start, obstacle));
                for (size_t i = 1; i < path.size(); ++i)
                {
                    Point const a{path[i - 1].x, path[i - 1].y, path[i - 1].z};
                    Point const b{path[i].x, path[i].y, path[i].z};
                    uint32 const steps = std::max(1u, uint32(std::ceil(Distance(a, b) * 2.0f)));
                    for (uint32 n = 0; n <= steps; ++n)
                    {
                        float const t = float(n) / steps;
                        Point const p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
                        // If already too close, escape without approaching it further.
                        float const clearance = ObstacleDistance(p, obstacle);
                        if (clearance + 0.05f < floor)
                        { RecordObstacleFailure(failure, "idle-route", p, obstacle, clearance); return false; }
                        floor = std::max(floor, std::min(obstacle.radius, clearance));
                    }
                }
            }
            if (checkHazards)
                for (size_t i = 1; i < path.size(); ++i)
                    if (!partypos::PathSafeFromHazards(bot, path[i - 1].x, path[i - 1].y, path[i - 1].z,
                        path[i].x, path[i].y, path[i].z))
                    {
                        if (failure && !failure->reason)
                        { failure->reason = "hazard-route"; failure->probe = {path[i].x, path[i].y, path[i].z}; }
                        return false;
                    }
            return true;
        }
        bool LiveHazardRouteSafe(Player* bot, Movement::PointsArray const& path, FailureDetails* failure = nullptr)
        {
            if (path.empty()) return false;
            bool const endpointSafe = partypos::SafeFromHazards(bot, path.back().x, path.back().y);
            if (!endpointSafe && !failure) return false;
            PlayerbotAI* ai = bot->GetPlayerbotAI();
            if (!ai) return endpointSafe;
            auto const hazards = ai->GetAiObjectContext()->GetValue<std::list<HazardPosition>>("hazards")->Get();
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
                for (auto const& entry : hazards)
                    if (entry.first.getMapId() == bot->GetMapId()
                        && hazard::HazardBlocks(bot, entry.info, end.x, end.y, bot->GetPositionZ()))
                    {
                        auto const& info = entry.info;
                        record("hazard-endpoint", {end.x, end.y, end.z}, {info.x, info.y, info.z}, info,
                            std::hypot(end.x - info.x, end.y - info.y));
                        break;
                    }
                return false;
            }
            for (auto const& hazard : hazards)
            {
                if (hazard.first.getMapId() != bot->GetMapId() || !hazard::Dodges(bot, hazard.info))
                    continue;
                for (size_t i = 1; i < path.size(); ++i)
                    if (!pathsafety::NonIntrudingSegment2D(path[i-1].x, path[i-1].y, path[i].x, path[i].y,
                        hazard.first.getX(), hazard.first.getY(), hazard::Reach(hazard.info)))
                    {
                        record("hazard-route", {path[i].x, path[i].y, path[i].z},
                            {hazard.first.getX(), hazard.first.getY(), hazard.info.z}, hazard.info,
                            SegmentDistance({hazard.first.getX(), hazard.first.getY(), 0},
                                {path[i-1].x, path[i-1].y, 0}, {path[i].x, path[i].y, 0}));
                        return false;
                    }
            }
            return true;
        }
        bool PermittedIdleHostile(Player* bot, Unit* unit)
        {
            return bot && bot->IsInWorld() && bot->GetPlayerbotAI() && unit && unit->IsCreature()
                && unit->IsInWorld() && unit->IsAlive() && unit->IsInMap(bot) && bot->CanAttack(unit)
                && !unit->IsCrowdControlled() && !unit->HasBreakableByDamageCrowdControlAura()
                && !unit->HasAuraType(SPELL_AURA_MOD_ROOT)
                && targetadmission::AllowsAttack(bot, unit);
        }
        std::vector<Obstacle> LiveObstacles(Player* bot, Movement::PointsArray const* path = nullptr,
            Unit* permittedIdleTarget = nullptr)
        {
            std::vector<Obstacle> obstacles;
            PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
            bool const gauntletAdvance = akilzon::GauntletTankAdvance(bot);
            bool const gauntletRanged = akilzon::GauntletRangedPosition(bot);
            Unit* const approachTarget = permittedIdleTarget || gauntletRanged ? nullptr : AdmittedApproachTarget(bot);
            if (!ai || !bot->IsInWorld() || (!gauntletAdvance && !gauntletRanged && !permittedIdleTarget && !approachTarget
                && ((!bot->IsInCombat() && !kargath::Active(bot)) || !sPlayerbotAIConfig.combatMoveSafetyEnabled)))
                return obstacles;
            Unit* const permitted = permittedIdleTarget
                ? (PermittedIdleHostile(bot, permittedIdleTarget) ? permittedIdleTarget : nullptr)
                : approachTarget;
            uint32 const pack = permitted && permittedIdleTarget
                ? bot->GetMap()->GetSpawnManager().GetGroupIdForObject(permitted->GetObjectGuid()) : 0;
            struct Nearby
            {
                Player* bot;
                Point center;
                WorldObject const& GetFocusObject() const { return *bot; }
                bool operator()(Unit* unit) const
                {
                    return unit && unit->IsCreature() && unit->IsInWorld() && unit->IsAlive()
                        && !unit->IsInCombat() && unit->IsInMap(bot) && bot->CanAttack(unit)
                        && unit->IsWithinDist3d(center.x, center.y, center.z, 45.0f)
                        && NeedsAggroClearance(unit) && !partypos::EngagedByParty(bot, unit);
                }
            };
            std::set<ObjectGuid> seen;
            auto scan = [&](Point center)
            {
                std::list<Unit*> units;
                Nearby check{bot, center};
                MaNGOS::UnitListSearcher<Nearby> searcher(units, check);
                Cell::VisitAllObjects(center.x, center.y, bot->GetMap(), searcher, 45.0f);
                for (Unit* unit : units)
                {
                    if (!seen.insert(unit->GetObjectGuid()).second) continue;
                    // Only the map's registered spawn group proves association. Each
                    // member retains its own control/protection/attack admission gate.
                    if ((unit == permitted || (pack
                        && bot->GetMap()->GetSpawnManager().GetGroupIdForObject(unit->GetObjectGuid()) == pack))
                        && PermittedIdleHostile(bot, unit)) continue;
                    // Only this stage's explicitly scheduled native pairs are
                    // intended pulls. Other idle enemies remain obstacles.
                    if (gauntletAdvance && akilzon::GauntletPermitsPull(bot, unit)
                        && PermittedIdleHostile(bot, unit)) continue;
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
                    obstacle.radius = unit->GetAttackDistance(bot) + margin;
                    Bound(obstacle);
                    obstacles.push_back(std::move(obstacle));
                }
            };
            scan(At(bot));
            if (path)
                for (size_t i = 1; i < path->size(); ++i)
                {
                    auto const& a = (*path)[i - 1]; auto const& b = (*path)[i];
                    uint32 const steps = std::max(1u, uint32(std::ceil(Distance({a.x,a.y,a.z}, {b.x,b.y,b.z}) / 20.0f)));
                    for (uint32 n = 1; n <= steps; ++n)
                    {
                        float const t = float(n) / steps;
                        scan({a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t});
                    }
                }
            return obstacles;
        }
        bool Plan(Player* bot, State& state, Point center, Movement::PointsArray& best)
        {
            if (!state.routesKnown) return false;
            State& progress = OwnState(bot);
            Point const start = At(bot);
            float bestLength = std::numeric_limits<float>::max();
            uint32 checked = 0, finders = 0, index = progress.search;
            uint32 bestRing = 0;
            for (; index < 577 && checked < 96 && finders < 16; ++index)
            {
                uint32 const ring = index == 0 ? 0 : 1 + (index - 1) / 24;
                if (!best.empty() && ring != bestRing) break;
                ++checked;
                float const radius = float(ring) * 3.0f;
                float const theta = float(index == 0 ? 0 : (index - 1) % 24) * M_PI_F / 12.0f;
                Point point{center.x + radius * std::cos(theta), center.y + radius * std::sin(theta), center.z};
                if (!partypos::TerrainOK(bot->GetMap(), center.z, point.x, point.y, point.z)
                    || !Clear(point, state.obstacles) || !partypos::SafeFromHazards(bot, point.x, point.y)) continue;
                ++finders;
                PathFinder finder(bot);
                if (!finder.calculate(point.x, point.y, point.z)
                    || !finder.IsPathExecutable() || !finder.IsPathComplete()) continue;
                auto path = finder.getPath();
                if (path.size() < 2) continue;
                path.front() = G3D::Vector3(start.x, start.y, start.z);
                Point const end{path.back().x, path.back().y, path.back().z};
                if (Distance(end, point) > 1.0f || !Clear(end, state.obstacles)
                    || !RouteSafe(bot, path, state.obstacles)) continue;
                float length = 0;
                for (size_t i = 1; i < path.size(); ++i) length += (path[i] - path[i - 1]).length();
                if (length < bestLength) { bestLength = length; bestRing = ring; best = std::move(path); }
            }
            progress.search = best.empty() && index < 577 ? index : 0;
            return !best.empty();
        }
        void Publish(Player* bot, State const& state)
        {
            auto* ai = bot->GetPlayerbotAI();
            auto& positions = ai->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get();
            positions["pull"].Set(state.anchor.x, state.anchor.y, state.anchor.z, bot->GetMapId());
        }
    }

    bool NeedsAggroClearance(Unit* unit)
    {
        if (!unit) return false;
        if (unit->GetTypeId() != TYPEID_UNIT) return true;
        Creature* creature = static_cast<Creature*>(unit);
        UnitAI* ai = creature->AI();
        return creature->IsInCombat() || !ai || ai->GetReactState() != REACT_PASSIVE
            || ai->IsMeleeEnabled() || ai->IsCombatMovement();
    }

    void Started(Player* bot, Unit* target)
    {
        if (!simscenario::IsDungeonRunBot(bot) || !target || !bot->GetGroup()
            || !PlayerbotAI::IsTank(bot) || !partypos::EngagedByParty(bot, target)) return;
        if (encounteradds::PolicyBoss(bot)) return;
        State& state = OwnState(bot);
        if (Valid(bot, state)) return;
        state = State();
        state.active = true;
        state.map = bot->GetMapId(); state.instance = bot->GetInstanceId();
        state.group = bot->GetGroup()->GetId(); state.target = target->GetObjectGuid().GetRawValue();
        state.started = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        // Old route and legacy return points must not compete with this owner.
        auto& route = dungeonroute::StateOf(bot);
        route.pullBackPending = 0; route.standOverrideUntil = 0; route.safePullPoint = false;
    }
    bool Active(Player* bot) { return Owner(bot) != nullptr; }
    bool Returning(Player* bot)
    {
        Player* owner = Owner(bot);
        return owner && OwnState(owner).returning;
    }
    bool HoldDps(Player* bot, Unit* caster)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported()
            || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot) || !bot->GetGroup()) return false;
        // Misdirection is tank threat support. Only the hunter's own attacks
        // redirect threat; a pet must still obey the carry damage hold.
        if ((!caster || caster == bot) && bot->getClass() == CLASS_HUNTER && bot->HasAura(34477))
            if (Unit* receiver = bot->getHostileRefManager().GetThreatRedirectionTarget();
                receiver && receiver->IsPlayer() && receiver->IsAlive() && receiver->IsInMap(bot)
                && PlayerbotAI::IsTank(static_cast<Player*>(receiver))
                && static_cast<Player*>(receiver)->GetGroup() == bot->GetGroup()) return false;
        bool hold = Active(bot);
        uint32 const now = WorldTimer::getMSTime();
        for (GroupReference* ref = hold ? nullptr : bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!tank || !tank->IsInWorld() || !tank->IsAlive() || tank->IsBeingTeleported()
                || !tank->IsInMap(bot) || !tank->GetPlayerbotAI() || !PlayerbotAI::IsTank(tank)) continue;
            auto const& state = dungeonroute::StateOf(tank);
            if (state.bossCarryUntil && int32(now - state.bossCarryUntil) < 0 && tank->IsInCombat())
                if (Unit* boss = tank->GetMap()->GetUnit(state.bossCarryTarget);
                    boss && boss->IsAlive() && boss->IsInCombat()) return true;
            if (state.manualPullbackSet && state.manualPullbackUntil
                && tank->GetMapId() == state.manualPullbackMap
                && tank->GetInstanceId() == state.manualPullbackInstance
                && int32(now - state.manualPullbackUntil) < 0)
            {
                hold = true;
                break;
            }
        }
        return hold;
    }
    void HoldDpsPosition(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!HoldDps(bot)) return;
        // Renew across movement and threat pauses, stopping existing casts and
        // pets as well as new attacks. Healing/support and escape remain active.
        dpsfsm::SuspendOffense(bot);
        bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Opening);
    }
    State const* Inspect(Player* bot)
    {
        Player* owner = Owner(bot);
        return owner ? &OwnState(owner) : nullptr;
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
        return target;
    }
    bool CombatPositionDiagnosticDue(Player* bot, bool consume)
    {
        uint32 const now = WorldTimer::getMSTime();
        uint32& logged = OwnState(bot).combatPositionLogged;
        if (logged && WorldTimer::getMSTimeDiff(logged, now) < 5000) return false;
        if (consume) logged = now ? now : 1;
        return true;
    }
    bool PositionSafe(Player* bot, float x, float y, float z, FailureDetails* failure)
    {
        auto fail = [&](char const* reason)
        {
            if (failure && !failure->reason)
            { failure->reason = reason; failure->probe = {x, y, z}; }
            return false;
        };
        if (!janalai::FirewallPointSafe(bot, x, y)) return fail("janalai-firewall");
        auto const bounds = kargath::OccupiedBounds(bot);
        if (bounds && !bossarena::Inside(*bounds, x, y))
            return fail("arena-endpoint");
        Player* owner = Owner(bot);
        if (owner && !AdmittedApproachTarget(bot))
        {
            if (!OwnState(owner).routesKnown) return fail("unknown-patrol");
            return Clear({x, y, z}, OwnState(owner).obstacles, failure);
        }
        return Clear({x, y, z}, LiveObstacles(bot), failure);
    }
    bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath, bool ignoreIdleAdds,
        Unit* permittedIdleTarget, FailureDetails* failure, bool* complete)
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
        if (!janalai::FirewallPointSafe(bot, x, y)) return fail("janalai-firewall");
        auto const bounds = kargath::OccupiedBounds(bot);
        if (bounds && !bossarena::Inside(*bounds, x, y)) return fail("arena-endpoint");
        Player* owner = Owner(bot);
        // A requested route must contain checked points even before this bot enters combat.
        if (!checkedPath && !janalaiActive && !gauntletAdvance && !gauntletRanged && !ignoreIdleAdds && !permittedIdleTarget && !approachTarget && !owner && !bounds && !kargath::Active(bot)
            && (!bot || !bot->IsInWorld() || !bot->IsInCombat()
                || !sPlayerbotAIConfig.combatMoveSafetyEnabled)) return true;
        PathFinder finder(bot);
        if (!finder.calculate(x, y, z)
            || !finder.IsPathExecutable())
            return fail("navmesh");
        auto path = finder.getPath();
        if (path.empty()) return fail("empty-path");
        if (!janalai::FirewallPathSafe(bot, path)) return fail("janalai-firewall-route");
        if (bounds && std::any_of(path.begin(), path.end(), [&](auto const& p) { return !bossarena::Inside(*bounds, p.x, p.y); }))
            return fail("arena-route");
        if (ignoreIdleAdds)
        {
            if (!LiveHazardRouteSafe(bot, path, failure)) return fail("hazard-route");
            if (checkedPath)
                for (auto const& point : path) checkedPath->push_back({point.x, point.y, point.z});
            if (complete) *complete = finder.IsPathComplete();
            return true;
        }
        // Cached simulation obstacles do not retain unit identity, so a targeted
        // exemption must rebuild the live set along this exact navigation path.
        State const* state = owner && !gauntletAdvance && !gauntletRanged && !permittedIdleTarget && !approachTarget ? &OwnState(owner) : nullptr;
        std::vector<Obstacle> const live = state ? std::vector<Obstacle>() : LiveObstacles(bot, &path, permittedIdleTarget);
        auto const& obstacles = state ? state->obstacles : live;
        if (state && (!state->scanned || !state->routesKnown)) return fail("unknown-patrol");
        if (!Clear({x, y, z}, obstacles, failure)) return fail("idle-endpoint");
        auto const& end = path.back();
        if (!Clear({end.x, end.y, end.z}, obstacles, failure)) return fail("idle-path-endpoint");
        if (path.size() == 1)
        {
            if (Distance(At(bot), {end.x, end.y, end.z}) > 0.5f) return fail("single-point-path");
        }
        else
        {
            path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            if (!RouteSafe(bot, path, obstacles, state != nullptr, failure)) return fail("route");
        }
        if (!state && !LiveHazardRouteSafe(bot, path, failure)) return fail("hazard-route");
        if (checkedPath)
            for (auto const& point : path) checkedPath->push_back({point.x, point.y, point.z});
        if (complete) *complete = finder.IsPathComplete();
        return true;
    }
    bool PathAllowed(Player* bot, std::vector<Point> const& points)
    {
        if (!bot || points.size() < 2) return false;
        if (!janalai::FirewallPathSafe(bot, points)) return false;
        auto const bounds = kargath::OccupiedBounds(bot);
        if (bounds && std::any_of(points.begin(), points.end(), [&](Point const& p) { return !bossarena::Inside(*bounds, p.x, p.y); }))
            return false;
        Player* owner = Owner(bot);
        Unit* const approachTarget = AdmittedApproachTarget(bot);
        if (!owner && !approachTarget && (!bot->IsInCombat() || !sPlayerbotAIConfig.combatMoveSafetyEnabled)) return true;
        Movement::PointsArray path;
        for (Point const& p : points) path.emplace_back(p.x, p.y, p.z);
        path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        State const* state = owner && !approachTarget ? &OwnState(owner) : nullptr;
        std::vector<Obstacle> const live = state ? std::vector<Obstacle>() : LiveObstacles(bot, &path);
        auto const& obstacles = state ? state->obstacles : live;
        auto const& end = path.back();
        return (!state || (state->scanned && state->routesKnown))
            && Clear({end.x, end.y, end.z}, obstacles) && RouteSafe(bot, path, obstacles, false);
    }
    bool PlayerPullbackPathAllowed(Player* bot, std::vector<Point> const& points)
    {
        if (!bot || points.size() < 2) return false;
        if (!janalai::FirewallPathSafe(bot, points)) return false;
        // An explicit player return admits idle packs, like combat pull/push.
        // Its caller supplies the complete native navmesh route.
        auto const bounds = kargath::OccupiedBounds(bot);
        if (bounds && std::any_of(points.begin(), points.end(), [&](Point const& p)
            { return !bossarena::Inside(*bounds, p.x, p.y); })) return false;
        Movement::PointsArray path;
        for (Point const& point : points) path.emplace_back(point.x, point.y, point.z);
        path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        return LiveHazardRouteSafe(bot, path);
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
        motion.Clear(false, true);
        motion.MoveIdle();
        tank->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);

        Movement::MoveSplineInit movement(*tank);
        movement.MovebyPath(path, origin, complete);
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
            movement.SetFacing(facing.orientation);
            movement.SetWalk(false);
            movement.SetVelocity(tank->GetSpeed(facing.backward ? MOVE_RUN_BACK : MOVE_RUN));
        }
        else if (enemy)
        {
            movement.SetFacing(enemy);
            movement.SetWalk(true);
            movement.SetVelocity(tank->GetSpeed(MOVE_RUN_BACK));
        }
        if (!movement.Launch()) return false;
        motion.AdoptBotSpline();
        return true;
    }

    static bool HoldControlCast(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return false;
        Spell* cast = partycontrol::ActiveCast(bot);
        if (!cast || !partycontrol::IsLongControl(cast->m_spellInfo)) return false;
        Unit* target = cast->m_targets.getUnitTarget();
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && bot->CanAttack(target)
            && bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Pullback);
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!simscenario::IsDungeonRunBot(bot) || bot->IsBeingTeleported()) return false;
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Pullback);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        State& own = OwnState(bot);
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        auto releaseOwn = [&]()
        {
            if (own.spline && own.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Pullback))
            {
                ai->StopMoving();
                bot->GetMotionMaster()->Clear(false);
            }
            own = State();
        };
        if (own.active && !Valid(bot, own)) releaseOwn();
        Player* owner = Owner(bot);
        // [2026-11-17 站长口径] 两次"拉回"之间至少隔 `pullback_cooldown`(10s)：
        //   原来只要状态还成立就每秒重新规划一次，撤退点每次差半个像素 ⇒ 坦克在两点间来回跑。
        static std::mutex cooldownMutex;
        static std::map<uint32, uint32> s_lastPullback;
        if (!owner && bot->IsInCombat() && PlayerbotAI::IsTank(bot) && bot->GetGroup())
        {
            Unit* victim = bot->GetVictim();
            if (victim && victim->GetTypeId() == TYPEID_UNIT && victim->IsInCombat()
                && EngagedByParty(bot, static_cast<Creature*>(victim))
                // [2026-11-17 站长口径] **已经贴脸开打就不再"拉回安全点"**：
                //   拉回是为了"别把怪拉到别的怪仇恨圈里"，属于接战前的事；
                //   进了近战还在拉回，等于和追击/接战抢同一只 bot 的移动权。
                && !bot->CanReachWithMeleeAttack(victim)
                // [2026-11-17 站长口径] **有人在 OT 时不拉回**：仇恨不在我身上（目标当前打的是别人），
                //   我撤退只会和 OT 抢位、把 BOSS 在两人之间带得来回跑。拉回只对"我拉住的怪"有意义。
                && victim->GetVictim() == bot)
            {
                bool cooling = false;
                {
                    std::lock_guard<std::mutex> lock(cooldownMutex);
                    auto it = s_lastPullback.find(bot->GetGUIDLow());
                    cooling = it != s_lastPullback.end()
                        && WorldTimer::getMSTimeDiff(it->second, now) < 10000;
                }
                if (!cooling)
                {
                    Started(bot, victim);
                    owner = Owner(bot);
                }
            }
        }
        if (!owner) { releaseOwn(); return false; }
        // Preserve ordinary follow/chase until this executor actually owns
        // an escape. Safe positions return below without disrupting approach.
        State& state = OwnState(owner);
        if (bot == owner && (!state.scanned || WorldTimer::getMSTimeDiff(state.scanned, now) >= 1000))
            Collect(owner, state, now);
        if (!state.scanned && bot != owner) return false;
        bool const safeHere = state.routesKnown && Clear(At(bot), state.obstacles);
        if (bot == owner && safeHere)
        {
            if (own.spline && own.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Pullback))
                ai->StopMoving();
            own.spline = 0;
            if (state.returning)
            {
                sLog.outError("[PULLBACK30] bot=%s phase=arrived clearance=%.1f", bot->GetName(), CLEARANCE);
                // [2026-11-17] 记一次"刚拉回到位"：冷却期内不再重规划，避免两点间来回跑。
                std::lock_guard<std::mutex> lock(cooldownMutex);
                s_lastPullback[bot->GetGUIDLow()] = now;
            }
            state.returning = false;
            state.anchor = At(bot); state.anchorSet = true;
            Publish(bot, state);
            return false;
        }
        if (bot != owner && safeHere && !state.returning) return false;
        // A native-started long control may finish along the return route.
        // Damage casts and the tank never suspend the retreat this way.
        if (bot != owner && HoldControlCast(ai)) return true;
        if (!ai->CanMove() || bot->IsStunned()) return false;
        // Keep an owned, still-safe spline. Never restart it every AI update.
        if (own.spline && !bot->movespline->Finalized() && own.spline == bot->movespline->GetId())
        {
            if (own.checked == state.scanned) return true;
            own.checked = state.scanned;
            auto const& original = own.escapePath;
            Movement::PointsArray remaining;
            size_t segment = 0;
            float nearest = std::numeric_limits<float>::max();
            for (size_t i = 1; i < original.size(); ++i)
            {
                float const d = SegmentDistance(At(bot),
                    {original[i - 1].x, original[i - 1].y, original[i - 1].z},
                    {original[i].x, original[i].y, original[i].z});
                if (d < nearest) { nearest = d; segment = i; }
            }
            remaining.push_back(G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
            for (size_t i = segment; i < original.size(); ++i)
                remaining.push_back(G3D::Vector3(original[i].x, original[i].y, original[i].z));
            if (state.routesKnown && remaining.size() >= 2)
            {
                auto const& end = remaining.back();
                if (Clear({end.x, end.y, end.z}, state.obstacles) && RouteSafe(bot, remaining, state.obstacles))
                    return true;
            }
            ai->StopMoving();
            own.spline = 0;
        }
        if (own.planned && WorldTimer::getMSTimeDiff(own.planned, now) < 1000) return false;
        own.planned = now;
        Movement::PointsArray path;
        Point const center = bot == owner || !state.anchorSet ? At(bot) : state.anchor;
        if (!Plan(bot, state, center, path))
        {
            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Pullback);
            if (!own.logged || WorldTimer::getMSTimeDiff(own.logged, now) >= 5000)
            {
                own.logged = now;
                sLog.outError("[PULLBACK30] bot=%s map=%u inst=%u phase=no-safe-route threats=%u clearance=%.1f",
                    bot->GetName(), bot->GetMapId(), bot->GetInstanceId(), uint32(state.obstacles.size()), CLEARANCE);
            }
            return false;
        }
        Point const end{path.back().x, path.back().y, path.back().z};
        bot->InterruptNonMeleeSpells(false);
        own.escapePath.clear();
        for (auto const& point : path) own.escapePath.push_back({point.x, point.y, point.z});
        if (bot == owner)
        {
            if (!MoveFacingEnemy(bot, own.escapePath, ai->GetUnit(ObjectGuid(state.target)), false,
                Movement::PathOrigin::Navmesh, true))
                return false;
        }
        else
            bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        if (bot->movespline->Finalized() || !bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Pullback)) return false;
        if (bot == owner)
        {
            state.returning = true; state.anchorSet = true; state.anchor = end;
            Publish(bot, state);
        }
        own.spline = bot->movespline->GetId();
        own.checked = state.scanned;
        sLog.outError("[PULLBACK30] bot=%s map=%u inst=%u phase=move target=(%.2f,%.2f,%.2f) threats=%u clearance=%.1f",
            bot->GetName(), bot->GetMapId(), bot->GetInstanceId(), end.x, end.y, end.z,
            uint32(state.obstacles.size()), CLEARANCE);
        return true;
    }
} }
