#pragma once

#include "Common.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

class Player;
class Unit;
class PlayerbotAI;
namespace Movement { enum class PathOrigin; }

namespace ai { namespace pullback
{
    // One yard of tolerance beyond the requested strict 30-yard clearance.
    constexpr float CLEARANCE = 31.0f;
    struct Point { float x = 0, y = 0, z = 0; };
    struct Obstacle
    {
        std::vector<Point> points;
        float radius = CLEARANCE;
        bool bounded = false;
        Point low, high;
        uint64 sourceGuid = 0;
        uint32 sourceEntry = 0;
    };
    struct FailureDetails
    {
        char const* reason = nullptr;
        Point probe, obstacle;
        float distance = 0, radius = 0;
        uint64 sourceGuid = 0;
        uint32 sourceEntry = 0;
    };
    inline void RecordObstacleFailure(FailureDetails* failure, char const* reason, Point probe,
        Obstacle const& obstacle, float distance)
    {
        if (!failure || failure->reason) return;
        failure->reason = reason;
        failure->probe = probe;
        failure->obstacle = obstacle.points.front();
        failure->distance = distance;
        failure->radius = obstacle.radius;
        failure->sourceGuid = obstacle.sourceGuid;
        failure->sourceEntry = obstacle.sourceEntry;
    }
    inline void Bound(Obstacle& obstacle)
    {
        if (obstacle.points.empty()) return;
        obstacle.low = obstacle.high = obstacle.points.front();
        for (Point const p : obstacle.points)
        {
            obstacle.low.x = std::min(obstacle.low.x, p.x); obstacle.high.x = std::max(obstacle.high.x, p.x);
            obstacle.low.y = std::min(obstacle.low.y, p.y); obstacle.high.y = std::max(obstacle.high.y, p.y);
            obstacle.low.z = std::min(obstacle.low.z, p.z); obstacle.high.z = std::max(obstacle.high.z, p.z);
        }
        obstacle.bounded = true;
    }
    inline bool Outside(Point p, Obstacle const& obstacle)
    {
        return obstacle.bounded && (p.x < obstacle.low.x - obstacle.radius || p.x > obstacle.high.x + obstacle.radius
            || p.y < obstacle.low.y - obstacle.radius || p.y > obstacle.high.y + obstacle.radius
            || p.z < obstacle.low.z - obstacle.radius || p.z > obstacle.high.z + obstacle.radius);
    }
    struct PatrolCache
    {
        std::vector<Point> nodes, route;
        bool valid = false, initialized = false, closed = true;
    };
    struct State
    {
        bool active = false, returning = true, anchorSet = false;
        uint32 map = 0, instance = 0, group = 0;
        uint32 started = 0, scanned = 0, checked = 0, planned = 0, logged = 0, spline = 0;
        uint32 search = 0;
        uint32 combatPositionLogged = 0;
        uint64 target = 0;
        Point anchor;
        std::vector<Obstacle> obstacles;
        std::vector<Point> escapePath;
        std::map<uint64, PatrolCache> patrols;
        bool routesKnown = true;
    };

    inline float SegmentDistance(Point p, Point a, Point b)
    {
        float const dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        float const length2 = dx * dx + dy * dy + dz * dz;
        float const t = length2 > 0 ? std::max(0.0f, std::min(1.0f,
            ((p.x - a.x) * dx + (p.y - a.y) * dy + (p.z - a.z) * dz) / length2)) : 0;
        float const x = p.x - a.x - t * dx, y = p.y - a.y - t * dy, z = p.z - a.z - t * dz;
        return std::sqrt(x * x + y * y + z * z);
    }

    inline bool Clear(Point p, std::vector<Obstacle> const& obstacles, FailureDetails* failure = nullptr)
    {
        for (Obstacle const& obstacle : obstacles)
        {
            if (obstacle.points.empty() || Outside(p, obstacle)) continue;
            float const distance = SegmentDistance(p, obstacle.points.front(), obstacle.points.front());
            if (distance <= obstacle.radius)
            { RecordObstacleFailure(failure, "idle-endpoint", p, obstacle, distance); return false; }
            for (size_t i = 1; i < obstacle.points.size(); ++i)
            {
                float const segmentDistance = SegmentDistance(p, obstacle.points[i - 1], obstacle.points[i]);
                if (segmentDistance <= obstacle.radius)
                { RecordObstacleFailure(failure, "idle-endpoint", p, obstacle, segmentDistance); return false; }
            }
        }
        return true;
    }

    // Passive, stationary, non-melee encounter objects are not proximity adds.
    // Their damaging spells/auras remain subject to the independent hazard layer.
    bool NeedsAggroClearance(Unit* unit);
    // Reuse the shared tank-threat exemption for the current attack target.
    // This never admits another member of its spawn group.
    Unit* AdmittedApproachTarget(Player* bot);
    void Started(Player* bot, Unit* target);
    bool Active(Player* bot);
    bool Returning(Player* bot);
    // During an active return, DPS wait for enemies to enter their current range.
    // Only ordinary approach is held; offense and higher-priority movement continue.
    void HoldDpsPosition(PlayerbotAI* ai);
    bool HoldDps(Player* bot, Unit* caster = nullptr);
    State const* Inspect(Player* bot);
    bool PositionSafe(Player* bot, float x, float y, float z, FailureDetails* failure = nullptr);
    bool CombatPositionDiagnosticDue(Player* bot, bool consume = false);
    // In live combat, validate the requested endpoint and its navigation path against
    // nearby idle hostiles. Only dungeon simulations use the offline 31-yard planner.
    // A nonempty output is the exact executable PathFinder path; complete reports
    // whether it reaches the requested navigation destination. Do not rewrite it.
    // A permitted idle target exempts only that legal target and its proven spawn group;
    // protected/controlled members and all other idle hostiles still block the route.
    bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath = nullptr,
        bool ignoreIdleAdds = false, Unit* permittedIdleTarget = nullptr, FailureDetails* failure = nullptr,
        bool* complete = nullptr);
    bool PathAllowed(Player* bot, std::vector<Point> const& path);
    // Explicit returns admit idle packs, retaining arena and hazard checks.
    // They may leave an occupied hazard, must finish outside every hazard,
    // and must not intrude farther on any path segment.
    bool PlayerPullbackPathAllowed(Player* bot, std::vector<Point> const& path);
    // Omitted origin value-initializes PathOrigin to Unverified. Only an executable
    // generated route (or a prefix of its unchanged segments) may supply Navmesh.
    bool MoveFacingEnemy(Player* tank, std::vector<Point> const& path, Unit* preferred = nullptr, bool lateral = false,
        Movement::PathOrigin origin = {}, bool complete = false);
    bool Tick(PlayerbotAI* ai);
} }
