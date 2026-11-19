#pragma once
#include "playerbot/SpreadGeometry.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <tuple>
#include <vector>

// Ground packing: construct real standing positions instead of sampling each
// member independently. A triangular (hexagonal) lattice is the densest
// arrangement of equal disks in the plane; its nearest-neighbour distance is the
// configured separation plus both arrival tolerances, so every pair of slots the
// caller admits is already a legal pair. Two bounded families are tried because
// terrain, walls and line of sight carve holes in different places:
//   - rotations of the lattice around the centre, and
//   - sub-cell translations (half a spacing / half a row height). A lattice
//     translated by a fraction of its cell is still a legal packing, but its
//     rows and columns land in different holes, wall pockets and narrow
//     corridors than any rotation of the centre-anchored lattice.
//
// This header is pure geometry: callers supply the admission predicate that
// snaps the ground height and applies TerrainOK / body clearance / LOS / hazard
// / route checks. No game, database, pathfinding or movement types here.
namespace ai { namespace spread {
    struct LatticeConfig
    {
        // Valid radial band, already shrunk by the arrival tolerance: a slot must
        // satisfy radiusMin <= d-tol and d+tol <= radiusMax.
        float radiusMin = 0;
        float radiusMax = 40;
        float spacing = 13;      // >= separation + 2*arrivalTolerance
        unsigned phases = 3;     // orientations tried
        float phaseStepDeg = 20; // 0, 20, 40 ...
        // Bounded translation phases inside one lattice cell. Four sub-cell
        // offsets are enough to cover the half-cell / half-row ambiguity that
        // centre rotations leave untouched; every extra offset would only
        // subdivide the same cell and multiply routing work.
        unsigned translations = 4;
        float translationStepU = 1.0f; // fraction of spacing (offset = frac*step)
        float translationStepV = 1.0f; // fraction of row height
        std::size_t maxPoints = 2048;  // per layout, before map admission
    };
    // Hard caps: phases*translations is always bounded, and only a bounded number
    // of already-generated layouts may be handed to the solver.
    constexpr unsigned MaxLatticeLayouts = 16;
    constexpr unsigned MaxTrialPools = 8;
    // Two movers may stop arrivalTolerance short/long, so a legal pair needs
    // separation + 2*tolerance between planned slots. The small margin keeps the
    // closed-form comparison in Solve() (d - 2*tol < separation) comfortably false.
    inline float PackSpacing(Rule const& r)
    {
        return r.separation + 2*r.arrivalTolerance + 0.05f;
    }
    // True when every pair in the set satisfies separation and pairDistanceMax.
    // This is the definition of "constructed capacity": counted slots, not area
    // divided by a disk, and not the number of sampled candidate points.
    inline bool PairsSeparated(std::vector<Point> const& points, Rule const& r)
    {
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            if (!std::isfinite(points[i].x) || !std::isfinite(points[i].y) || !std::isfinite(points[i].z))
                return false;
            for (std::size_t j = 0; j < i; ++j)
            {
                float const d = Distance(points[i], points[j]);
                if (!std::isfinite(d) || d - 2*r.arrivalTolerance < r.separation) return false;
                if (r.pairDistanceMax > 0 && d + 2*r.arrivalTolerance >= r.pairDistanceMax) return false;
            }
        }
        return true;
    }
    // A fixed member already occupies real space: slots inside its separation
    // band are not capacity for the movable roster.
    inline bool SeparatedFromFixed(Point const& p, std::vector<Point> const& fixed, Rule const& r)
    {
        for (Point const& q : fixed)
        {
            float const d = Distance(p, q);
            if (!std::isfinite(d) || d - 2*r.arrivalTolerance < r.separation) return false;
            if (r.pairDistanceMax > 0 && d + 2*r.arrivalTolerance >= r.pairDistanceMax) return false;
        }
        return true;
    }
    // Bounded sub-cell translation. All four offsets are distinct rigid
    // translations of the same lattice, so each translated layout keeps the
    // lattice's own pairwise distances while moving its rows/columns relative to
    // the centre-anchored one.
    inline void TranslationOffset(LatticeConfig const& cfg, unsigned t, float& u, float& v)
    {
        unsigned const i = std::min<unsigned>(t, 3u);
        static const float fracU[4] = {0.0f, 0.5f, 0.0f, 0.5f};
        static const float fracV[4] = {0.0f, 0.0f, 0.5f, 0.5f};
        u = fracU[i]*cfg.translationStepU*cfg.spacing;
        v = fracV[i]*cfg.translationStepV*cfg.spacing*0.8660254037844386f;
    }
    // One triangular-lattice phase inside the radial annulus, rotated by angle and
    // translated by (uOffset, vOffset) along the lattice axes. Rows are
    // spacing*sqrt(3)/2 apart and alternate rows shift by spacing/2.
    inline std::vector<Point> LatticePhase(Point const& center, LatticeConfig const& cfg, float angle,
        float uOffset = 0, float vOffset = 0)
    {
        std::vector<Point> points;
        if (!(cfg.spacing > 0) || !(cfg.radiusMax >= 0) || cfg.radiusMax <= cfg.radiusMin) return points;
        float const rowStep = cfg.spacing*0.8660254037844386f;
        float const dx = std::cos(angle), dy = std::sin(angle);
        int const rows = int(std::ceil(cfg.radiusMax/rowStep)) + 1;
        int const cols = int(std::ceil(cfg.radiusMax/cfg.spacing)) + 1;
        for (int row = -rows; row <= rows; ++row)
        {
            float const v = row*rowStep + vOffset;
            float const u0 = (row & 1) ? 0.5f*cfg.spacing : 0.0f;
            for (int col = -cols; col <= cols; ++col)
            {
                float const u = u0 + col*cfg.spacing + uOffset;
                float const x = center.x + u*dx - v*dy;
                float const y = center.y + u*dy + v*dx;
                float const ox = x - center.x, oy = y - center.y;
                float const d = std::sqrt(ox*ox + oy*oy);
                if (d < cfg.radiusMin || d > cfg.radiusMax) continue;
                if (points.size() >= cfg.maxPoints) return points;
                Point p;
                p.x = x; p.y = y; p.z = center.z; p.footprint = 0; p.tag = 0;
                points.push_back(p);
            }
        }
        return points;
    }
    struct PackedSlot
    {
        Point point;
        unsigned phase = 0;
        unsigned translation = 0;
        float angle = 0;
    };
    struct PackResult
    {
        std::vector<PackedSlot> slots;                    // greedy union, pairwise separated
        std::vector<std::vector<PackedSlot>> layoutSlots; // admitted slots per layout
        unsigned phases = 0;
        unsigned translations = 0;
        unsigned layouts = 0;
        std::size_t generated = 0;      // lattice points attempted in all layouts
        std::size_t admitted = 0;       // passed the caller's world predicate
        unsigned chosenPhase = 0;       // best individual layout (audit)
        unsigned chosenTranslation = 0;
        unsigned chosenLayout = 0;
        float chosenAngleDeg = 0;
        std::vector<std::size_t> phaseAdmitted;   // per rotation, summed over translations
        std::vector<std::size_t> layoutAdmitted;  // per layout
    };
    // Greedy merge of the admitted layouts in the given order. A point joins the
    // pool only when it keeps PackSpacing from every accepted point, so the pool
    // stays a genuine constructed packing rather than a union of overlapping
    // samples.
    inline std::vector<PackedSlot> MergeLayouts(std::vector<std::vector<PackedSlot>> const& layouts,
        std::vector<unsigned> const& order, float spacing)
    {
        std::vector<PackedSlot> slots;
        for (unsigned layout : order)
        {
            if (layout >= layouts.size()) continue;
            for (PackedSlot const& s : layouts[layout])
            {
                bool keep = true;
                for (PackedSlot const& kept : slots)
                    // The 0.01 slack only absorbs float rounding in sqrt(); the
                    // configured 0.05 pitch margin keeps the closed-form Solve()
                    // separation test (d - 2*tol < separation) satisfied.
                    if (Distance(kept.point, s.point) + 0.01f < spacing) { keep = false; break; }
                if (keep) slots.push_back(s);
            }
        }
        return slots;
    }
    // Generate every bounded layout, let the caller admit/snap each point, then
    // build the greedy union in best-layout-first order. Layouts are also kept
    // separately: the union can drop a legal slot because it conflicts with a
    // point from an earlier layout, so the union is not a superset of every
    // single layout and a failed match on it is not a statement about all of them.
    template<class Admit>
    inline PackResult BuildPackedSlots(Point const& center, LatticeConfig const& cfg, Admit&& admit)
    {
        PackResult result;
        result.phases = cfg.phases ? std::min<unsigned>(cfg.phases, MaxLatticeLayouts) : 1;
        unsigned const maxTranslations = std::max<unsigned>(1, MaxLatticeLayouts/result.phases);
        result.translations = cfg.translations ? std::min<unsigned>(cfg.translations, maxTranslations) : 1;
        result.layouts = result.phases*result.translations;
        result.phaseAdmitted.assign(result.phases, 0);
        result.layoutAdmitted.assign(result.layouts, 0);
        result.layoutSlots.resize(result.layouts);
        for (unsigned k = 0; k < result.phases; ++k)
        {
            float const angle = cfg.phaseStepDeg*Pi/180.0f*k;
            for (unsigned t = 0; t < result.translations; ++t)
            {
                unsigned const layout = k*result.translations + t;
                float u = 0, v = 0;
                TranslationOffset(cfg, t, u, v);
                std::vector<Point> const points = LatticePhase(center, cfg, angle, u, v);
                result.generated += points.size();
                for (Point p : points)
                {
                    if (!admit(p)) continue;
                    ++result.admitted;
                    ++result.phaseAdmitted[k];
                    ++result.layoutAdmitted[layout];
                    result.layoutSlots[layout].push_back({p, k, t, angle});
                }
            }
        }
        unsigned best = 0;
        for (unsigned l = 1; l < result.layouts; ++l)
            if (result.layoutSlots[l].size() > result.layoutSlots[best].size()) best = l;
        result.chosenLayout = best;
        result.chosenPhase = best/result.translations;
        result.chosenTranslation = best%result.translations;
        result.chosenAngleDeg = cfg.phaseStepDeg*result.chosenPhase;
        std::vector<unsigned> order;
        order.push_back(best);
        std::vector<unsigned> rest;
        for (unsigned l = 0; l < result.layouts; ++l)
            if (l != best) rest.push_back(l);
        std::stable_sort(rest.begin(), rest.end(), [&](unsigned a, unsigned b)
            { return result.layoutSlots[a].size() > result.layoutSlots[b].size(); });
        order.insert(order.end(), rest.begin(), rest.end());
        result.slots = MergeLayouts(result.layoutSlots, order, cfg.spacing);
        return result;
    }
    inline std::vector<Point> SlotPoints(std::vector<PackedSlot> const& slots)
    {
        std::vector<Point> points;
        points.reserve(slots.size());
        for (PackedSlot const& s : slots) points.push_back(s.point);
        return points;
    }
    inline bool SamePoints(std::vector<Point> const& a, std::vector<Point> const& b)
    {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].z != b[i].z) return false;
        return true;
    }
    // Candidate pools for the solver, bounded and best-capacity first:
    //   0 = greedy union of every admitted layout (the previous single-pool
    //       construction; maximum constructed capacity),
    //   1.. = individual layouts by admitted slot count. These are reusable
    //       generated layouts, not new generation and not new budgets.
    inline std::vector<std::vector<Point>> PackTrialPools(PackResult const& packed,
        unsigned maxPools = MaxTrialPools)
    {
        std::vector<std::vector<Point>> pools;
        pools.push_back(SlotPoints(packed.slots)); // always one pool, even if empty
        unsigned const limit = std::max<unsigned>(1, std::min(maxPools, MaxTrialPools));
        std::vector<unsigned> order;
        for (unsigned l = 0; l < packed.layoutSlots.size(); ++l)
            if (!packed.layoutSlots[l].empty()) order.push_back(l);
        std::stable_sort(order.begin(), order.end(), [&](unsigned a, unsigned b)
            { return packed.layoutSlots[a].size() > packed.layoutSlots[b].size(); });
        for (unsigned l : order)
        {
            if (pools.size() >= limit) break;
            std::vector<Point> points = SlotPoints(packed.layoutSlots[l]);
            bool duplicate = false;
            for (auto const& existing : pools)
                if (SamePoints(existing, points)) { duplicate = true; break; }
            if (!duplicate) pools.push_back(std::move(points));
        }
        return pools;
    }
    // One configured search budget covers every trial layout. Each pool may spend
    // a fair share of what is left and unused budget flows to the next pool, so
    // trying N layouts never multiplies the total search cost.
    inline std::size_t PoolAttemptBudget(std::size_t remaining, unsigned poolsLeft)
    {
        if (!remaining || !poolsLeft) return 0;
        return std::max<std::size_t>(1, remaining/poolsLeft);
    }
    struct TrialOutcome
    {
        Result result;
        unsigned pool = 0;     // pool that solved, or the last attempted pool
        unsigned attempts = 0;
        std::size_t visited = 0; // probes spent by all attempts together
        std::size_t budget = 0;
        bool budgetExhausted = false; // at least one attempt was inconclusive
        std::vector<Status> status;
        std::vector<std::size_t> visitedPerPool;
        std::vector<std::size_t> budgetPerPool;
    };
    // Try the already-generated pools in order under one shared budget. A pool
    // that returns NoSolution does not prove the other constructions impossible,
    // so the next pool still runs (the individual layouts are not subsets of the
    // greedy union). An inconclusive BudgetExceeded attempt is never flattened
    // into a completed NoSolution: the aggregate status keeps it visible.
    template<class SolvePool>
    inline TrialOutcome SolveTrials(unsigned poolCount, std::size_t totalBudget, SolvePool&& solvePool)
    {
        TrialOutcome out;
        out.budget = totalBudget;
        unsigned const count = std::min<unsigned>(poolCount, MaxTrialPools);
        std::size_t remaining = totalBudget;
        Status last = Status::NoSolution;
        bool invalid = false;
        for (unsigned p = 0; p < count; ++p)
        {
            std::size_t const share = PoolAttemptBudget(remaining, count - p);
            if (!share) break;
            Result r = solvePool(p, share);
            ++out.attempts;
            out.status.push_back(r.status);
            out.visitedPerPool.push_back(r.visited);
            out.budgetPerPool.push_back(share);
            out.visited += r.visited;
            remaining -= std::min(remaining, r.visited);
            out.pool = p;
            if (r.status == Status::Solved)
            {
                out.result = std::move(r);
                out.result.visited = out.visited;
                return out;
            }
            last = r.status;
            if (r.status == Status::BudgetExceeded) out.budgetExhausted = true;
            if (r.status == Status::InvalidRule) invalid = true;
        }
        out.result.visited = out.visited;
        if (count == 1)
            out.result.status = last; // single-pool semantics are unchanged
        else if (invalid)
            out.result.status = Status::InvalidRule;
        else if (out.budgetExhausted)
            out.result.status = Status::BudgetExceeded; // not proven impossible
        else
            out.result.status = Status::NoSolution;     // every tried pool completed
        return out;
    }
    // Ring formations (Maiden): one radius, equal angles, finite phases. A layout
    // is always ONE radius; layouts are never merged across radii, so a gap on one
    // ring can never be filled from a different ring and counted as capacity.
    struct RingConfig
    {
        float radiusMin = 0;        // already shrunk by the arrival tolerance
        float radiusMax = 40;
        float preferredRadius = 0;  // tried first when inside the band
        float spacing = 13;         // required chord (PackSpacing)
        unsigned phases = 3;        // rotations inside one slot step
        std::size_t maxPoints = 256;
    };
    struct RingLayout
    {
        std::vector<Point> slots;
        float radius = 0;
        unsigned phase = 0;
    };
    struct RingResult
    {
        std::vector<RingLayout> layouts; // each = one radius + one phase
        std::vector<float> radii;
        std::size_t generated = 0, admitted = 0;
        unsigned chosen = 0;
        float chosenRadius = 0;
        unsigned chosenPhase = 0;
    };
    inline unsigned RingSlotCount(float radius, float spacing)
    {
        if (!(radius > 0) || !(spacing > 0)) return 1;
        unsigned n = 1;
        for (unsigned k = 2; k <= 64; ++k)
        {
            if (2*radius*std::sin(Pi/float(k)) + 0.001f < spacing) break;
            n = k;
        }
        return n;
    }
    template<class Admit>
    inline RingResult BuildRingLayouts(Point const& center, RingConfig const& cfg, Admit&& admit)
    {
        RingResult result;
        if (!(cfg.radiusMax > cfg.radiusMin) || !(cfg.spacing > 0)) return result;
        auto addRadius = [&](float r)
        {
            if (r < cfg.radiusMin || r > cfg.radiusMax) return;
            for (float existing : result.radii)
                if (std::fabs(existing-r) < 0.05f) return;
            result.radii.push_back(r);
        };
        addRadius(cfg.preferredRadius);
        // Bounds validate the fixed encounter radius; no other radius is tried.

        for (float radius : result.radii)
        {
            unsigned const slots = std::min<unsigned>(RingSlotCount(radius, cfg.spacing), 64);
            float const step = 2*Pi/float(slots);
            for (unsigned phase = 0; phase < cfg.phases; ++phase)
            {
                RingLayout layout;
                layout.radius = radius;
                layout.phase = phase;
                float const offset = step*float(phase)/float(cfg.phases);
                for (unsigned k = 0; k < slots && layout.slots.size() < cfg.maxPoints; ++k)
                {
                    float const angle = offset + step*float(k);
                    Point p;
                    p.x = center.x + radius*std::cos(angle);
                    p.y = center.y + radius*std::sin(angle);
                    p.z = center.z;
                    ++result.generated;
                    if (!admit(p)) continue;
                    ++result.admitted;
                    layout.slots.push_back(p);
                }
                result.layouts.push_back(std::move(layout));
            }
        }
        for (std::size_t i = 0; i < result.layouts.size(); ++i)
        {
            if (result.layouts[i].slots.size() > result.layouts[result.chosen].slots.size())
                result.chosen = unsigned(i);
        }
        if (!result.layouts.empty())
        {
            result.chosenRadius = result.layouts[result.chosen].radius;
            result.chosenPhase = result.layouts[result.chosen].phase;
        }
        return result;
    }
    // Each trial is one radius and phase. Prefer the configured radius before
    // widening the ring: a larger capacity alone does not imply healer coverage.
    inline std::vector<std::vector<Point>> RingTrialPools(RingResult const& rings, unsigned maxPools = 4,
        std::vector<unsigned>* layoutIds = nullptr)
    {
        if (layoutIds) layoutIds->clear();
        std::vector<unsigned> order;
        for (unsigned i = 0; i < rings.layouts.size(); ++i)
            if (!rings.layouts[i].slots.empty()) order.push_back(i);
        std::vector<std::vector<Point>> pools;
        unsigned const limit = std::max<unsigned>(1, std::min(maxPools, MaxTrialPools));
        for (unsigned i : order)
        {
            if (pools.size() >= limit) break;
            pools.push_back(rings.layouts[i].slots);
            if (layoutIds) layoutIds->push_back(i);
        }
        if (pools.empty()) pools.push_back({});
        return pools;
    }
    inline unsigned RingCapacity(RingResult const& rings)
    {
        unsigned best = 0;
        for (RingLayout const& layout : rings.layouts)
            best = std::max<unsigned>(best, unsigned(layout.slots.size()));
        return best;
    }
} }
