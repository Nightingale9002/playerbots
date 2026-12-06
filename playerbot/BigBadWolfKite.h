#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

class PlayerbotAI;

namespace ai
{
    namespace bigbadwolfkite
    {
        constexpr unsigned WOLF_ENTRY = 17521;
        constexpr unsigned MARKED_AURA = 30756;
        constexpr float CenterX = -10892.0f;
        constexpr float CenterY = -1756.5f;
        constexpr float TrackX = 18.0f;
        constexpr float TrackY = 11.0f;
        constexpr unsigned TrackPoints = 32;
        constexpr float RenewSeconds = 2.0f;
        constexpr float PlanSeconds = 22.0f;

        struct Point { float x, y, z; };

        inline Point TrackPoint(int index)
        {
            constexpr float pi = 3.14159265359f;
            constexpr float halfStraight = TrackX-TrackY;
            constexpr float straight = 2*halfStraight;
            constexpr float arc = pi*TrackY;
            int const wrapped = (index % int(TrackPoints) + int(TrackPoints)) % int(TrackPoints);
            float along = (2*straight+2*arc)*float(wrapped)/TrackPoints;
            if (along < straight) return {CenterX+halfStraight-along,CenterY+TrackY,90.5f};
            along -= straight;
            if (along < arc)
            {
                float const angle = pi*0.5f+along/TrackY;
                return {CenterX-halfStraight+TrackY*std::cos(angle),CenterY+TrackY*std::sin(angle),90.5f};
            }
            along -= arc;
            if (along < straight) return {CenterX-halfStraight+along,CenterY-TrackY,90.5f};
            float const angle = pi*1.5f+(along-straight)/TrackY;
            return {CenterX+halfStraight+TrackY*std::cos(angle),CenterY+TrackY*std::sin(angle),90.5f};
        }

        // The stage is much narrower north/south than the old 28 yd circle.
        // This inset rectangle and track are on the local map 532 stage floor.
        inline bool Inside(Point const& point)
        {
            return std::abs(point.x-CenterX) <= 19.0f && std::abs(point.y-CenterY) <= 12.0f
                && point.z >= 89.5f && point.z <= 91.5f;
        }

        inline float OutsideDistance(Point const& point)
        {
            return std::hypot(std::max(0.0f, std::abs(point.x-CenterX)-19.0f),
                std::max(0.0f, std::abs(point.y-CenterY)-12.0f));
        }

        inline float Distance(Point const& a, Point const& b)
        {
            return std::hypot(a.x - b.x, a.y - b.y);
        }

        // Prefer separation over the next two seconds without vetoing transit points.
        inline float EntryScore(std::vector<Point> const& path, Point const& wolf, float speed, float entryLength)
        {
            if (path.size() < 2 || !(speed > 0.0f)) return -std::numeric_limits<float>::infinity();
            float left = speed * RenewSeconds;
            Point end = path.front();
            for (size_t i = 1; i < path.size() && left > 0; ++i)
            {
                Point const start = end;
                float const length = Distance(start, path[i]);
                float const fraction = length > 0 ? std::min(1.0f, left / length) : 1.0f;
                end = {start.x + (path[i].x-start.x)*fraction, start.y + (path[i].y-start.y)*fraction, start.z};
                left -= length;
            }
            return Distance(end, wolf) - 0.25f * entryLength;
        }

        inline bool KeepRunning(uint32_t expected, uint32_t current, bool finalized, float remaining)
        {
            return expected && expected == current && !finalized && remaining > RenewSeconds;
        }

        // Runs before ordinary AI/reaction sleeps; also releases our own spline
        // immediately when the mark ends. Returns true while the mark owns AI.
        bool Tick(PlayerbotAI* ai);
    }
}
