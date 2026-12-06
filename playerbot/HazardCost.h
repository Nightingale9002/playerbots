#pragma once
// Generic hazard cost evaluator (first version).
//
// The hazard layer answers "what will this route cost?", not "is it safe?".
// It takes the raw hazard snapshot and an inside predicate, samples the actual
// native path every 0.5 yard, and returns expected/upper-bound damage plus the
// per-spell breakdown. The caller (path selection or encounter strategy)
// decides whether the price is acceptable.
//
// Deliberate first-version boundaries:
// - Only spells with a known damage rule are priced; unknown rules set
//   Result::unknown and are never silently treated as zero.
// - Hard mechanics set Result::hardConflict; the endpoint must be legal.
// - Moving hazards, warning-only zones and post-leave DoT are left for later
//   unless represented by the rule's lingering field.
// - This header is pure (no game headers) so it can be exercised offline.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace hazardcost
{
    struct Point
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    using Path = std::vector<Point>;

    enum class Effect
    {
        Periodic,
        Instant
    };

    struct DamageRule
    {
        uint32_t spell = 0;
        Effect effect = Effect::Periodic;
        float perHit = 0.0f;       // observed/expected damage per hit
        float interval = 3.0f;     // seconds between periodic hits
        float firstDelay = 0.0f;   // seconds from activation to first hit/explosion
        float lingering = 0.0f;    // seconds of post-leave DoT (same interval/perHit)
        bool known = true;         // false: do not price
        bool phaseKnown = true;    // false: return expected + conservative upper bound
    };

    struct HazardView
    {
        uint32_t spell = 0;
        uint32_t source = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float radius = 0.0f;
        bool hard = false;
        float activateAt = 0.0f;   // absolute seconds
        float expireAt = 1.0e9f;
        uint32_t id = 0;           // opaque caller index (adapter maps back to the raw hazard)
    };

    using Inside = std::function<bool(HazardView const&, Point const&)>;

    inline bool InsideCircle(HazardView const& hazard, Point const& point)
    {
        float const dx = point.x - hazard.x;
        float const dy = point.y - hazard.y;
        return dx * dx + dy * dy <= hazard.radius * hazard.radius;
    }

    struct Exposure
    {
        uint32_t spell = 0;
        uint32_t source = 0;
        int hits = 0;
        float damage = 0.0f;
        float timeInside = 0.0f;
        float lingeringDamage = 0.0f;
    };

    struct Result
    {
        float expectedDamage = 0.0f;
        float upperDamage = 0.0f;
        float timeInside = 0.0f;
        std::vector<Exposure> exposures;
        bool endpointSafe = true;
        bool hardConflict = false;
        bool unknown = false;

        bool legal() const { return endpointSafe && !hardConflict && !unknown; }
        float cost() const { return upperDamage; }
    };

    struct Options
    {
        float sampleStep = 0.5f;
        float safety = 1.0f;       // applied once to the totals
    };

    struct Candidate
    {
        Path path;
        float speed = 7.0f;
    };

    struct Selection
    {
        bool found = false;        // a legal candidate was found
        std::size_t index = 0;
        Result result;
        bool complete = true;      // false: budget stopped the comparison
        int evaluated = 0;
    };

    namespace detail
    {
        inline float SegmentLength(Point const& a, Point const& b)
        {
            float const dx = b.x - a.x;
            float const dy = b.y - a.y;
            float const dz = b.z - a.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        }

        inline float PathLength(Path const& path)
        {
            float total = 0.0f;
            for (std::size_t i = 1; i < path.size(); ++i)
                total += SegmentLength(path[i - 1], path[i]);
            return total;
        }

        inline Point At(Path const& path, float distance)
        {
            if (path.empty())
                return Point{};
            if (distance <= 0.0f)
                return path.front();
            float total = 0.0f;
            for (std::size_t i = 1; i < path.size(); ++i)
            {
                float const length = SegmentLength(path[i - 1], path[i]);
                if (total + length >= distance)
                {
                    float const t = length > 0.0f ? (distance - total) / length : 0.0f;
                    return Point{path[i - 1].x + (path[i].x - path[i - 1].x) * t,
                                 path[i - 1].y + (path[i].y - path[i - 1].y) * t,
                                 path[i - 1].z + (path[i].z - path[i - 1].z) * t};
                }
                total += length;
            }
            return path.back();
        }

        inline DamageRule const* RuleFor(std::vector<DamageRule> const& rules, uint32_t spell)
        {
            for (auto const& rule : rules)
                if (rule.spell == spell)
                    return &rule;
            return nullptr;
        }
    }

    // Evaluate one actual path against a hazard snapshot.
    // `startTime` is the absolute time at the path start; hazard windows are absolute.
    inline Result EvaluatePath(Path const& path, float speed, float startTime,
        std::vector<HazardView> const& hazards, std::vector<DamageRule> const& rules,
        Inside const& inside = Inside{}, Options const& options = Options{})
    {
        Result result;
        if (path.size() < 2 || speed <= 0.0f)
        {
            result.unknown = true;
            return result;
        }

        Inside test = inside ? inside : InsideCircle;
        float const length = detail::PathLength(path);
        float const duration = length / speed;
        float const step = options.sampleStep > 0.0f ? options.sampleStep : 0.5f;
        unsigned const samples = std::max(1u, unsigned(std::ceil(length / step)));

        struct Interval
        {
            float from = 0.0f;
            float to = 0.0f;
        };
        std::vector<std::vector<Interval>> intervals(hazards.size());
        std::vector<char> wasInside(hazards.size(), 0);

        for (unsigned s = 0; s <= samples; ++s)
        {
            float const distance = length * float(s) / float(samples);
            float const time = startTime + distance / speed;
            Point const point = detail::At(path, distance);
            for (std::size_t h = 0; h < hazards.size(); ++h)
            {
                HazardView const& zone = hazards[h];
                bool const active = time >= zone.activateAt && time <= zone.expireAt;
                if (!active || !test(zone, point))
                {
                    wasInside[h] = 0;
                    continue;
                }
                auto& list = intervals[h];
                if (!wasInside[h])
                    list.push_back({time, time});
                else
                    list.back().to = time;
                wasInside[h] = 1;
            }
        }

        float const endTime = startTime + duration;
        Point const endPoint = detail::At(path, length);
        for (std::size_t h = 0; h < hazards.size(); ++h)
        {
            HazardView const& zone = hazards[h];
            bool const active = endTime >= zone.activateAt && endTime <= zone.expireAt;
            if (active && test(zone, endPoint))
                result.endpointSafe = false;
            if (zone.hard)
                result.hardConflict = true;
            DamageRule const* rule = detail::RuleFor(rules, zone.spell);
            if (!rule || !rule->known)
                result.unknown = true;
        }

        for (std::size_t h = 0; h < hazards.size(); ++h)
        {
            HazardView const& zone = hazards[h];
            DamageRule const* rule = detail::RuleFor(rules, zone.spell);
            if (!rule || !rule->known)
                continue;

            float expected = 0.0f;
            float upper = 0.0f;
            float timeInside = 0.0f;
            float lingeringDamage = 0.0f;
            int hits = 0;

            for (auto const& interval : intervals[h])
            {
                float const from = interval.from;
                float const to = interval.to;
                timeInside += std::max(0.0f, to - from);

                if (rule->effect == Effect::Instant)
                {
                    float const hitAt = zone.activateAt + rule->firstDelay;
                    if (hitAt >= from - 1.0e-4f && hitAt <= to + 1.0e-4f)
                    {
                        ++hits;
                        expected += rule->perHit;
                        upper += rule->perHit;
                    }
                    continue;
                }

                if (rule->phaseKnown)
                {
                    float const base = zone.activateAt + rule->firstDelay;
                    if (to >= base)
                    {
                        int const k0 = int(std::ceil((from - base) / rule->interval - 1.0e-4f));
                        int const k1 = int(std::floor((to - base) / rule->interval + 1.0e-4f));
                        int const first = std::max(0, k0);
                        if (k1 >= first)
                        {
                            int const count = k1 - first + 1;
                            hits += count;
                            expected += float(count) * rule->perHit;
                            upper += float(count) * rule->perHit;
                        }
                    }
                }
                else
                {
                    float const span = std::max(0.0f, to - from);
                    expected += (span / rule->interval) * rule->perHit;
                    upper += (std::floor(span / rule->interval) + 1.0f) * rule->perHit;
                }

                if (rule->lingering > 0.0f)
                    lingeringDamage += (rule->lingering / rule->interval) * rule->perHit;
            }

            Exposure exposure;
            exposure.spell = zone.spell;
            exposure.source = zone.source;
            exposure.hits = hits;
            exposure.damage = expected;
            exposure.timeInside = timeInside;
            exposure.lingeringDamage = lingeringDamage;
            result.exposures.push_back(exposure);
            result.expectedDamage += expected + lingeringDamage;
            result.upperDamage += upper + lingeringDamage;
            result.timeInside += timeInside;
        }

        if (options.safety > 0.0f)
        {
            result.expectedDamage *= options.safety;
            result.upperDamage *= options.safety;
        }
        return result;
    }

    // Compare candidate routes by conservative damage, then by length.
    // A budget-limited comparison reports "complete=false" (not "no route").
    // If no candidate is legal, the best overall is returned with found=false
    // so the caller can decide to wait or relax a constraint explicitly.
    inline Selection ChooseBest(std::vector<Candidate> const& candidates,
        std::vector<HazardView> const& hazards, std::vector<DamageRule> const& rules,
        Inside const& inside = Inside{}, Options const& options = Options{},
        int maxCandidates = 0)
    {
        Selection best;
        Selection any;
        bool haveLegal = false;
        bool haveAny = false;
        float bestCost = 0.0f;
        float bestLength = 0.0f;
        float anyCost = 0.0f;
        float anyLength = 0.0f;

        int const limit = maxCandidates > 0
            ? std::min<int>(maxCandidates, int(candidates.size()))
            : int(candidates.size());

        for (int i = 0; i < limit; ++i)
        {
            Candidate const& candidate = candidates[std::size_t(i)];
            Result result = EvaluatePath(candidate.path, candidate.speed, 0.0f, hazards, rules, inside, options);
            ++best.evaluated;
            float const length = detail::PathLength(candidate.path);
            float const cost = result.cost() + 0.05f * length;
            if (!haveAny || cost < anyCost || (cost == anyCost && length < anyLength))
            {
                haveAny = true;
                anyCost = cost;
                anyLength = length;
                any.index = std::size_t(i);
                any.result = result;
            }
            if (result.legal() && (!haveLegal || cost < bestCost || (cost == bestCost && length < bestLength)))
            {
                haveLegal = true;
                bestCost = cost;
                bestLength = length;
                best.index = std::size_t(i);
                best.result = result;
            }
        }

        best.complete = limit >= int(candidates.size());
        if (haveLegal)
        {
            best.found = true;
            return best;
        }
        best.found = false;
        best.index = any.index;
        best.result = any.result;
        return best;
    }
}
