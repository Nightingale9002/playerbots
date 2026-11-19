#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// Geometry only: callers supply terrain/LOS/path-validated candidates.
// No boss entries, classes, database access, movement or combat side effects.
namespace ai { namespace spread {
    constexpr float Pi = 3.14159265358979323846f;
    struct Point { float x = 0, y = 0, z = 0, footprint = 0; unsigned tag = 0; };
    struct Rule
    {
        float radiusMin = 0, radiusMax = 40;
        float separation = 0, bounceDistance = 0;
        bool distanceMode = false, angularMode = false;
        float coneAngle = 0, coneRange = 0;
        unsigned maxAffected = 1;
        float pairDistanceMax = 0;
        float arrivalTolerance = 0.5f;
        bool allowCoincident = false; // explicit permission to share an identical slot
        unsigned maxCoincident = 2;
    };
    inline float Distance(Point const& a, Point const& b)
    {
        float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
        return std::sqrt(x*x+y*y+z*z);
    }
    inline bool ValidRule(Rule const& r)
    {
        return std::isfinite(r.radiusMin) && std::isfinite(r.radiusMax)
            && std::isfinite(r.separation) && std::isfinite(r.bounceDistance)
            && std::isfinite(r.coneAngle) && std::isfinite(r.coneRange)
            && std::isfinite(r.pairDistanceMax) && std::isfinite(r.arrivalTolerance)
            && r.radiusMin >= 0 && r.radiusMax > r.radiusMin
            && r.arrivalTolerance >= 0 && r.separation >= 0 && r.bounceDistance >= 0
            && r.pairDistanceMax >= 0
            && (!r.allowCoincident || r.maxCoincident>0)
            && (r.distanceMode || r.angularMode)
            && (!r.distanceMode || r.separation > r.bounceDistance + 1.0f)
            && (!r.angularMode || (r.coneAngle > 0 && r.coneAngle <= 2*Pi
                && r.coneRange > 0 && r.maxAffected > 0));
    }
    inline bool InRange(Point const& p, Point const& center, Rule const& r)
    {
        float const d=Distance(p,center);
        return std::isfinite(d) && std::isfinite(p.footprint) && p.footprint >= 0
            && d-r.arrivalTolerance >= r.radiusMin && d+r.arrivalTolerance <= r.radiusMax;
    }
    inline float Normalize(float a)
    {
        a=std::fmod(a,2*Pi);
        return a < 0 ? a+2*Pi : a;
    }
    // A character's disk expands the directions of cones that can hit it.
    // Closed interval endpoints count as a hit; check every interval start,
    // including wrap-around. Fixed angular buckets would miss boundary hits.
    inline unsigned MaxConeHits(std::vector<Point> const& points, Point const& center, Rule const& r)
    {
        struct Interval { float start, width; };
        std::vector<Interval> intervals;
        unsigned always=0;
        for (Point const& p:points)
        {
            float const dx=p.x-center.x, dy=p.y-center.y;
            float const d=std::sqrt(dx*dx+dy*dy);
            float const body=p.footprint+r.arrivalTolerance;
            if (d-body > r.coneRange) continue;
            if (d <= body || r.coneAngle >= 2*Pi) { ++always; continue; }
            float const half=std::min(Pi, r.coneAngle*0.5f+std::asin(std::min(1.0f,body/d)));
            if (half >= Pi) { ++always; continue; }
            intervals.push_back({Normalize(std::atan2(dy,dx)-half),2*half});
        }
        unsigned maximum=always;
        for (auto const& start:intervals)
        {
            unsigned count=always;
            for (auto const& arc:intervals)
                if (Normalize(start.start-arc.start) <= arc.width+0.00001f) ++count;
            maximum=std::max(maximum,count);
        }
        return maximum;
    }
    inline bool Compatible(std::vector<Point> const& points, Point const& center, Rule const& r)
    {
        if (!ValidRule(r)) return false;
        for (std::size_t i=0;i<points.size();++i)
        {
            if (!InRange(points[i],center,r)) return false;
            unsigned coincident=1;
            for (std::size_t j=0;j<i;++j)
            {
                float const d=Distance(points[i],points[j]);
                if(r.allowCoincident && d<=0.01f && ++coincident>r.maxCoincident)return false;
                // Chain jumps use center distance; arrival margins cover both movers.
                float const clearance=d-2*r.arrivalTolerance;
                if (r.distanceMode && clearance < r.separation && !(r.allowCoincident && d<=0.01f)) return false;
                if (r.pairDistanceMax > 0 && d+2*r.arrivalTolerance >= r.pairDistanceMax) return false;
            }
        }
        return !r.angularMode || MaxConeHits(points,center,r) <= r.maxAffected;
    }
    // Frozen inner-ring anchors: index zero faces the tank bearing; the other
    // members occupy distinct directions around the same planned boss center.
    inline Point InnerRingPoint(Point center, float radius, float bearing, unsigned index, unsigned count)
    {
        float const angle=bearing+2*Pi*index/count;
        center.x+=radius*std::cos(angle);
        center.y+=radius*std::sin(angle);
        return center;
    }
    struct Candidate { Point point; float cost = 0; };
    enum class Status { Solved, InvalidRule, NoCandidate, NoSolution, BudgetExceeded };
    struct Result
    {
        Status status=Status::NoSolution;
        std::vector<Point> slots;
        std::size_t visited=0;
    };
    // Candidate order encodes movement preference. Backtracking avoids greedy
    // assignment failures; budget exhaustion is explicitly distinct from no solution.
    // Default budget: the earlier 20000 exhausted on 8-9 member Karazhan rosters
    // (first leaf alone required 21015-30011 visited), so the default is raised to
    // 200000. A larger budget never turns BudgetExceeded into NoSolution: visited
    // still counts every surviving-domain probe.
    constexpr std::size_t DefaultBudget = 200000;
    // Sharing is restricted to the roster surplus over normal seat capacity.
    struct SlotDemand
    {
        std::vector<unsigned> tags;
        std::vector<Point> seats;
        unsigned normal=1, overflow=0;
        bool Contains(unsigned tag) const { return std::find(tags.begin(),tags.end(),tag)!=tags.end(); }
        bool Allows(std::vector<Point> const& chosen,Point const& point) const
        {
            if(!Contains(point.tag))return true;
            unsigned excess=0;
            for(Point const& seat:seats)
            {
                unsigned load=Distance(point,seat)<=0.01f?1u:0u;
                for(Point const& p:chosen)if(Contains(p.tag) && Distance(p,seat)<=0.01f)++load;
                if(load>normal)excess+=load-normal;
            }
            return excess<=overflow;
        }
    };
    inline SlotDemand BuildSlotDemand(std::vector<std::vector<Candidate>> const& domains,unsigned normal)
    {
        SlotDemand demand;demand.normal=std::max(1u,normal);
        for(auto const& domain:domains)
        {
            if(domain.empty())continue;
            demand.tags.push_back(domain.front().point.tag);
            for(auto const& candidate:domain)
                if(std::none_of(demand.seats.begin(),demand.seats.end(),[&](Point const& p){return Distance(p,candidate.point)<=0.01f;}))
                    demand.seats.push_back(candidate.point);
        }
        unsigned const capacity=unsigned(demand.seats.size())*demand.normal;
        demand.overflow=demand.tags.size()>capacity?unsigned(demand.tags.size())-capacity:0;
        return demand;
    }
    struct AcceptComplete { bool operator()(std::vector<Point> const&) const { return true; } };
    struct AcceptPlacement { bool operator()(std::vector<Point> const&,Point const&) const { return true; } };
    template<class PairAllowed,class CompleteAllowed=AcceptComplete,class PlacementAllowed=AcceptPlacement>
    Result Solve(std::vector<std::vector<Candidate>> candidates, Point center, Rule const& rule,
        std::vector<Point> const& fixed, PairAllowed pairAllowed, std::size_t budget=DefaultBudget,
        CompleteAllowed completeAllowed=CompleteAllowed(),PlacementAllowed placementAllowed=PlacementAllowed())
    {
        Result result;
        if (!ValidRule(rule)) { result.status=Status::InvalidRule; return result; }
        std::vector<Point> chosen=fixed;
        // Fixed participants count towards separation and angular capacity, but
        // their radial/compactness constraints are owned by their position rule.
        auto compatible=[&](Point const& p)
        {
            if (!InRange(p,center,rule) || !placementAllowed(chosen,p)) return false;
            unsigned coincident=1;
            for (Point const& q:chosen)
            {
                float const d=Distance(p,q);
                if(rule.allowCoincident && d<=0.01f && ++coincident>rule.maxCoincident)return false;
                if (rule.distanceMode && d-2*rule.arrivalTolerance < rule.separation
                    && !(rule.allowCoincident && d<=0.01f)) return false;
                if (rule.pairDistanceMax > 0 && d+2*rule.arrivalTolerance >= rule.pairDistanceMax) return false;
                if (!pairAllowed(p,q)) return false;
            }
            chosen.push_back(p);
            bool const ok=!rule.angularMode || MaxConeHits(chosen,center,rule)<=rule.maxAffected;
            chosen.pop_back(); return ok;
        };
        for (auto& member:candidates)
        {
            member.erase(std::remove_if(member.begin(),member.end(),[](Candidate const& c)
                { return !std::isfinite(c.cost); }),member.end());
            if (member.empty()) { result.status=Status::NoCandidate; return result; }
            std::stable_sort(member.begin(),member.end(),[](Candidate const& a,Candidate const& b){return a.cost<b.cost;});
        }
        if (rule.angularMode && MaxConeHits(fixed,center,rule)>rule.maxAffected) return result;
        bool exhausted=false;
        std::vector<bool> assigned(candidates.size(),false);
        std::vector<Point> assignment(candidates.size());
        auto search=[&](auto&& self,std::size_t depth)->bool
        {
            if (depth==candidates.size()) return completeAllowed(assignment);
            std::size_t next=candidates.size();
            std::vector<std::size_t> domain;
            // Recompute surviving domains: an empty domain prunes immediately.
            // Most constrained first avoids spending the budget permuting roomy
            // members before discovering one member has no compatible location.
            for(std::size_t member=0;member<candidates.size();++member)
            {
                if(assigned[member])continue;
                std::vector<std::size_t> viable;
                for(std::size_t i=0;i<candidates[member].size();++i)
                {
                    if(result.visited>=budget){exhausted=true;return false;}
                    ++result.visited;
                    if(compatible(candidates[member][i].point))viable.push_back(i);
                }
                if(viable.empty())return false;
                if(rule.allowCoincident)
                {
                    auto load=[&](std::size_t slot)
                    {
                        unsigned count=0;
                        for(Point const& q:chosen)
                            if(Distance(candidates[member][slot].point,q)<=0.01f)++count;
                        return count;
                    };
                    std::stable_sort(viable.begin(),viable.end(),[&](std::size_t a,std::size_t b){return load(a)<load(b);});
                }
                if(next==candidates.size() || viable.size()<domain.size())
                {next=member;domain.swap(viable);}
            }
            assigned[next]=true;
            for(std::size_t i:domain)
            {
                Point const& p=candidates[next][i].point;
                chosen.push_back(p);assignment[next]=p;
                if(self(self,depth+1))return true;
                chosen.pop_back();
                if(exhausted)break;
            }
            assigned[next]=false;
            return false;
        };
        if (search(search,0))
        {
            result.status=Status::Solved;
            result.slots=std::move(assignment);
        }
        else result.status=exhausted ? Status::BudgetExceeded : Status::NoSolution;
        return result;
    }
} }
