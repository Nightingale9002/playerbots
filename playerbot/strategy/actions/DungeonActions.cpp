#include "DungeonActions.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ServerFacade.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"
#include "Movement/BotGroundMovement.h"
#include "Movement/MoveSpline.h"
#include "MotionGenerators/PathFinder.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "AI/BaseAI/CreatureAI.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <map>
#include <mutex>
#include <limits>
#include <algorithm>
#include <cmath>

using namespace ai;

namespace
{
    bool EscapePointBlocked(Player* bot, hazard::Hazard const& zone, float x, float y, float z)
    {
        // Idle circles only shortlist observers. Match route admission at the
        // candidate's actual height, including reaction, hostility and LOS.
        if (zone.kind == hazard::HazardKind::IdleMobCircle)
            return botmove::RouteHazardBlocks(bot, zone, x, y, z);
        return hazard::HazardBlocks(bot, zone, x, y, z);
    }

    uint32 PendingExplosionRemaining(Player* bot, HazardPosition const& hazard)
    {
        return bot && hazard.first.getMapId() == bot->GetMapId()
            ? hazard::WarningRemaining(bot, hazard.info) : 0;
    }

    float EscapeTravelTime(Player* bot, float length)
    {
        float const speed = bot->GetSpeed(MOVE_RUN);
        if (!std::isfinite(length) || length < 0.0f || !std::isfinite(speed) || speed <= 0.0f)
            return std::numeric_limits<float>::infinity();
        return length * 1000.0f / speed;
    }

    bool EscapeBeforeExplosion(Player* bot, HazardPosition const& hazard, float length)
    {
        uint32 const remaining = PendingExplosionRemaining(bot, hazard);
        return remaining && EscapeTravelTime(bot, length) <= float(remaining);
    }


    bool EscapeDestinationSafe(Player* bot, Movement::PointsArray const& path,
        std::list<HazardPosition> const& hazards, std::map<std::string, std::pair<uint32, std::string>>* failures = nullptr,
        bool* finishCast = nullptr)
    {
        float length = 0.0f;
        for (size_t i = 1; i < path.size(); ++i)
            length += (path[i] - path[i - 1]).length();
        auto reject = [&](char const* reason, HazardPosition const* hazard = nullptr, uint32 remaining = 0)
        {
            if (failures)
            {
                auto& failure = (*failures)[reason];
                ++failure.first;
                if (failure.second.empty())
                    failure.second = "spell=" + std::to_string(hazard ? hazard->info.spell : 0)
                        + " sourceLow=" + std::to_string(hazard ? hazard->info.source.GetCounter() : 0)
                        + " remaining=" + std::to_string(remaining) + " length=" + std::to_string(length)
                        + " eta=" + std::to_string(EscapeTravelTime(bot, length));
            }
            return false;
        };
        if (path.size() < 2 || !std::isfinite(length)) return reject("points");
        std::vector<hazard::Hazard> obstacles;
        for (auto const& value : hazards)
            if (value.first.getMapId() == bot->GetMapId()) obstacles.push_back(value.info);
        if (!botmove::HazardPathSafe(bot, obstacles, path)) return reject("hazard-route");
        auto const& start = path.front();
        auto const& end = path.back();
        uint32 earliest = std::numeric_limits<uint32>::max();
        for (HazardPosition const& hazard : hazards)
        {
            if (hazard.first.getMapId() != bot->GetMapId() || !hazard::Dodges(bot, hazard.info)) continue;
            uint32 const remaining = PendingExplosionRemaining(bot, hazard);
            if (EscapePointBlocked(bot, hazard.info, end.x, end.y, end.z))
                return reject("endpoint-hazard", &hazard, remaining);
            // The route must leave current hazards without crossing another;
            // the live warning clock additionally limits its travel time.
            if (!hazard::HazardBlocks(bot, hazard.info, start.x, start.y, start.z)) continue;
            if (remaining && !EscapeBeforeExplosion(bot, hazard, length))
                return reject("deadline", &hazard, remaining);
            // Zero means active or unknown. Either vetoes waiting, even
            // when a second overlapping warning still has plenty of time.
            earliest = std::min(earliest, remaining);
        }
        if (finishCast && earliest && earliest != std::numeric_limits<uint32>::max()
            && bot->movespline->Finalized() && !bot->IsMoving())
        {
            // Leave one second for the next AI update and replanning. The
            // caller rechecks the live clocks and full path on every tick.
            Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && cast->getState() == SPELL_STATE_CASTING && cast->GetCastedTime()
                && cast->GetCastedTime() + EscapeTravelTime(bot, length) + 1000.f < float(earliest))
                *finishCast = true;
        }
        return true;
    }

    Movement::PointsArray RemainingEscapePath(Player* bot)
    {
        Movement::PointsArray path;
        path.emplace_back(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        auto const& spline = bot->movespline->_Spline();
        for (int32 i = bot->movespline->GetRawPathIndex() + 1; i <= spline.last(); ++i)
            path.push_back(spline.getPoint(i));
        return path;
    }

    bool TakeGroundEscapeProbe(Player* bot)
    {
        Group const* group = bot->GetGroup();
        if (!group) return movementplanning::Frame::Allowed();
        uint32 const now = WorldTimer::tickTime();
        auto& store = encounterstate::SharedStore<botmove::HazardEscapeBudget>();
        auto budget = store.Get({reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), group->GetId()}, now);
        return budget->Take(bot->GetGUIDLow(), now);
    }

    bool UsesNativeGroundEscape(Player* bot, hazard::Hazard const& zone, Unit* wallBoss)
    {
        return !wallBoss && Movement::GroundBotMaySettle(*bot) && !nightbane::MainTank(bot)
            && botmove::IsGroundObstacle(bot, zone);
    }

    std::list<HazardPosition> GroundEscapeHazards(PlayerbotAI* ai)
    {
        auto hazards = ::AiValueOr<std::list<HazardPosition>>(ai->GetAiObjectContext(), "hazards");
        if (nightbane::SoaksCharredEarth(ai->GetBot()))
            hazards.remove_if([](HazardPosition const& zone)
            {
                return zone.info.kind == hazard::HazardKind::GroundAoe && zone.info.spell == 30129;
            });
        return hazards;
    }

    bool HazardCoversPoint(Player* bot, HazardPosition const& zone, WorldPosition const& point)
    {
        return zone.first.getMapId() == point.getMapId()
            && EscapePointBlocked(bot, zone.info, point.getX(), point.getY(), point.getZ());
    }

}

