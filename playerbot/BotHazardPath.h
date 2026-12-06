#pragma once
#include "playerbot/HazardModel.h"
#include "Movement/MoveSplineInit.h"
#include <functional>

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
    bool HazardPathSafe(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Movement::PointsArray const& path, bool allowExit = true);
    // Tactical safety admits the actual endpoint. Native navigation owns the route.
    // Legacy escape/query arguments remain compatible; no hazard detour is generated.
    bool RouteAroundHazards(Player* bot, std::vector<hazard::Hazard> const& hazards,
        Movement::PointsArray& path, bool escape = false, HazardRouteQuery const& query = {});
    enum class HazardEscape { NotNeeded, Moving, Blocked, Deferred };
    using HazardPathAdmission = std::function<bool(Movement::PointsArray const&)>;
    struct HazardEscapeSearch
    {
        bool localDirections = false;
        uint32 maxQueries = 0; // zero retains the ordinary complete search
    };
    HazardEscape EscapeFromHazards(Player* bot, std::vector<hazard::Hazard> const& hazards,
        HazardPathAdmission const& admits = {}, HazardEscapeSearch const& search = {});
    using ExtraHazardsFn = std::vector<hazard::Hazard> (*)(Player*);
    inline ExtraHazardsFn& ExtraRouteHazards() { static ExtraHazardsFn provider = nullptr; return provider; }
    std::vector<hazard::Hazard> RouteHazards(Player* bot);
    bool PlanGroundRoute(Unit& unit, Movement::MoveSplineInitArgs& args);
}
