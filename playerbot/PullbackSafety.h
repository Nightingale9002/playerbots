#pragma once

#include "Common.h"
#include "Movement/MoveSplineInitArgs.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <list>
#include <map>
#include <vector>

class PathFinder;
class Player;
class Unit;
class PlayerbotAI;
namespace hazard
{
    struct Hazard;
    bool SafeFromStoredHazardsAt(Player* bot, float x, float y, float z, bool applyEncounterPolicy);
}

namespace ai::botmove
{
    // Reuse predictions only within one synchronous plan. A patrol can
    // contribute several different observer positions with the same GUID.
    struct IdleSight
    {
        struct Sample { Unit* mob; G3D::Vector3 center, point; float facing; bool detected; };
        Player* bot;
        Unit* pet;
        static Unit* Mover(Player* owner);
        std::vector<Sample> samples;
        static thread_local IdleSight* active;
        static thread_local bool screening;
        struct Screen
        {
            bool previous = screening;
            Screen() { screening = true; }
            ~Screen() { screening = previous; }
        };
        IdleSight* previous = active;
        explicit IdleSight(Player* player, Unit* movingPet = nullptr) : bot(player), pet(movingPet)
        {
            // Nested route checks reuse this mover's sight samples. A pet must
            // never reuse its owner's cached visibility, even on the same path.
            if (pet || !previous || previous->bot != bot) active = this;
        }
        ~IdleSight() { active = previous; }
    };

    struct IdleObserver
    {
        Player* bot;
        Unit* mob;
        G3D::Vector3 center;
        float radius;

        IdleObserver(Player* player, Unit* source, G3D::Vector3 const& origin, float range);
        IdleObserver(Player* player, hazard::Hazard const& zone);
        bool Detects(G3D::Vector3 const& point) const;
    };

    // Pullback permits leaving an initially occupied region. Navigation
    // additionally requires each exit leg to move away from its observer.
    bool ClearsIdleObserver(IdleObserver const& observer, Movement::PointsArray const& path,
        G3D::Vector3* blocked = nullptr, bool allowInitialExit = false);
}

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
    void AppendRouteObstacles(Player* bot, Movement::PointsArray const* path, std::vector<hazard::Hazard>& zones);
    // Shared by route obstacles and idle hazard circles. Only the current
    // encounter's scheduled, attack-admitted and uncontrolled targets qualify.
    bool AdmittedEncounterApproach(Player* bot, Unit* unit);
    // Reuse the shared tank-threat exemption for the current attack target.
    // This never admits another member of its spawn group.
    Unit* AdmittedApproachTarget(Player* bot);
    // Manual pullback holds position only. Attack admission owns threat.
    void HoldDpsPosition(PlayerbotAI* ai);
    // Local to one synchronous candidate enumeration. Never retain across updates.
    std::function<bool(float,float)> IdlePositionCheck(Player* bot, std::list<Unit*> const& nearby);
    // Use only during one member's synchronous formation search within radius.
    std::function<bool(float,float)> FormationPositionCheck(Player* leader, std::list<Unit*> const& nearby,
        float centerX, float centerY, float radius);
    // Immutable snapshot for one path search. No encounter lookups inside
    // the navigation loop. A doorway approach may start outside the room.
    struct RoomLimit
    {
        float startX = 0.f, startY = 0.f;
        char const* pointFailure = nullptr;
        char const* pathFailure = nullptr;
        std::function<bool(float, float)> contains;
        std::function<bool(float, float, float, float)> step;
        bool Allows(float x, float y) const { return !contains || contains(x, y); }
        template<class Points> bool AllowsPath(Points const& path) const
        {
            if (!step) return true;
            if (path.empty() || !Allows(path.back().x, path.back().y)) return false;
            float x = startX, y = startY;
            for (auto const& p : path)
            {
                if (!step(x, y, p.x, p.y)) return false;
                x = p.x;
                y = p.y;
            }
            return true;
        }
        void Apply(PathFinder& finder) const;
    };
    RoomLimit MovementRoom(Player* bot);

    bool PositionSafe(Player* bot, float x, float y, float z, FailureDetails* failure = nullptr);
    bool CombatPositionDiagnosticDue(Player* bot, bool consume = false);
    // In live combat, validate requested/actual endpoints against nearby idle hostiles.
    // Native PathFinder/MoveSpline own route walkability and physical collision.
    // A nonempty output is the exact executable PathFinder path; complete reports
    // whether it reaches the requested navigation destination. Do not rewrite it.
    // A permitted idle target exempts only that legal target and its proven spawn group;
    // protected/controlled members and all other idle hostiles still exclude endpoints.
    bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath = nullptr,
        bool ignoreIdleAdds = false, Unit* permittedIdleTarget = nullptr, FailureDetails* failure = nullptr,
        bool* complete = nullptr);
    // Recheck an existing route against the requested and actual endpoints.
    // On success use this path, including any admitted detour, with the caller's own gates.
    bool ExecuteCheckedMove(Player* bot, std::vector<Point> const& route, bool complete);
    bool AdmitExistingRoute(Player* bot, float x, float y, float z, Movement::PointsArray& path);
    // A null output validates only the supplied polyline. A nonempty detour
    // replaces that polyline and must pass the caller's own admission checks.
    bool PathAllowed(Player* bot, std::vector<Point> const& path, Movement::PointsArray* detour = nullptr);
    // Explicit returns admit idle packs, retaining arena and hazard checks.
    // They may leave an occupied hazard and must finish outside every hazard.
    bool PlayerPullbackPathAllowed(Player* bot, std::vector<Point> const& path,
        Movement::PointsArray* detour = nullptr);
    // Omitted origin value-initializes PathOrigin to Unverified. Only an executable
    // generated route (or a prefix of its unchanged segments) may supply Navmesh.
    bool MoveFacingEnemy(Player* tank, std::vector<Point> const& path, Unit* preferred = nullptr, bool lateral = false,
        Movement::PathOrigin origin = {}, bool complete = false);
} }