void MoveAwayFromHazard::StopObsoleteAuraEscape()
{
    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
    if (lastMove.hazardEscapeAuraSource.IsEmpty())
        return;

    if (!bot->movespline->Finalized() && lastMove.hazardEscapeSpline == bot->movespline->GetId())
    {
        hazard::Hazard aura;
        aura.kind = lastMove.hazardEscapeKind;
        aura.source = lastMove.hazardEscapeAuraSource;
        aura.spell = lastMove.hazardEscapeAuraSpell;
        if (hazard::Dodges(bot, aura))
            return;
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Escape);
        if (!bot->movespline->Finalized() && lastMove.hazardEscapeSpline == bot->movespline->GetId())
            return;
    }
    lastMove.hazardEscapeAuraSource.Clear();
    lastMove.hazardEscapeAuraSpell = 0;
}

// A stationary caster never asks for a new path. Sample nearby patrols
// independently of route requests, before the normal cast/attack wait.
bool MoveAwayFromHazard::AvoidPatrol(uint32& lastScan)
{
    if (!sPlayerbotAIConfig.combatMoveSafetyEnabled || !Movement::GroundBotMaySettle(*bot)
        || !bot->GetMap()->IsDungeon() || ai->IsJumping()) return false;
    auto& motion = *bot->GetMotionMaster();
    bool const escaping = !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::Escape);
    uint32 const now = WorldTimer::getMSTime();
    if (lastScan && WorldTimer::getMSTimeDiff(lastScan, now) < 250)
        return escaping && combatmovement::StateOf(bot).escapeHazards.spline == bot->movespline->GetId();
    lastScan = now;

    std::vector<hazard::Hazard> zones;
    pullback::AppendRouteObstacles(bot, nullptr, zones);
    if (zones.empty()) return false;
    bool const meleeEscape = !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::MeleeEscape);
    if (escaping || meleeEscape)
    {
        auto remaining = RemainingEscapePath(bot);
        remaining.front() = bot->movespline->ComputePosition();
        if (!botmove::HazardPathSafe(bot, zones, remaining))
            motion.StopOwnedBotMovement(escaping ? MovementOwner::Escape : MovementOwner::MeleeEscape);
    }

    auto const feet = bot->movespline->Finalized()
        ? G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())
        : G3D::Vector3(bot->movespline->ComputePosition());
    bool incoming = false;
    bool local = true;
    for (auto const& zone : zones)
    {
        if (!hazard::HazardBlocks(bot, zone, feet.x, feet.y, feet.z)) continue;
        G3D::Vector3 const offset = feet - G3D::Vector3(zone.x, zone.y, zone.z);
        if (offset.squaredLength() > zone.radius * zone.radius) continue;
        Creature* mob = bot->GetMap()->GetCreature(zone.source);
        if (!mob || mob->movespline->Finalized()
            || !botmove::RouteHazardBlocks(bot, zone, feet.x, feet.y, feet.z)) continue;
        incoming = true;
        // Local candidates reach at most one second of running distance.
        if (std::hypot(offset.x, offset.y) + bot->GetSpeed(MOVE_RUN) <= zone.radius) local = false;
    }
    if (!incoming) return false;
    if (!bot->movespline->Finalized()) bot->UpdateSplinePosition();
    for (auto const& value : GroundEscapeHazards(ai))
        if (value.first.getMapId() == bot->GetMapId()) zones.push_back(value.info);
    auto const result = botmove::EscapeFromHazards(bot, zones, {}, {local, 4});
    return result == botmove::HazardEscape::Moving || result == botmove::HazardEscape::Deferred;
}

