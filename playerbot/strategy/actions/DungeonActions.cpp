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
#include "Movement/MoveSpline.h"
#include "MotionGenerators/PathFinder.h"
#include "playerbot/EscapePathSafety.h"

using namespace ai;

namespace
{
    bool EscapeRouteSafe(Player* bot, WorldPosition const& from, WorldPosition const& to,
        std::list<HazardPosition> const& hazards)
    {
        for (HazardPosition const& hazard : hazards)
        {
            if (hazard.first.getMapId() != from.getMapId()) continue;
            float const radius = partypos::HazardAvoidanceRadius(bot, hazard.second);
            float previous = partypos::Dist2d(from.getX(), from.getY(), hazard.first.getX(), hazard.first.getY());
            bool outside = previous >= radius;
            for (int step = 1; step <= 12; ++step)
            {
                float const t = float(step) / 12.0f;
                float const distance = partypos::Dist2d(from.getX() + (to.getX() - from.getX()) * t,
                    from.getY() + (to.getY() - from.getY()) * t, hazard.first.getX(), hazard.first.getY());
                if ((outside && distance < radius) || (!outside && distance + 0.05f < previous))
                    return false;
                outside = outside || distance >= radius;
                previous = distance;
            }
            if (!outside) return false;
        }
        return true;
    }

