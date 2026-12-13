#pragma once
#include "playerbot/HazardModel.h"
#include "Movement/MoveSplineInit.h"
#include <functional>
#include "MotionGenerators/MovementOwnership.h"

namespace ai::botmove
{
    struct HazardPathCache
    {
        std::vector<hazard::Hazard> hazards;
        uint32 spline = 0, map = 0, instance = 0;
        uint32 searchCursor = 0;
        bool Unchanged(Player* bot, std::vector<hazard::Hazard> const& current) const;
        void Remember(Player* bot, std::vector<hazard::Hazard> const& current);
    };
    using HazardRouteQuery = std::function<bool(G3D::Vector3 const&, G3D::Vector3 const&, Movement::PointsArray&)>;
    bool RouteHazardBlocks(Player* bot, hazard::Hazard const& zone, float x, float y, float z);
    bool OutsideHazards(Player* bot, std::vector<hazard::Hazard> const& hazards, G3D::Vector3 const& point);
    bool HazardChecksRoute(hazard::Hazard const& zone);
    bool HazardRouteSafe(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Movement::PointsArray const& path);
    bool HazardPathSafe(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Movement::PointsArray const& path, bool allowExit = true);
    bool IsGroundObstacle(Player* bot, hazard::Hazard const& hazard);
    bool UsesGroundObstacles(Player* bot, std::vector<hazard::Hazard> const& hazards);
    // Use native navigation with query-local obstacles. A failed complete
    // route may still return its proved prefix when the caller allows it.
    bool FindGroundRoute(Player* bot, std::vector<hazard::Hazard> const& hazards,
        G3D::Vector3 const& start, G3D::Vector3 const& end, Movement::PointsArray& path,
        bool* complete = nullptr);
    // Position requirements check the destination; continuous damage and aggro
    // also check the route. Reuse native navigation to go around those hazards.
    bool RouteAroundHazards(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Movement::PointsArray& path, bool escape = false, HazardRouteQuery const& query = {});
    enum class HazardEscape { NotNeeded, Moving, Blocked, Deferred };
    using HazardPathAdmission = std::function<bool(Movement::PointsArray const&)>;
    struct HazardEscapeSearch
    {
        bool localDirections = false;
        uint32 maxQueries = 0; // zero retains the ordinary complete search
        G3D::Vector3 const* towards = nullptr; // prefer this side of the current hazard
        MovementOwner owner = MovementOwner::Escape;
    };
    HazardEscape EscapeFromHazards(Player* bot, std::vector<hazard::Hazard> const& hazards,
        HazardPathAdmission const& admits = {}, HazardEscapeSearch const& search = {});
    using ExtraHazardsFn = std::vector<hazard::Hazard> (*)(Player*);
    inline ExtraHazardsFn& ExtraRouteHazards() { static ExtraHazardsFn provider = nullptr; return provider; }
    // The selected encounter intent may defer a lower-priority position
    // constraint. Terrain, native control and all other hazards still apply.
    using RequiredHazardFn = bool (*)(Player*, hazard::Hazard const&);
    inline RequiredHazardFn& RequiredRouteHazard() { static RequiredHazardFn provider = nullptr; return provider; }
    std::vector<hazard::Hazard> RouteHazards(Player* bot);
    bool PlanGroundRoute(Unit& unit, Movement::MoveSplineInitArgs& args);
}
