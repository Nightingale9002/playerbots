#pragma once
#include "playerbot/SpreadGeometry.h"
#include <limits>

namespace ai { namespace spread {
    // One scan of the normal construction. Never search for another layout or
    // reduce the requested roster to make a full-roster solve succeed.
    template<class PairAllowed>
    inline std::vector<Point> NormalSlots(std::vector<Point> const& pool,Point center,
        Rule rule,std::vector<Point> const& fixed,PairAllowed pairAllowed)
    {
        rule.allowCoincident=false;
        std::vector<Point> seats,chosen=fixed;
        for(Point const& point:pool)
        {
            if(!InRange(point,center,rule))continue;
            bool ok=true;
            for(Point const& p:chosen)
                if((rule.distanceMode && Distance(point,p)-2*rule.arrivalTolerance<rule.separation)
                    || (rule.pairDistanceMax>0 && Distance(point,p)+2*rule.arrivalTolerance>=rule.pairDistanceMax)
                    || !pairAllowed(point,p)){ok=false;break;}
            if(!ok)continue;
            chosen.push_back(point);
            if(rule.angularMode && MaxConeHits(chosen,center,rule)>rule.maxAffected){chosen.pop_back();continue;}
            seats.push_back(point);
        }
        return seats;
    }
    // Slots are frozen before this function runs. Rectangular min-cost matching
    // fills first seats before second seats; movement is only a tie breaker.
    // It never calls the geometric solver or regenerates slots.
    template<class Admitted>
    inline Result DistributeSlots(std::vector<std::vector<Candidate>> const& domains,
        std::vector<Point> const& seats,unsigned maxOccupants,Admitted admitted)
    {
        Result out;
        std::size_t const n=domains.size(),k=seats.size(),m=k*maxOccupants;
        if(!n){out.status=Status::Solved;return out;}
        if(!k || m<n){out.status=Status::NoCandidate;return out;}
        double const inf=1e18;
        std::vector<std::vector<double>> cost(n,std::vector<double>(m,inf));
        std::vector<std::vector<Point>> points(n,std::vector<Point>(k));
        for(std::size_t i=0;i<n;++i)
            for(std::size_t s=0;s<k;++s)
            {
                ++out.visited;
                auto candidate=std::find_if(domains[i].begin(),domains[i].end(),[&](Candidate const& c){return Distance(c.point,seats[s])<=0.01f;});
                if(candidate==domains[i].end() || !std::isfinite(candidate->cost) || !admitted(i,candidate->point))continue;
                points[i][s]=candidate->point;
                for(unsigned level=0;level<maxOccupants;++level)
                    cost[i][s+level*k]=double(level)*1000000.0+double(candidate->cost)/(1.0+std::fabs(double(candidate->cost)));
            }
        std::vector<double> u(n+1),v(m+1);
        std::vector<std::size_t> owner(m+1),way(m+1);
        for(std::size_t i=1;i<=n;++i)
        {
            owner[0]=i;
            std::size_t column=0;
            std::vector<double> best(m+1,inf);
            std::vector<bool> used(m+1,false);
            do
            {
                used[column]=true;
                std::size_t const row=owner[column];
                double delta=inf;std::size_t next=0;
                for(std::size_t j=1;j<=m;++j)
                {
                    if(used[j])continue;
                    double const current=cost[row-1][j-1]-u[row]-v[j];
                    if(current<best[j]){best[j]=current;way[j]=column;}
                    if(best[j]<delta){delta=best[j];next=j;}
                }
                if(delta>=inf/2)return out;
                for(std::size_t j=0;j<=m;++j)
                    if(used[j]){u[owner[j]]+=delta;v[j]-=delta;}else best[j]-=delta;
                column=next;
            }while(owner[column]);
            do{std::size_t const previous=way[column];owner[column]=owner[previous];column=previous;}while(column);
        }
        out.slots.resize(n);
        std::vector<unsigned> load(k,0);
        for(std::size_t j=1;j<=m;++j)
            if(owner[j]){std::size_t const s=(j-1)%k;out.slots[owner[j]-1]=points[owner[j]-1][s];++load[s];}
        auto const limits=std::minmax_element(load.begin(),load.end());
        if(*limits.second-*limits.first>1){out.slots.clear();return out;}
        out.status=Status::Solved;
        return out;
    }
} }
