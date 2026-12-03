#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ai::gruul::formation
{
    constexpr unsigned Sectors=5;
    constexpr float Pi=3.14159265358979323846f;
    constexpr float BearingOffset=-Pi/10;
    constexpr unsigned MainSector=3,OffSector=0;
    struct Seat
    {
        unsigned guid=0,subgroup=0,sector=0,rank=0,count=0;
        bool inner=false,healer=false;
    };
    // Start with complete ready-check parties, then exchange seats to reserve
    // both actual tank bearings without changing the five-per-sector counts.
    inline unsigned Sector(unsigned ordinal) { return ordinal/5; }
    inline float Angle(unsigned sector,unsigned rank,unsigned count)
    {
        float const width=2*Pi/Sectors;
        return BearingOffset+sector*width+((rank+1.0f)/(count+1.0f)-0.5f)*width*0.8f;
    }
    inline unsigned SectorAt(float angle)
    {
        float relative=std::fmod(angle-BearingOffset+Pi/Sectors,2*Pi);
        if(relative<0)relative+=2*Pi;
        return std::min(Sectors-1,unsigned(relative/(2*Pi/Sectors)));
    }
    inline std::vector<Seat> Assign(std::vector<Seat> seats,unsigned main,unsigned off)
    {
        std::sort(seats.begin(),seats.end(),[](Seat const& a,Seat const& b){
            return a.subgroup!=b.subgroup?a.subgroup<b.subgroup:a.guid<b.guid;
        });
        for(unsigned i=0;i<seats.size();++i)seats[i].sector=Sector(i);
        auto reserve=[&](unsigned guid,unsigned sector)
        {
            auto tank=std::find_if(seats.begin(),seats.end(),[&](Seat const& s){return s.guid==guid;});
            if(tank==seats.end() || tank->sector==sector)return;
            Seat* replacement=nullptr;unsigned cost=~0u;
            for(auto& candidate:seats)if(candidate.sector==sector && candidate.guid!=main && candidate.guid!=off)
            {
                unsigned penalty=(candidate.inner!=tank->inner?4u:0u)+(candidate.healer?2u:0u);
                if(penalty<cost){replacement=&candidate;cost=penalty;}
            }
            if(replacement)std::swap(tank->sector,replacement->sector);
        };
        reserve(main,MainSector);reserve(off,OffSector);
        std::array<std::array<unsigned,2>,Sectors> counts{};
        for(auto& s:seats)s.rank=counts[s.sector][s.inner?0:1]++;
        for(auto& s:seats)s.count=counts[s.sector][s.inner?0:1];
        return seats;
    }
    inline float Radius(bool inner,bool healer,float maximum)
    {
        return std::max(0.0f,maximum-(inner?0.75f:1.5f));
    }
    inline float PatientRadius(float dx,float dy,float dz,float angle,float range)
    {
        float const projection=dx*std::cos(angle)+dy*std::sin(angle);
        float const discriminant=range*range-dz*dz-(dx*dx+dy*dy-projection*projection);
        return discriminant<0?0.0f:std::max(0.0f,projection+std::sqrt(discriminant));
    }
    struct Polar {float angle=0,fraction=1;};
    inline std::vector<Polar> Candidates(unsigned sector,bool fixed=false,float bearing=0)
    {
        std::vector<Polar> out;
        float const center=BearingOffset+sector*2*Pi/Sectors;
        for(unsigned radial=0;radial<5;++radial)
            for(unsigned angular=0;angular<(fixed?1u:5u);++angular)
                out.push_back({fixed?bearing:center+(float(angular)-2)*0.4f*Pi/Sectors,0.4f+0.15f*radial});
        return out;
    }
    struct SpacingScore {std::vector<float> nearest;double total=0;};
    template<class Point> SpacingScore Score(Point point,std::vector<Point> const& references)
    {
        SpacingScore out;
        for(auto const& other:references)
        {
            float const dx=point.x-other.x,dy=point.y-other.y,dz=point.z-other.z;
            float const distance=std::sqrt(dx*dx+dy*dy+dz*dz);
            out.nearest.push_back(distance);out.total+=distance;
        }
        std::sort(out.nearest.begin(),out.nearest.end());return out;
    }
    inline bool Better(SpacingScore const& a,SpacingScore const& b)
    {
        // Radius is deliberately absent: spread means distance between people.
        for(unsigned i=0;i<std::min(a.nearest.size(),b.nearest.size());++i)
            if(a.nearest[i]!=b.nearest[i])return a.nearest[i]>b.nearest[i];
        return a.total>b.total;
    }
    template<class Point> struct Ranked {Point point;SpacingScore spacing;};
    template<class Point,class Admit> std::vector<Ranked<Point>> RankCandidates(
        std::vector<Point> const& candidates,std::vector<Point> const& references,Admit admit)
    {
        std::vector<Ranked<Point>> out;
        for(Point point:candidates)
            if(std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) && admit(point)
                && std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
                out.push_back({point,Score(point,references)});
        std::stable_sort(out.begin(),out.end(),[](auto const& a,auto const& b){return Better(a.spacing,b.spacing);});
        return out;
    }
    template<class Point,class Route> int Choose(std::vector<Ranked<Point>> const& ranked,
        unsigned begin,unsigned budget,Route route)
    {
        for(unsigned i=begin;i<ranked.size() && i-begin<budget;++i)if(route(ranked[i].point))return int(i);
        return -1;
    }
}