    bool EscapePathSafe(Player* bot, Movement::PointsArray const& path,
        std::list<HazardPosition> const& hazards)
    {
        if (path.size() < 2) return false;
        G3D::Vector3 const& end = path.back();
        for (HazardPosition const& hazard : hazards)
            if (hazard.first.getMapId() == bot->GetMapId()
                && partypos::Dist2d(end.x, end.y, hazard.first.getX(), hazard.first.getY()) < partypos::HazardAvoidanceRadius(bot, hazard.second))
                return false;

        for (size_t i = 1; i < path.size(); ++i)
        {
            G3D::Vector3 const& a = path[i - 1];
            G3D::Vector3 const& b = path[i];
            for (HazardPosition const& hazard : hazards)
                if (hazard.first.getMapId() == bot->GetMapId()
                    && !pathsafety::NonIntrudingSegment2D(a.x, a.y, b.x, b.y,
                        hazard.first.getX(), hazard.first.getY(), partypos::HazardAvoidanceRadius(bot, hazard.second)))
                    return false;

            // Check both feet and body: head-height LOS alone can pass over a
            // low wall. The spline's actual Z must stay on the sampled floor,
            // not merely have some ground within TerrainOK's three-yard band.
            for (float height : { 0.5f, bot->GetCollisionHeight() })
                if (!bot->GetMap()->IsInLineOfSight(a.x, a.y, a.z + height, b.x, b.y, b.z + height, false))
                    return false;
            uint32 const steps = std::max(1u, uint32(std::ceil((b - a).length() / 0.5f)));
            for (uint32 step = 0; step <= steps; ++step)
            {
                float const t = float(step) / steps;
                G3D::Vector3 const point = a + (b - a) * t;
                float ground;
                if (!partypos::TerrainOK(bot->GetMap(), point.z, point.x, point.y, ground)
                    || fabsf(ground - point.z) > 0.75f)
                    return false;
            }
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
}

bool MoveAwayFromHazard::Execute(Event& event)
{
    const std::list<HazardPosition>& hazards = AI_VALUE(std::list<HazardPosition>, "hazards");

    // Get the closest hazard to move away from
    const HazardPosition* closestHazard = nullptr;
    float closestHazardDistance = 9999.0f;
    for (const HazardPosition& hazard : hazards)
    {
        const WorldPosition& hazardPosition = hazard.first;
        if (hazardPosition.getMapId() != bot->GetMapId()) continue;
        const float distance = partypos::Dist2d(bot->GetPositionX(), bot->GetPositionY(), hazardPosition.getX(), hazardPosition.getY());
        if (distance <= partypos::HazardAvoidanceRadius(bot, hazard.second) && distance < closestHazardDistance)
        {
            closestHazardDistance = distance;
            closestHazard = &hazard;
        }
    }

    if (closestHazard)
    {
        // Check if the bot is inside the closest hazard
        const float hazardRadius = partypos::HazardAvoidanceRadius(bot, closestHazard->second);
        if (closestHazardDistance <= hazardRadius)
        {
            // [BOT-METRICS 2026-10-17] 记一次"被地面技覆盖"（= 需要躲），用于量化躲地板能力。
            sPlayerbotAIConfig.logEvent(ai, "bm_dodge", std::to_string((int)closestHazardDistance));

            const WorldPosition initialPosition(closestHazard->first);
            const WorldPosition origin(bot);
            const float maxEscapeDistance = hazardRadius * 2.0f + 3.0f;
            LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
            if (!bot->GetTransport() && !bot->movespline->Finalized()
                && lastMove.hazardEscapeSpline == bot->movespline->GetId())
            {
                if (EscapePathSafe(bot, RemainingEscapePath(bot), hazards))
                    return true;
                ai->StopMoving();
            }
            lastMove.hazardEscapeSpline = 0;

            // [感知层 2026-10-19] 落点要避开怪堆：躲地板躲进另一堆怪等于没躲。
            //   做法：先把地板周围可能挡路的敌对单位收一次（一次格子遍历，不是每个落点扫一遍），
            //   再对每个候选落点数一下 8 码内有几只怪。
            //   两遍式：第一遍要求"落点附近 <= 1 只"，一个都找不到再走第二遍（放宽）。
            //   宁可躲进怪堆，也不能站着让地板打死 —— 所以第二遍必须存在，而且是无条件放宽。
            float const packScanRange = maxEscapeDistance + 8.0f;
            std::list<Unit*> packHostiles;
            MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck packCheck(bot, packScanRange);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> packSearcher(packHostiles, packCheck);
            Cell::VisitAllObjects(bot, packSearcher, packScanRange);

            auto countHostilesAt = [&packHostiles](WorldPosition const& point) -> uint8
            {
                uint8 count = 0;
                for (Unit* hostile : packHostiles)
                {
                    if (hostile && hostile->GetDistance(point.getX(), point.getY(), point.getZ()) <= 8.0f)
                        ++count;
                }

                return count;
            };

            for (uint8 pass = 0; pass < 2; ++pass)
            {
                const bool avoidPacks = (pass == 0);
                // Start with the outward direction, then test the full circle.
                float angle = initialPosition.getAngleTo(origin);
                const uint8 attempts = 24;
                float angleIncrement = (float)((2 * M_PI) / attempts);

                for (float distance = 0.75f; distance <= maxEscapeDistance; distance += 0.75f)
                for (uint8 i = 0; i < attempts; i++)
                {
                    WorldPosition point = origin + WorldPosition(0, distance * cos(angle), distance * sin(angle), 0.0f);
                    float ground;
                    bool const onFloor = partypos::TerrainOK(bot->GetMap(), origin.getZ(), point.getX(), point.getY(), ground);
                    if (onFloor) point.setZ(ground);

                    // Exit the current floor hazard without entering another one.
                    if (onFloor && !IsHazardNearby(point, hazards) && EscapeRouteSafe(bot, origin, point, hazards)
                        && partypos::PathLooksWalkable(bot->GetMap(), origin.getX(), origin.getY(), origin.getZ(),
                            point.getX(), point.getY(), point.getZ()))
                    {
                        if (avoidPacks && countHostilesAt(point) > 1)
                        {
                            // 这个方向落地就贴着一堆怪：先看下一个方向（第二遍会放宽）
                        }
                        else if (bot->IsWithinLOS(point.getX(), point.getY(), point.getZ() + bot->GetCollisionHeight()))
                        {
                            PathFinder finder(bot);
                            if (finder.calculate(point.getX(), point.getY(), point.getZ())
                                && !(finder.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))
                            {
                                Movement::PointsArray path = finder.getPath();
                                if (!path.empty()) path.front() = origin.getVector3();
                                if (path.size() >= 2
                                    && (path.back() - point.getVector3()).squaredLength() <= 1.0f
                                    && EscapePathSafe(bot, path, hazards))
                                {
                                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                                        bot->SummonCreature(15631, path.back().x, path.back().y, path.back().z, 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);

                                    if (IsReaction()) bot->InterruptNonMeleeSpells(false);
                                    if (!ai->CanMoveDuringFsmCast() || !ai->CanMove() || bot->GetTransport())
                                        return false;
                                    bot->GetMotionMaster()->Clear(true, true);
                                    bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
                                    if (bot->movespline->Finalized()) return false;
                                    lastMove.hazardEscapeSpline = bot->movespline->GetId();
                                    if (!IsReaction()) WaitForReach(path);
                                    return true;
                                }
                            }
                        }
                    }

                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
                    {
                        bot->SummonCreature(1, point.getX(), point.getY(), point.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
                    }

                    angle += angleIncrement;
                }
            }
        }
    }

    return false;
}

bool MoveAwayFromHazard::isPossible()
{
    if (MovementAction::isPossible())
    {
        return ai->CanMove();
    }

    return false;
}

bool MoveAwayFromHazard::IsHazardNearby(const WorldPosition& point, const std::list<HazardPosition>& hazards) const
{
    for (const HazardPosition& hazard : hazards)
    {
        if (hazard.first.getMapId() != point.getMapId()) continue;
        const float hazardRange = partypos::HazardAvoidanceRadius(bot, hazard.second);
        const WorldPosition& hazardPosition = hazard.first;
        const float distance = partypos::Dist2d(point.getX(), point.getY(), hazardPosition.getX(), hazardPosition.getY());
        if (distance <= hazardRange)
        {
            return true;
        }
    }

    return false;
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
        const float hazardRange = partypos::HazardAvoidanceRadius(bot, hazard.second);
        const WorldPosition& hazardPosition = hazard.first;
        const float distance = partypos::Dist2d(point.getX(), point.getY(), hazardPosition.getX(), hazardPosition.getY());
        if (distance <= hazardRange)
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
