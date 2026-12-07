#pragma once

#include "MotionGenerators/PathFinder.h"
#include <cmath>
#include <limits>
#include <set>
#include <vector>

// Grid geometry only: callers own marking points safe/checked, navigation and
// movement. No boss entries, spells, database access or side effects.
namespace ai::pointgrid {
    struct Point { float x, y, z; bool safe = true, checked = false, terrainSafe = true, arenaSafe = true; };

    struct Circle { float x, y, radius; };

    struct Member
    {
        std::set<size_t> rejected, late;
        size_t goal = size_t(-1);
        uint32 spline = 0;
        float speed = 0;
        bool blockedLogged = false, controlled = false;
    };

    inline void ExcludeCircle(std::vector<Point>& points, Circle const& danger)
    {
        for (auto& point : points)
        {
            if (!point.safe) continue;
            float const dx = point.x - danger.x, dy = point.y - danger.y;
            if (dx * dx + dy * dy <= danger.radius * danger.radius) point.safe = false;
        }
    }

    inline size_t Nearest(std::vector<Point> const& points, float x, float y, std::set<size_t> const& rejected)
    {
        size_t best = points.size();
        float distance = std::numeric_limits<float>::infinity();
        for (size_t i = 0; i < points.size(); ++i)
        {
            if (!points[i].safe || !points[i].checked || rejected.count(i)) continue;
            float const dx = points[i].x - x, dy = points[i].y - y;
            if (dx * dx + dy * dy < distance) { best = i; distance = dx * dx + dy * dy; }
        }
        return best;
    }

    inline float PathLength(Movement::PointsArray const& path)
    {
        float length = 0;
        for (size_t i = 1; i < path.size(); ++i)
        {
            float const dx = path[i].x - path[i - 1].x, dy = path[i].y - path[i - 1].y, dz = path[i].z - path[i - 1].z;
            length += std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        return length;
    }

    inline bool CanArrive(float length, float speed, uint32 remaining)
    {
        return std::isfinite(length) && length >= 0 && std::isfinite(speed) && speed > 0
            && std::ceil(double(length) * 1000.0 / speed) < remaining;
    }

} // ai::pointgrid
