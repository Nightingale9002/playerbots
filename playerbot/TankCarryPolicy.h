#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace ai::tankcarry
{
    constexpr float Pi = 3.14159265358979323846f;
    constexpr float MaxStep = 5.0f;

    struct Point { float x = 0, y = 0, z = 0; };
    enum class Progress { Ready, Moving, Threat };

    struct ThreatSample { std::uint64_t enemy = 0; };

    // No server objects: the same lifecycle is exercised by the standalone test.
    struct State
    {
        std::uint32_t spline = 0;
        bool needsThreat = false;
        std::uint32_t threatSequence = 0;
        bool threatDeferred = false;
        std::uint64_t actor = 0;
        std::uint32_t map = 0, instance = 0;
        std::vector<ThreatSample> threatBaseline;
    };

    struct Observation
    {
        std::uint32_t spline = 0;
        bool finalized = true;
        bool completed = false;
        bool owned = false;
        bool canRequest = true;
    };

    inline Progress Advance(State& state, Observation const& observed, std::uint32_t sequence,
        bool requiresThreatBeat = true, bool threatSecured = true)
    {
        if (state.spline)
        {
            if (state.spline != observed.spline || (!observed.finalized && !observed.owned))
            {
                state = State();
                return Progress::Ready;
            }
            if (!observed.finalized)
                return Progress::Moving;
            // Finalized also means interrupted; only natural arrival starts a threat beat.
            if (!observed.completed)
            {
                state = State();
                return Progress::Ready;
            }
            state.spline = 0;
            state.needsThreat = true;
            state.threatSequence = sequence;
            state.threatDeferred = !observed.canRequest;
            if (requiresThreatBeat) return Progress::Threat;
        }
        if (!state.needsThreat)
            return Progress::Ready;
        if (!observed.canRequest || (requiresThreatBeat && state.threatDeferred))
        {
            // Casts made while a mechanic owns movement cannot pay for our next step.
            state.threatSequence = sequence;
            state.threatDeferred = !observed.canRequest;
            return Progress::Threat;
        }
        if (!threatSecured || (requiresThreatBeat && sequence == state.threatSequence))
            return Progress::Threat;
        state.needsThreat = false;
        state.threatSequence = sequence;
        state.threatDeferred = false;
        return Progress::Ready;
    }

    inline float Normalize(float angle)
    {
        angle = std::fmod(angle, 2.0f * Pi);
        return angle < 0 ? angle + 2.0f * Pi : angle;
    }

    inline float Turn(float a, float b)
    {
        return std::fabs(std::remainder(a - b, 2.0f * Pi));
    }

    template<class PointT> inline bool Finite(PointT const& point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    }

    template<class PointT> inline float Distance(PointT const& a, PointT const& b)
    {
        float const x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
        return std::sqrt(x * x + y * y + z * z);
    }

    template<class PointT> inline float PathLength(std::vector<PointT> const& path)
    {
        float length = 0;
        for (std::size_t i = 0; i < path.size(); ++i)
        {
            if (!Finite(path[i]))
                return std::numeric_limits<float>::infinity();
            if (i) length += Distance(path[i - 1], path[i]);
        }
        return length;
    }

    // Interpolate only on an already checked segment; never replace a bend by a shortcut.
    template<class PointT> inline std::vector<PointT> ShortPrefix(
        std::vector<PointT> const& path, float limit = MaxStep)
    {
        std::vector<PointT> result;
        if (path.size() < 2 || !std::isfinite(limit) || limit <= 0 || !std::isfinite(PathLength(path)))
            return result;
        float remaining = std::min(limit, MaxStep);
        result.push_back(path.front());
        for (std::size_t i = 1; i < path.size() && remaining > 0.0001f; ++i)
        {
            float const length = Distance(path[i - 1], path[i]);
            if (length <= 0.0001f) continue;
            if (length <= remaining)
            {
                result.push_back(path[i]);
                remaining -= length;
            }
            else
            {
                float const fraction = remaining / length;
                PointT end = path[i - 1];
                end.x += (path[i].x - end.x) * fraction;
                end.y += (path[i].y - end.y) * fraction;
                end.z += (path[i].z - end.z) * fraction;
                result.push_back(end);
                break;
            }
        }
        return result.size() >= 2 ? result : std::vector<PointT>();
    }

    inline std::array<Point, 3> Samples(std::vector<Point> const& path)
    {
        std::array<Point, 3> result{{path.front(), path.front(), path.back()}};
        float remaining = PathLength(path) * 0.5f;
        for (std::size_t i = 1; i < path.size(); ++i)
        {
            float const length = Distance(path[i - 1], path[i]);
            if (length < remaining) { remaining -= length; continue; }
            if (length > 0.0001f)
            {
                float const fraction = remaining / length;
                result[1] = {path[i - 1].x + (path[i].x - path[i - 1].x) * fraction,
                    path[i - 1].y + (path[i].y - path[i - 1].y) * fraction,
                    path[i - 1].z + (path[i].z - path[i - 1].z) * fraction};
            }
            break;
        }
        return result;
    }

    inline bool InFront(Point const& from, Point const& threat, float facing)
    {
        float const x = threat.x - from.x, y = threat.y - from.y;
        float const distance = std::sqrt(x * x + y * y);
        return x * std::cos(facing) + y * std::sin(facing) >= -0.00001f * std::max(1.0f, distance);
    }

    inline bool RequiresBackward(std::vector<Point> const& path, float facing)
    {
        for (std::size_t i = 1; i < path.size(); ++i)
        {
            float const x = path[i].x - path[i - 1].x, y = path[i].y - path[i - 1].y;
            float const length = std::sqrt(x * x + y * y);
            if (length > 0.0001f && x * std::cos(facing) + y * std::sin(facing) < -0.001f * length)
                return true;
        }
        return false;
    }

    struct Facing
    {
        float orientation = 0;
        std::size_t minimumCoverage = 0, totalCoverage = 0;
    };

    inline Facing ChooseFacing(std::vector<Point> const& path, std::vector<Point> const& threats,
        float currentFacing, Point const* preferred = nullptr)
    {
        Facing best;
        best.orientation = Normalize(currentFacing);
        if (path.size() < 2 || !std::isfinite(PathLength(path))) return best;
        auto const samples = Samples(path);
        float preferredFacing = best.orientation;
        if (threats.empty())
        {
            if (preferred && Finite(*preferred) && Distance(samples[1], *preferred) > 0.0001f)
                preferredFacing = Normalize(std::atan2(preferred->y - samples[1].y, preferred->x - samples[1].x));
            if (!RequiresBackward(path, preferredFacing))
            {
                best.orientation = preferredFacing;
                return best;
            }
        }

        std::vector<float> candidates{preferredFacing};
        float movement = preferredFacing;
        bool firstSegment = true;
        for (std::size_t i = 1; i < path.size(); ++i)
        {
            float const x = path[i].x - path[i - 1].x, y = path[i].y - path[i - 1].y;
            if (x * x + y * y <= 0.00000001f) continue;
            float const heading = std::atan2(y, x);
            if (firstSegment)
            {
                movement = heading;
                // Some bent routes have no single legal facing. Begin along
                // the first leg; the core resolves preferred facing per segment.
                best.orientation = Normalize(heading);
                firstSegment = false;
            }
            candidates.push_back(Normalize(heading));
            candidates.push_back(Normalize(heading + Pi * 0.5f));
            candidates.push_back(Normalize(heading - Pi * 0.5f));
        }
        if (firstSegment) return best;
        for (Point const& sample : samples)
            for (Point const& threat : threats)
            {
                float const angle = std::atan2(threat.y - sample.y, threat.x - sample.x);
                candidates.push_back(Normalize(angle));
                candidates.push_back(Normalize(angle - Pi * 0.5f));
                candidates.push_back(Normalize(angle + Pi * 0.5f));
            }
        std::sort(candidates.begin(), candidates.end());
        candidates.erase(std::unique(candidates.begin(), candidates.end(), [](float a, float b)
            { return std::fabs(a - b) < 0.000001f; }), candidates.end());
        // Coverage is constant between consecutive half-plane boundaries. Include those
        // intervals as well as exact boundaries, including the interval crossing zero.
        std::size_t const count = candidates.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            float const next = candidates[(i + 1) % count] + (i + 1 == count ? 2.0f * Pi : 0);
            candidates.push_back(Normalize((candidates[i] + next) * 0.5f));
        }

        float bestTurn = std::numeric_limits<float>::infinity();
        float bestSide = std::numeric_limits<float>::infinity();
        for (float const facing : candidates)
        {
            if (RequiresBackward(path, facing)) continue;
            std::size_t minimum = threats.size(), total = 0;
            for (Point const& sample : samples)
            {
                std::size_t covered = 0;
                for (Point const& threat : threats)
                    if (InFront(sample, threat, facing)) ++covered;
                minimum = std::min(minimum, covered);
                total += covered;
            }
            float const turn = Turn(facing, preferredFacing);
            float const side = std::fabs(std::cos(facing - movement));
            if (minimum < best.minimumCoverage || (minimum == best.minimumCoverage && total < best.totalCoverage)) continue;
            if (minimum == best.minimumCoverage && total == best.totalCoverage
                && (side > bestSide + 0.00001f
                    || (std::fabs(side - bestSide) <= 0.00001f && turn >= bestTurn - 0.00001f))) continue;
            best.orientation = facing;
            best.minimumCoverage = minimum;
            best.totalCoverage = total;
            bestTurn = turn;
            bestSide = side;
        }
        return best;
    }
}
