#include "playerbot/playerbot.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/PartyControl.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/EscapePathSafety.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/KargathArena.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/TankCarryPolicy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Movement/MoveSpline.h"
#include "playerbot/BotMovementPrimitives.h"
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



        Point At(Unit* unit) { return {unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()}; }
        float Distance(Point a, Point b) { return SegmentDistance(a, b, b); }
        float ObstacleDistance(Point p, Obstacle const& obstacle)
        {
            float best = Distance(p, obstacle.points.front());
            for (size_t i = 1; i < obstacle.points.size(); ++i)
                best = std::min(best, SegmentDistance(p, obstacle.points[i - 1], obstacle.points[i]));
            return best;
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
        bool hold = false;
        uint32 const now = WorldTimer::getMSTime();
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!tank || !tank->IsInWorld() || !tank->IsAlive() || tank->IsBeingTeleported()
                || !tank->IsInMap(bot) || !tank->GetPlayerbotAI() || !PlayerbotAI::IsTank(tank)) continue;
            auto const& state = ai::combatmovement::StateOf(tank);
            if (state.bossCarryUntil && int32(now - state.bossCarryUntil) < 0 && tank->IsInCombat())
                if (Unit* boss = tank->GetMap()->GetUnit(state.bossCarryTarget);
                    boss && boss->IsAlive() && boss->IsInCombat()
                    && ai::spread::BossDamagePending(
                        {boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ()}, state.bossCarryCenter)) return true;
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
        uint32& logged = ai::combatmovement::StateOf(bot).combatPositionLogged;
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
        // A requested route must contain checked points even before this bot enters combat.
        if (!checkedPath && !janalaiActive && !gauntletAdvance && !gauntletRanged && !ignoreIdleAdds && !permittedIdleTarget && !approachTarget && !bounds && !kargath::Active(bot)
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
        std::vector<Obstacle> const obstacles = LiveObstacles(bot, &path, permittedIdleTarget);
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
            if (!RouteSafe(bot, path, obstacles, false, failure)) return fail("route");
        }
        if (!LiveHazardRouteSafe(bot, path, failure)) return fail("hazard-route");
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
        Unit* const approachTarget = AdmittedApproachTarget(bot);
        if (!approachTarget && (!bot->IsInCombat() || !sPlayerbotAIConfig.combatMoveSafetyEnabled)) return true;
        Movement::PointsArray path;
        for (Point const& p : points) path.emplace_back(p.x, p.y, p.z);
        path.front() = G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        std::vector<Obstacle> const obstacles = LiveObstacles(bot, &path);
        auto const& end = path.back();
        return Clear({end.x, end.y, end.z}, obstacles) && RouteSafe(bot, path, obstacles, false);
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
            options.backpedal = facing.backward;
        }
        else if (enemy)
        {
            options.face = enemy;
            options.backpedal = true;
        }
        // Straight legs use the player direction protocol (observers see strafe and
        // backpedal); a bent carry keeps the complete monster spline.
        options.playerMovement = points.size() == 2;
        return botmove::ExecutePath(tank, path, options);
    }




} }