bool MoveAwayFromHazard::Execute(Event& event)
{
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Escape);
    if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
    // Ordinary splines publish the unit position every 400ms. Safety checks
    // must start at the spline's current progress, otherwise the remaining
    // route keeps travelled distance while the explosion deadline decreases.
    if (!bot->GetTransport() && !bot->movespline->Finalized())
        bot->UpdateSplinePosition();
    auto hazards = GroundEscapeHazards(ai);
    WorldPosition const feet(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());

    // Get the closest hazard to move away from
    const HazardPosition* closestHazard = nullptr;
    float closestHazardDistance = 9999.0f;
    for (const HazardPosition& hazard : hazards)
    {
        if (!HazardCoversPoint(bot, hazard, feet))
            continue;
        const WorldPosition& hazardPosition = hazard.first;
        const float distance = partypos::Dist2d(bot->GetPositionX(), bot->GetPositionY(), hazardPosition.getX(), hazardPosition.getY());
        if (distance < closestHazardDistance)
        {
            closestHazardDistance = distance;
            closestHazard = &hazard;
        }
    }

    if (closestHazard)
    {
        botmove::IdleSight sight(bot);
        // Keep the actual damaging effect as the escape origin. Idle packs
        // constrain candidate endpoints and the full route, including retries.
        std::vector<hazard::Hazard> idle;
        pullback::AppendRouteObstacles(bot, nullptr, idle);
        for (auto const& zone : idle)
            hazards.push_back({WorldPosition(bot->GetMapId(), zone.x, zone.y, zone.z), zone.radius, zone});
        // The narrow terrace can be split by fire. Prefer an exit on the
        // tank's side, using the shared candidate search and native movement.
        if (Player* tank=nightbane::MainTank(bot); tank && tank!=bot)
        {
            std::vector<hazard::Hazard> obstacles;
            for (auto const& value:hazards)
                if (value.first.getMapId()==bot->GetMapId()) obstacles.push_back(value.info);
            G3D::Vector3 const towards(tank->GetPositionX(),tank->GetPositionY(),tank->GetPositionZ());
            auto const escape=botmove::EscapeFromHazards(bot,obstacles,{}, {false,0,&towards});
            return escape==botmove::HazardEscape::Moving || escape==botmove::HazardEscape::Deferred;
        }
        // A moving vortex is not a static circle to route around. Reuse the
        // bounded public escape planner instead of running a visibility graph
        // for every point on every legacy search ring.
        bool const movingVortex = std::any_of(hazards.begin(), hazards.end(), [](HazardPosition const& value)
        {
            return value.info.kind == hazard::HazardKind::SelfAuraAoe && value.info.spell == 43120;
        });
        if (movingVortex)
        {
            std::vector<hazard::Hazard> obstacles;
            for (auto const& value : hazards)
                if (value.first.getMapId() == bot->GetMapId()) obstacles.push_back(value.info);
            // There may be less than half a second between landing and the
            // next pulse. Give the fresh hit a bounded local probe on this
            // update, without waiting for the normal formation cadence.
            if (Group* group = bot->GetGroup(); group && zuljin::RecentWindHit(bot))
            {
                auto budget = encounterstate::SharedStore<botmove::HazardEscapeBudget>().Get(
                    {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), group->GetId()},
                    WorldTimer::tickTime());
                auto const escape = botmove::EscapeFromHazards(bot, obstacles, *budget, {}, {true, 1});
                if (sPlayerbotAIConfig.simMode && PlayerbotAI::PullAdmissionTraceEnabled())
                    sLog.outString("[ZULJIN-WIND-ESCAPE] ms=%u inst=%u guid=%u distance=%.2f result=%s",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), closestHazardDistance,
                        escape == botmove::HazardEscape::Moving ? "moving" :
                        escape == botmove::HazardEscape::Deferred ? "deferred" :
                        escape == botmove::HazardEscape::Blocked ? "blocked" : "clear");
                return escape == botmove::HazardEscape::Moving || escape == botmove::HazardEscape::Deferred;
            }
            auto const escape = botmove::EscapeFromHazards(bot, obstacles, {}, {true, 4});
            return escape == botmove::HazardEscape::Moving || escape == botmove::HazardEscape::Deferred;
        }
        // HazardBlocks already includes predicted moving hazards. A current
        // circle-distance check here would suppress their advance warning.
        const float hazardRadius = hazard::Reach(closestHazard->info);
        if (hazard::HazardBlocks(bot, closestHazard->info, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()))
        {
            // [BOT-METRICS 2026-10-17] 记一次"被地面技覆盖"（= 需要躲），用于量化躲地板能力。
            sPlayerbotAIConfig.logEvent(ai, "bm_dodge", std::to_string((int)closestHazardDistance));

            const WorldPosition origin(bot);
            constexpr float escapeStep = 0.75f;
            float maxEscapeDistance = 0.0f;
            for (HazardPosition const& hazard : hazards)
            {
                if (hazard.first.getMapId() != bot->GetMapId() || !hazard::Dodges(bot, hazard.info))
                    continue;
                float const reach = hazard::Reach(hazard.info);
                float const centerDistance = partypos::Dist2d(origin.getX(), origin.getY(),
                    hazard.info.x, hazard.info.y);
                if (!std::isfinite(reach) || reach <= 0.0f || !std::isfinite(centerDistance))
                    continue;
                maxEscapeDistance = std::max(maxEscapeDistance, centerDistance + reach);
            }
            // The bound is an outer search extent, not another safety margin.
            // The extra ring makes the extent strictly greater than every
            // current circle's outer edge; each candidate still goes through
            // IsHazardNearby()/EscapeDestinationSafe() unchanged.
            maxEscapeDistance = (std::floor(maxEscapeDistance / escapeStep) + 1.0f) * escapeStep;
            bool const traceEscape = sPlayerbotAIConfig.simMode && PlayerbotAI::PullAdmissionTraceEnabled();
            std::map<std::string, std::pair<uint32, std::string>> pathFailures;
            enum EscapeGate
            {
                Terrain, Wall, EndHazard, NavCalc, NavType,
                PathSize, PathEnd, Destination, FsmCastMove, CanMove, Transport, MovePath, GateCount
            };
            uint32 passed[GateCount] = {}, rejected[GateCount] = {};
            uint32 candidates = 0, splineBefore = 0, splineAfter = 0;
            char const* failureStage = "no-candidate";
            auto gate = [&](EscapeGate stage, bool accepted)
            {
                if (traceEscape) ++(accepted ? passed[stage] : rejected[stage]);
                return accepted;
            };
            auto traceFailure = [&]()
            {
                if (!traceEscape) return;
                uint32 const now = WorldTimer::getMSTime();
                static std::mutex traceMutex;
                static std::map<uint32, uint32> lastTrace;
                {
                    std::lock_guard<std::mutex> lock(traceMutex);
                    auto previous = lastTrace.emplace(bot->GetGUIDLow(), now);
                    if (!previous.second)
                    {
                        if (WorldTimer::getMSTimeDiff(previous.first->second, now) < 1000) return;
                        previous.first->second = now;
                    }
                }
                sLog.outError("[ESCAPE-FAIL] tick=%u guid=%u map=%u inst=%u stage=%s pos=%.3f,%.3f,%.3f motion=%u requestedOwner=%u activeOwner=unavailable nearest=" UI64FMTD " nearestDistance=%.3f radius=%.3f maxrange=%.3f hazards=%u candidates=%u splineBefore=%u splineAfter=%u finalized=%u terrain=%u/%u wall=%u/%u endhazard=%u/%u navcalc=%u/%u navtype=%u/%u pathsize=%u/%u pathend=%u/%u destination=%u/%u fsmcastmove=%u/%u canmove=%u/%u transport=%u/%u movepath=%u/%u counts=pass/fail",
                    now, bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), failureStage,
                    origin.getX(), origin.getY(), origin.getZ(), uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()),
                    uint32(MovementOwner::Escape), closestHazard->info.source.GetRawValue(), closestHazardDistance,
                    hazardRadius, maxEscapeDistance, uint32(hazards.size()), candidates, splineBefore, splineAfter,
                    uint32(bot->movespline->Finalized()), passed[Terrain], rejected[Terrain], passed[Wall], rejected[Wall],
                    passed[EndHazard], rejected[EndHazard],
                    passed[NavCalc], rejected[NavCalc], passed[NavType], rejected[NavType],
                    passed[PathSize], rejected[PathSize], passed[PathEnd], rejected[PathEnd], passed[Destination], rejected[Destination],
                    passed[FsmCastMove], rejected[FsmCastMove],
                    passed[CanMove], rejected[CanMove], passed[Transport], rejected[Transport], passed[MovePath], rejected[MovePath]);
                uint32 index = 0;
                for (auto const& failure : pathFailures)
                    sLog.outError("[ESCAPE-PATH-FAIL] tick=%u guid=%u reason=%s rejected=%u sample={%s}",
                        now, bot->GetGUIDLow(), failure.first.c_str(), failure.second.first, failure.second.second.c_str());
                for (HazardPosition const& value : hazards)
                    sLog.outError("[ESCAPE-HAZARD] tick=%u guid=%u index=%u source=" UI64FMTD " sourceLow=%u spell=%u kind=%u map=%u center=%.3f,%.3f,%.3f radius=%.3f reach=%.3f blocks=%u explosionRemaining=%u",
                        now, bot->GetGUIDLow(), index++, value.info.source.GetRawValue(), value.info.source.GetCounter(),
                        value.info.spell, uint32(value.info.kind), value.first.getMapId(),
                        value.first.getX(), value.first.getY(), value.first.getZ(), value.second, hazard::Reach(value.info),
                        uint32(EscapePointBlocked(bot, value.info, origin.getX(), origin.getY(), origin.getZ())),
                        PendingExplosionRemaining(bot, value));
            };
            // A learned frontal attack and a nearby floor hazard share one exit.
            // Only approach the melee DPS's own target, never an unrelated cleaver.
            using Kind = hazard::HazardKind;
            Kind const kind = closestHazard->info.kind;
            Unit* rearTarget = nullptr;
            if ((kind == Kind::FrontCone || kind == Kind::SelfAuraAoe || kind == Kind::GroundAoe)
                && hazard::RoleMask(bot) == hazard::DODGE_MELEE)
            {
                Unit* target = bot->GetVictim();
                auto const& motion = *bot->GetMotionMaster();
                if (!target && motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && motion.GetCurrent())
                    target = motion.GetCurrent()->GetCurrentTarget();
                if (!target) target = ai->GetUnit(::AiValueOr<ObjectGuid>(ai->GetAiObjectContext(), "current target"));
                hazard::Hazard front;
                if (target && hazard::FrontConeHazard(bot, target, front) && front.spell
                    && (kind == Kind::FrontCone ? front.source == closestHazard->info.source
                        : bot->CanReachWithMeleeAttack(target) || hazard::HazardBlocks(bot, front,
                            origin.getX(), origin.getY(), origin.getZ())))
                    rearTarget = target;
            }
            float const meleeReach = rearTarget ? bot->GetCombinedCombatReach(rearTarget, true) : 0.0f;
            auto rearInReach = [&](G3D::Vector3 const& point)
            {
                return partypos::IsBehindTarget(rearTarget, point.x, point.y)
                    && rearTarget->GetDistance(point.x, point.y, point.z, DIST_CALC_NONE) <= meleeReach
                    && partypos::SlotHasLosTo(rearTarget, bot->GetMap(), point.x, point.y, point.z);
            };
            LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
            auto& nextDirection = combatmovement::StateOf(bot).escapeHazards.searchCursor;
            bool const currentEscape = !bot->GetTransport() && !bot->movespline->Finalized()
                && lastMove.hazardEscapeSpline == bot->movespline->GetId();
            if (currentEscape)
            {
                std::map<std::string, std::pair<uint32, std::string>> oldPathFailures;
                auto const remaining = RemainingEscapePath(bot);
                if (EscapeDestinationSafe(bot, remaining, hazards, traceEscape ? &oldPathFailures : nullptr))
                    return true;
                if (traceEscape)
                    for (auto const& failure : oldPathFailures)
                        sLog.outError("[ESCAPE-REPLAN] tick=%u guid=%u spline=%u rawindex=%d pos=%.3f,%.3f,%.3f reason=%s sample={%s}",
                            WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->movespline->GetId(),
                            bot->movespline->GetRawPathIndex(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                            failure.first.c_str(), failure.second.second.c_str());
                // Do not keep running into an idle pack while waiting for a new exit.
                if (!idle.empty() && !botmove::HazardPathSafe(bot, idle, remaining))
                    bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Escape);
            }
            else
            {
                if (lastMove.hazardEscapeSpline) nextDirection = 0;
                lastMove.hazardEscapeSpline = 0;
                lastMove.hazardEscapeAuraSource.Clear();
                lastMove.hazardEscapeAuraSpell = 0;
                // A chase already heading to a safe flank must not be reversed
                // simply because it was started by a different movement owner.
                if (rearTarget && !bot->GetTransport() && !bot->movespline->Finalized())
                {
                    auto const remaining = RemainingEscapePath(bot);
                    if (remaining.size() >= 2 && rearInReach(remaining.back())
                        && EscapeDestinationSafe(bot, remaining, hazards))
                        return true;
                }
            }

            // The hall is narrower than Malacrass's Consecration plus
            // clearance. From the closed end, the only exit may initially
            // approach the centre. Omit only that covering circle from the
            // detour search. EscapeDestinationSafe still sees the full list
            // and validates the hall, the other hazards and the endpoint.
            bool const exitConsecration = closestHazard->info.spell == 43429
                && closestHazard->info.kind == hazard::HazardKind::GroundAoe
                && malacrass::HallActive(bot);
            std::vector<hazard::Hazard> obstacles;
            for (auto const& value : hazards)
                if (value.first.getMapId() == bot->GetMapId() && (!exitConsecration || &value != closestHazard))
                    obstacles.push_back(value.info);
            // Each destination must be safe. Rejected points advance to another angle.
            auto escape = [&](Unit* wallBoss)
            {
                constexpr float escapeThreshold = 1.5f;
                constexpr uint8 escapeDirections = 24;
                float const initialAngle = closestHazard->first.getAngleTo(origin);
                float const distance = hazardRadius + escapeThreshold;
                bool const nativeGround = UsesNativeGroundEscape(bot, closestHazard->info, wallBoss);
                bool const hall = nativeGround && malacrass::HallActive(bot);
                auto const room = ai::pullback::MovementRoom(bot);
                // Group escapes use the short shared budget window so they can
                // make progress between ordinary movement planning frames.
                if (!hall && (nativeGround ? !TakeGroundEscapeProbe(bot) : !movementplanning::Frame::Allowed())) return true;
                uint32 const first = nativeGround ? nextDirection % escapeDirections : 0;
                bool probed = false;
                // Try the nearest safe rear flank first. If fire cuts it off,
                // exit the cone sideways at the current range before trying
                // the ordinary radial escape. Bound extra navigation probes.
                // Native floor escapes probe once per frame. A failed rear
                // probe must advance to the normal cursor on the next frame.
                uint32 const rearCount = rearTarget && (!nativeGround || !first) ? escapeDirections : 0;
                uint32 const sideCount = rearTarget && kind == Kind::FrontCone ? escapeDirections : 0;
                uint32 const radialStart = rearCount + sideCount;
                WorldPosition const center = rearTarget ? WorldPosition(rearTarget) : closestHazard->first;
                float const fromTarget = rearTarget ? center.getAngleTo(origin) : initialAngle;
                unsigned probes = 0;
                for (uint32 offset = 0; offset < radialStart + escapeDirections && !probed; ++offset)
                {
                    bool const rear = offset < rearCount;
                    bool const flank = offset < radialStart;
                    if (flank && probes >= (rear ? 2u : 4u)) continue;
                    if (traceEscape) ++candidates;
                    uint32 const i = ((flank ? 0 : first) + offset) % escapeDirections;
                    // Try the shortest turns first: 0, +1, -1, ..., +12.
                    float const direction = (flank || hall) ? float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) : float(i);
                    float const angle = (flank ? fromTarget : initialAngle) + direction * float(2 * M_PI / escapeDirections);
                    float const radius = rear ? meleeReach * 0.8f
                        : flank ? std::max(meleeReach, closestHazardDistance) : distance;
                    WorldPosition point = (flank ? center : closestHazard->first)
                        + WorldPosition(0, radius * cos(angle), radius * sin(angle), 0.0f);
                    if (rear && !partypos::IsBehindTarget(rearTarget, point.getX(), point.getY())) continue;
                    if (flank && !rear && partypos::ReachedPoint2d(bot, point.getX(), point.getY(), 0.5f)) continue;
                    if (!room.Allows(point.getX(), point.getY())) continue;
                    float ground;
                    bool const onFloor = partypos::TerrainOK(bot->GetMap(), origin.getZ(), point.getX(), point.getY(), ground);
                    if (onFloor) point.setZ(ground);

                    // Exit the current floor hazard without entering another one.
                    if (gate(Terrain, onFloor)
                        && gate(Wall, !wallBoss || partypos::WallBehind(wallBoss, point.getX(), point.getY(), point.getZ()))
                        && gate(EndHazard, !IsHazardNearby(point, hazards))
                        && (!rear || rearInReach(point.getVector3())))
                    {
                        if (flank) ++probes;
                        Movement::PointsArray path;
                        bool calculated, complete;
                        if (nativeGround)
                        {
                            if (hall && !TakeGroundEscapeProbe(bot)) return true;
                            probed = true;
                            nextDirection = rear ? 1 : (i + 1) % escapeDirections;
                            calculated = botmove::FindGroundRoute(bot, obstacles, origin.getVector3(), point.getVector3(), path);
                            complete = calculated;
                        }
                        else
                        {
                            PathFinder finder(bot);
                            room.Apply(finder);
                            calculated = finder.calculate(point.getX(), point.getY(), point.getZ());
                            complete = calculated && finder.IsPathExecutable() && finder.IsPathComplete();
                            if (complete)
                            {
                                path = finder.getPath();
                                if (!path.empty()) path.front() = origin.getVector3();
                            }
                        }
                        if (gate(NavCalc, calculated) && gate(NavType, complete))
                        {
                            if (gate(PathSize, path.size() >= 2)
                                && gate(PathEnd, (path.back() - point.getVector3()).squaredLength() <= 1.0f
                                    && (!rear || rearInReach(path.back())))
                                && (nativeGround || botmove::RouteAroundHazards(bot, obstacles, path, true))
                                && gate(Destination, EscapeDestinationSafe(bot, path, hazards, traceEscape ? &pathFailures : nullptr)))
                            {
                                if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                                    bot->SummonCreature(15631, path.back().x, path.back().y, path.back().z, 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);

                                // Emergency escape can preempt a cast, but only once the route is live.
                                if (!gate(FsmCastMove, IsReaction() || ai->CanMoveDuringFsmCast()))
                                {
                                    failureStage = "fsmcastmove";
                                    return false;
                                }
                                if (!gate(CanMove, ai->CanMove()))
                                {
                                    failureStage = "canmove";
                                    return false;
                                }
                                if (!gate(Transport, !bot->GetTransport()))
                                {
                                    failureStage = "transport";
                                    return false;
                                }
                                // Navigation and candidate search consume warning
                                // time. Revalidate against the live deadline.
                                bool finishCast = false;
                                if (!gate(Destination, EscapeDestinationSafe(bot, path, hazards,
                                    traceEscape ? &pathFailures : nullptr, IsReaction() ? &finishCast : nullptr)))
                                    continue;
                                if (finishCast && !PlayerbotAI::IsTank(bot) && !ai->IsMelee(bot))
                                    return true;
                                splineBefore = bot->movespline->GetId();
                                botmove::HazardRouteValidationScope validate(nativeGround ? bot : nullptr);
                                if (!botmove::MoveAlongPath(bot, path))
                                { failureStage = "movepath-no-spline"; return false; }
                                splineAfter = bot->movespline->GetId();
                                if (!gate(MovePath, splineAfter != splineBefore && !bot->movespline->Finalized()))
                                {
                                    failureStage = "movepath-no-spline";
                                    return false;
                                }
                                if (IsReaction()) bot->InterruptNonMeleeSpells(false);
                                if (nativeGround) nextDirection = 0;
                                lastMove.hazardEscapeSpline = bot->movespline->GetId();
                                lastMove.hazardEscapeAuraSource.Clear();
                                lastMove.hazardEscapeAuraSpell = 0;
                                if (traceEscape)
                                {
                                    float length = 0.0f;
                                    for (size_t segment = 1; segment < path.size(); ++segment)
                                        length += (path[segment] - path[segment - 1]).length();
                                    sLog.outError("[ESCAPE-START] tick=%u guid=%u source=" UI64FMTD " spline=%u length=%.3f speed=%.3f eta=%.1f explosionRemaining=%u end=%.3f,%.3f,%.3f kind=%u spell=%u exit=%s",
                                        WorldTimer::getMSTime(), bot->GetGUIDLow(), closestHazard->info.source.GetRawValue(),
                                        lastMove.hazardEscapeSpline, length, bot->GetSpeed(MOVE_RUN), EscapeTravelTime(bot, length),
                                        PendingExplosionRemaining(bot, *closestHazard), path.back().x, path.back().y, path.back().z,
                                        uint32(kind), closestHazard->info.spell, rear ? "rear" : flank ? "side" : "radial");
                                }
                                if (closestHazard->info.kind == hazard::HazardKind::SelfAuraAoe
                                    || closestHazard->info.kind == hazard::HazardKind::EnemyBuffGround)
                                {
                                    lastMove.hazardEscapeKind = closestHazard->info.kind;
                                    lastMove.hazardEscapeAuraSource = closestHazard->info.source;
                                    lastMove.hazardEscapeAuraSpell = closestHazard->info.spell;
                                }
                                if (!IsReaction()) WaitForReach(path);
                                return true;
                            }
                        }
                    }

                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                    {
                        bot->SummonCreature(1, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
                    }

                }
                return false;
            };
            Unit* boss = bot->GetVictim();
            if (bot->GetMapId() == 532 && PlayerbotAI::IsTank(bot) && boss && boss->GetEntry() == 15690
                && boss->GetVictim() == bot)
            {
                if (partypos::WallBehind(boss, origin.getX(), origin.getY(), origin.getZ())
                    && escape(boss)) return true;
            }
            bool const escaped = escape(nullptr);
            if (!escaped) traceFailure();
            return escaped;
        }
    }

    return false;
}

