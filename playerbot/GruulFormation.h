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
    constexpr float MinimumSpacing=8.0f,ArrivalTolerance=0.75f;
    constexpr unsigned MainSector=3,OffSector=0;
    struct Seat
    {
        unsigned guid=0,subgroup=0,sector=0,rank=0,count=0;
        bool inner=false,healer=false;
    };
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
        std::array<unsigned,Sectors> population{},inner{},healers{};
        for(auto& s:seats)s.sector=Sectors;
        auto place=[&](Seat& seat,unsigned sector)
        {
            seat.sector=sector;++population[sector];
            if(seat.inner)++inner[sector];
            if(seat.healer)++healers[sector];
        };
        auto reserve=[&](unsigned guid,unsigned sector)
        {
            auto tank=std::find_if(seats.begin(),seats.end(),[&](Seat const& s){return s.guid==guid;});
            if(tank!=seats.end() && tank->sector==Sectors)place(*tank,sector);
        };
        reserve(main,MainSector);reserve(off,OffSector);
        // Balance inner seats first, including any inner healers before other
        // inner members. Then fill outer healers and finally the remaining seats.
        // Party/GUID order stays stable within each pass and in the result.
        for(unsigned pass=0;pass<4;++pass)for(auto& seat:seats)
        {
            unsigned const phase=seat.inner?(seat.healer?0u:1u):(seat.healer?2u:3u);
            if(seat.sector!=Sectors || phase!=pass)continue;
            unsigned best=0;
            std::array<unsigned,3> bestKey{{~0u,~0u,~0u}};
            for(unsigned sector=0;sector<Sectors;++sector)if(population[sector]<5)
            {
                // Among equally full inner sectors, keep the current role even
                // too, so later outer healers have capacity in every sector.
                std::array<unsigned,3> const key=seat.inner
                    ?std::array<unsigned,3>{{inner[sector],seat.healer?healers[sector]:population[sector]-healers[sector],population[sector]}}
                    :std::array<unsigned,3>{{seat.healer?healers[sector]:population[sector],population[sector],0}};
                if(key<bestKey){best=sector;bestKey=key;}
            }
            place(seat,best);
        }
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
    template<class Point> bool Separated(Point point,std::vector<Point> const& references,float minimum=MinimumSpacing)
    {
        if(!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)
            || !std::isfinite(minimum) || minimum<0)return false;
        double const squaredMinimum=double(minimum)*minimum;
        for(auto const& other:references)
        {
            if(!std::isfinite(other.x) || !std::isfinite(other.y) || !std::isfinite(other.z))return false;
            double const dx=double(point.x)-other.x,dy=double(point.y)-other.y;
            if(dx*dx+dy*dy<squaredMinimum)return false;
        }
        return true;
    }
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
