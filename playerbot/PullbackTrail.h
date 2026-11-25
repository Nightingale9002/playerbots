#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace ai
{
    // Record passed spline vertices, never the untravelled end of an approach.
    // Independent of the server so corners/replans can be tested directly.
    template<class Point> class PullbackTrail
    {
    public:
        static constexpr std::size_t MaxPoints = 1024;

        void Clear()
        {
            walked.clear(); pending.clear(); spline = 0; next = 0;
            returnCursor = std::numeric_limits<std::size_t>::max();
        }
        void Begin(Point const& point) { Clear(); Append(point); }
        std::size_t Size() const { return walked.size(); }

        void Observe(std::uint32_t id, std::vector<Point> const& path, std::size_t reached)
        {
            if (path.empty()) return;
            if (id != spline)
            {
                Finish(path.front());
                pending.assign(path.begin(), path.begin() + std::min(path.size(), MaxPoints));
                spline = id;
                next = 0;
            }
            for (; next < pending.size() && next <= reached; ++next) Append(pending[next]);
        }

        void Finish(Point const& position)
        {
            if (pending.empty() && !walked.empty() && DistanceSq(position, walked.back()) > 0.25f)
                walked.clear();
            if (!pending.empty())
            {
                // A chase replan starts at the old spline's actual position.
                // Recover every passed corner between the last AI tick and it.
                std::size_t segment = 0;
                float best = std::numeric_limits<float>::max();
                for (std::size_t i = next ? next - 1 : 0; i + 1 < pending.size(); ++i)
                {
                    float const distance = SegmentDistanceSq(position, pending[i], pending[i + 1]);
                    if (distance < best) { best = distance; segment = i; }
                }
                if (best <= 0.25f)
                    for (; next <= segment; ++next) Append(pending[next]);
                else if (DistanceSq(position, walked.back()) > 0.25f)
                    walked.clear(); // Missing movement is not evidence of a straight walked segment.
            }
            Append(position);
            pending.clear();
            spline = 0;
            next = 0;
        }

        bool ReturnPath(Point const& position, std::vector<Point>& route)
        {
            route.clear();
            if (walked.size() < 2) return false;
            std::size_t const last = returnCursor == std::numeric_limits<std::size_t>::max()
                ? walked.size() - 1 : std::min(returnCursor + 1, walked.size() - 1);
            float best = std::numeric_limits<float>::max();
            std::size_t lower = 0;
            for (std::size_t i = last; i > 0; --i)
            {
                float const distance = SegmentDistanceSq(position, walked[i - 1], walked[i]);
                if (distance <= best) { best = distance; lower = i - 1; }
            }
            if (best > 0.25f) { walked.clear(); return false; }
            returnCursor = lower;
            route.push_back(position);
            for (std::size_t i = lower + 1; i > 0; --i)
                if (DistanceSq(route.back(), walked[i - 1]) > 0.0001f) route.push_back(walked[i - 1]);
            return route.size() >= 2;
        }

    private:
        static float DistanceSq(Point const& a, Point const& b)
        { float const x = a.x-b.x, y = a.y-b.y, z = a.z-b.z; return x*x+y*y+z*z; }
        static float SegmentDistanceSq(Point const& p, Point const& a, Point const& b)
        {
            float const x = b.x-a.x, y = b.y-a.y, z = b.z-a.z;
            float const length = x*x+y*y+z*z;
            float const t = length > 0 ? std::max(0.0f, std::min(1.0f,
                ((p.x-a.x)*x+(p.y-a.y)*y+(p.z-a.z)*z)/length)) : 0;
            return DistanceSq(p, Point{a.x+t*x, a.y+t*y, a.z+t*z});
        }
        void Append(Point const& point)
        {
            if (!walked.empty() && DistanceSq(walked.back(), point) <= 0.0001f) return;
            // Keep a bounded, continuous suffix, rather than joining across removed corners.
            if (walked.size() == MaxPoints) walked.erase(walked.begin());
            walked.push_back(point);
        }
        std::vector<Point> walked, pending;
        std::uint32_t spline = 0;
        std::size_t next = 0;
        std::size_t returnCursor = std::numeric_limits<std::size_t>::max();
    };
}