bool MoveAwayFromHazard::isPossible()
{
    if (!MovementAction::isPossible())
        return false;

    auto const hazards = GroundEscapeHazards(ai);
    // Reactions can stop movement before Execute. Sample the live spline without
    // relocating the bot, then use the same coverage and exemptions as Execute.
    if (!bot->GetTransport() && !bot->movespline->Finalized())
    {
        auto const position = bot->movespline->ComputePosition();
        return IsHazardNearby(WorldPosition(bot->GetMapId(), position.x, position.y, position.z), hazards);
    }
    return IsHazardNearby(WorldPosition(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()), hazards);
}

bool MoveAwayFromHazard::IsHazardNearby(const WorldPosition& point, const std::list<HazardPosition>& hazards) const
{
    return std::any_of(hazards.begin(), hazards.end(),
        [&](HazardPosition const& zone) { return HazardCoversPoint(bot, zone, point); });
}

bool MoveAwayFromCreature::CreatureSearchHelperFunction(Event& event, uint32 creatureId)
{
    // Get the active attacking creatures
    std::list<Creature*> creatures;
    size_t closestCreatureIdx = 0;
    float closestCreatureDistance = 9999.0f;

    // Iterate through the near creatures
    std::list<Unit*> units;
    MaNGOS::AllCreaturesOfEntryInRangeCheck u_check(bot, creatureID, range);
    MaNGOS::UnitListSearcher<MaNGOS::AllCreaturesOfEntryInRangeCheck> searcher(units, u_check);
    Cell::VisitAllObjects(bot, searcher, range);

    for (Unit* unit : units)
    {
        Creature* creature = (Creature*)unit;
        if (creature)
        {
            creatures.push_back(creature);

            // Get the closest creature to the bot
            const float distance = bot->GetDistance(creature);
            if (distance < closestCreatureDistance)
            {
                closestCreatureDistance = distance;
                closestCreatureIdx = creatures.size() - 1;
            }
        }
    }

    if (creatures.empty() || closestCreatureDistance >= range)
    {
        return false;
    }

    const std::list<HazardPosition>& hazards = AI_VALUE(std::list<HazardPosition>, "hazards");

    // Get the closest creature reference
    auto it = creatures.begin();
    advance(it, closestCreatureIdx);
    Creature* closestCreature = *it;
    // Remove the closest creature from the list to prevent checking it twice
    creatures.erase(it);

    // [2026-11-18] 逃跑不许每 tick 重新下发：
    //   MoveTo() → DispatchMovement() 开头是无条件 `mm.Clear()`，而"离 BOSS 太近"这种
    //   触发器每 tick 都会叫一次 ⇒ 每一步刚起步就被清掉重来，被点名的人会原地卡住。
    //   判据只用既有的有效性校验：上一次下发的落点**仍然通过 IsValidPoint**
    //   （不在怪堆、不在危险地面、有视线、可达），且角色还在朝它走，就让它走完。
    struct Escape { WorldPosition point; uint32 creature; };
    static std::map<uint32, Escape> s_escape;
    auto previous = s_escape.find(bot->GetGUIDLow());
    if (previous != s_escape.end() && previous->second.creature == closestCreature->GetGUIDLow()
        && previous->second.point.getMapId() == bot->GetMapId()
        && bot->IsMoving()
        && previous->second.point.distance(WorldPosition(bot)) > 0.5f
        && IsValidPoint(previous->second.point, creatures, hazards))
    {
        return true;
    }

    // Generate the initial angle directly behind the bot looking at the closest creature
    WorldPosition botPosition(bot);
    WorldPosition targetPosition(closestCreature);
    float angleLeft = targetPosition.getAngleTo(botPosition);
    float angleRight = angleLeft;

    Group* group = bot->GetGroup();
    bool shouldRunToHeal = group && healersSafe && !ai->IsHeal(bot, true);
    if (shouldRunToHeal)
    {
        std::list<WorldPosition> points;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !sServerFacade.IsAlive(member))
                continue;

            if (ai->IsHeal(member, true))
            {
                WorldPosition healPosition(member);
                points.push_back(healPosition);
            }
        }
        // Use a minimal move from where we are to a safe spot.
        if (!points.empty())
        {
            points.sort([botPosition](WorldPosition i, WorldPosition j) { return botPosition.fDist(i) < botPosition.fDist(j); });
            WorldPosition* validPoint = &points.front();
            if (IsValidPoint(points.front(), creatures, hazards))
            {
                if (MoveTo(bot->GetMapId(), validPoint->getX(), validPoint->getY(), validPoint->getZ(), false, IsReaction(), false, false))
                {
                    s_escape[bot->GetGUIDLow()] = {*validPoint, closestCreature->GetGUIDLow()};
                    if (!IsReaction())
                        WaitForReach(validPoint->distance(botPosition));
                    return true;
                }
            }

        }
    }

    const uint8 attempts = 20;
    const uint8 halfAtempts = (uint8)(attempts * 0.5f);
    float angleIncrement = (float)((M_PI) / halfAtempts);

    const float sizeFactor = bot->GetCombatReach() + closestCreature->GetCombatReach();
    const float distance = (range + sizeFactor);

    for (uint8 i = 0; i < halfAtempts; i++)
    {
        WorldPosition* validPoint = nullptr;

        // Calculate a point to the left and right
        WorldPosition pointLeft = targetPosition + WorldPosition(0, distance * cos(angleLeft), distance * sin(angleLeft), 1.0f);
        pointLeft.setZ(pointLeft.getHeight());
        WorldPosition pointRight = targetPosition + WorldPosition(0, distance * cos(angleRight), distance * sin(angleRight), 1.0f);
        pointRight.setZ(pointRight.getHeight());

        if (IsValidPoint(pointLeft, creatures, hazards))
        {
            validPoint = &pointLeft;
        }
        else if (IsValidPoint(pointRight, creatures, hazards))
        {
            validPoint = &pointRight;
        }

        if (validPoint)
        {
            if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
            {
                bot->SummonCreature(15631, validPoint->getX(), validPoint->getY(), validPoint->getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            }

                if (MoveTo(bot->GetMapId(), validPoint->getX(), validPoint->getY(), validPoint->getZ(), false, IsReaction(), false, true))
                {
                    s_escape[bot->GetGUIDLow()] = {*validPoint, closestCreature->GetGUIDLow()};
                    if (!IsReaction())
                    {
                        WaitForReach(validPoint->distance(botPosition));
                    }

                    return true;
                }
        }

        if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
        {
            bot->SummonCreature(1, pointLeft.getX(), pointLeft.getY(), pointLeft.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            bot->SummonCreature(1, pointRight.getX(), pointRight.getY(), pointRight.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
        }

        angleLeft += angleIncrement;
        angleRight -= angleIncrement;
    }

    return false;
}

bool MoveAwayFromCreature::Execute(Event& event)
{
    return CreatureSearchHelperFunction(event, creatureID);
}

bool MoveAwayFromCreature::isPossible()
{
    if (MovementAction::isPossible())
    {
        return ai->CanMove();
    }

    return false;
}

bool MoveAwayFromCreature::IsValidPoint(const WorldPosition& point, const std::list<Creature*>& creatures, const std::list<HazardPosition>& hazards)
{
    // Check if the point is not near other game objects
    if (!HasCreaturesNearby(point, creatures) && !IsHazardNearby(point, hazards))
    {
        if (bot->IsWithinLOS(point.getX(), point.getY(), point.getZ() + bot->GetCollisionHeight()))
        {
            const WorldPosition botPosition(bot);
            return botPosition.canPathTo(point, bot);
        }
    }

    return false;
}

bool MoveAwayFromCreature::HasCreaturesNearby(const WorldPosition& point, const std::list<Creature*>& creatures) const
{
    for (const Creature* creature : creatures)
    {
        const float distance = creature->GetDistance(point.getX(), point.getY(), point.getZ());
        if (distance <= range)
        {
            return true;
        }
    }

    return false;
}

bool MoveAwayFromCreature::IsHazardNearby(const WorldPosition& point, const std::list<HazardPosition>& hazards) const
{
    for (const HazardPosition& hazard : hazards)
    {
        if (hazard.first.getMapId() != point.getMapId()) continue;
        // [统一危险模型 2026-11-20] 单点判定统一走 HazardBlocks（含角色豁免）。
        if (hazard::HazardBlocks(bot, hazard.info, point.getX(), point.getY(), point.getZ()))
        {
            return true;
        }
    }

    return false;
}

bool MoveAwayFromSpecificCreatures::Execute(Event& event)
{
    std::set<uint32>&creatureIDList = AI_VALUE(std::set<uint32>&, "avoid creature list");
    for (const uint32 creatureToCheck : creatureIDList)
    {
        bool result = CreatureSearchHelperFunction(event, creatureToCheck);
        if (result)
            return result;
    }
    return false;
}
