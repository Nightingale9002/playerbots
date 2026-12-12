#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ai::gruul::formation
{
    constexpr unsigned Sectors=5,InnerSlots=5;
    constexpr float Pi=3.14159265358979323846f;
    constexpr float BearingOffset=Pi/10;
    constexpr float MinimumSpacing=8.0f,ArrivalTolerance=0.75f;
    constexpr unsigned MainSector=2,OffSector=0;
    struct Seat
    {
        unsigned guid=0,subgroup=0,sector=0,rank=0,count=0,requestedSector=Sectors;
        bool inner=false,healer=false;
    };
    struct LayoutMember
    {
        unsigned guid=0,sector=0;
        bool inner=false,healer=false;
        float minimum=0,maximum=0;

        bool operator==(LayoutMember const& other) const
        {
            return guid==other.guid && sector==other.sector && inner==other.inner
                && healer==other.healer && minimum==other.minimum && maximum==other.maximum;
        }
    };

    class RouteSearchBudget
    {
        static constexpr unsigned Limit=3;
        std::uint32_t windowStart=0;
        unsigned searches=0;
    public:
        bool Available(std::uint32_t worldTick) const
        {
            return searches<Limit || worldTick-windowStart>=50;
        }

        void Record(std::uint32_t worldTick)
        {
            if (!searches || worldTick-windowStart>=50)
            {
                windowStart=worldTick;
                searches=0;
            }
            ++searches;
        }
    };

    inline std::uint32_t RouteRetryDeadline(std::uint32_t now, bool blocked)
    {
        std::uint32_t deadline=now+(blocked?3000u:1000u);
        return deadline?deadline:1;
    }

    inline bool RouteRetryDue(std::uint32_t now, std::uint32_t deadline)
    {
        return !deadline || now-deadline<0x80000000u;
    }

    struct LayoutPoint {unsigned guid=0,sector=0,slot=0;float x=0,y=0;};
    inline LayoutPoint InnerPoint(unsigned sector)
    {
        // Five melee slots, including the existing +/-7 yd tank anchors.
        // Keeping every slot at seven yards cannot preserve the opposite tank
        // anchors and eight-yard separation for all five occupied slots.
        static std::array<std::array<float,2>,Sectors> const points{{
            {{7,0}},{{0,9.6f}},{{-7,0}},{{-5,-9.4f}},{{5,-9.4f}}
        }};
        return {0,sector,0,points[sector][0],points[sector][1]};
    }
    inline std::array<LayoutPoint,5> PartyPoints(unsigned sector,bool occupiedInner,float outward=0)
    {
        float const center=BearingOffset+sector*2*Pi/Sectors;
        std::array<float,5> const radius{{25,21,21,33,33}};
        std::array<float,5> const offset{{0,-22*Pi/180,22*Pi/180,-12*Pi/180,12*Pi/180}};
        std::array<LayoutPoint,5> out{};
        for(unsigned i=0;i<out.size();++i)
            out[i]={0,sector,i,(radius[i]+outward)*std::cos(center+offset[i]),(radius[i]+outward)*std::sin(center+offset[i])};
        if(occupiedInner)out[0]=InnerPoint(sector);
        return out;
    }
    inline std::vector<LayoutPoint> Layout(std::vector<LayoutMember> members)
    {
        // Assign the whole board before anybody moves. A failed assignment
        // publishes no partial layout and cannot strand the remaining members.
        if(members.size()!=Sectors*5)return {};
        // Growth expands native melee reach. Preserve the board's spacing
        // while keeping its middle ring outside every outer actor's minimum.
        float outward=0;
        for(unsigned sector=0;sector<Sectors;++sector)
        {
            std::vector<float> minimums;
            for(auto const& m:members)if(m.sector==sector && !m.inner)minimums.push_back(m.minimum);
            std::sort(minimums.begin(),minimums.end());
            if(minimums.size()>1)outward=std::max(outward,minimums[1]-21.0f+0.01f);
        }
        std::vector<LayoutPoint> out;
        for(unsigned sector=0;sector<Sectors;++sector)
        {
            std::vector<LayoutMember> party;
            for(auto const& m:members)if(m.sector==sector)party.push_back(m);
            if(party.size()!=5)return {};
            unsigned inner=0;
            for(auto const& m:party)inner+=m.inner;
            if(inner>1)return {};
            auto const points=PartyPoints(sector,inner!=0,outward);
            // Support occupies an inner/middle seat. Among DPS, shorter native
            // output intervals are assigned first, leaving outer seats to the
            // members whose sustained rotation can use them.
            std::sort(party.begin(),party.end(),[](LayoutMember const& a,LayoutMember const& b){
                if(a.inner!=b.inner)return a.inner;
                if(a.healer!=b.healer)return a.healer;
                if(a.maximum!=b.maximum)return a.maximum<b.maximum;
                return a.guid<b.guid;
            });
            std::array<unsigned,5> order{{0,1,2,3,4}};
            bool assigned=false;
            do
            {
                bool valid=true;
                for(unsigned i=0;i<party.size();++i)
                {
                    auto const& m=party[i];auto const& p=points[order[i]];
                    float const radius=std::hypot(p.x,p.y);
                    valid=valid && (!m.inner || order[i]==0) && (m.inner || !inner || order[i]!=0)
                        && std::isfinite(m.minimum) && std::isfinite(m.maximum)
                        && radius>=m.minimum && radius<=m.maximum;
                }
                if(!valid)continue;
                for(unsigned i=0;i<party.size();++i)
                {auto point=points[order[i]];point.guid=party[i].guid;out.push_back(point);}
                assigned=true;break;
            }while(std::next_permutation(order.begin(),order.end()));
            if(!assigned)return {};
        }
        float const minimum=MinimumSpacing+2*ArrivalTolerance;
        for(unsigned i=0;i<out.size();++i)for(unsigned j=i+1;j<out.size();++j)
            if(std::hypot(out[i].x-out[j].x,out[i].y-out[j].y)<minimum)return {};
        return out;
    }
    inline unsigned Sector(unsigned ordinal) { return ordinal/5; }
    inline float Angle(unsigned sector,unsigned rank,unsigned count)
    {
        float const width=2*Pi/Sectors;
        return BearingOffset+sector*width+((rank+1.0f)/(count+1.0f)-0.5f)*width*0.8f;
    }
    inline float SeatAngleStep(unsigned count)
    {
        return 0.8f*2*Pi/(Sectors*(count+1.0f));
    }
    inline bool OwnBearing(float angle,unsigned sector,unsigned rank,unsigned count)
    {
        return std::fabs(std::remainder(angle-Angle(sector,rank,count),2*Pi))<0.5f*SeatAngleStep(count);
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
        bool configured=seats.size()==Sectors*5;
        for(auto const& seat:seats)configured= configured && seat.requestedSector<Sectors;
        if(configured)
        {
            std::array<unsigned,Sectors> requestedPopulation{};
            for(auto const& seat:seats)++requestedPopulation[seat.requestedSector];
            for(unsigned count:requestedPopulation)configured=configured && count==5;
        }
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
        if(configured)
            for(auto& seat:seats)place(seat,seat.requestedSector);
        else
        {
            reserve(main,MainSector);reserve(off,OffSector);
        }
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
        // Keep candidates inside their sector, including its usable edges.
        // The former 80% angular span excluded valid seats under the 8 yd gate.
        std::array<float,7> const offsets{{-0.98f,-0.8f,-0.4f,0.0f,0.4f,0.8f,0.98f}};
        for(unsigned radial=0;radial<5;++radial)
            for(unsigned angular=0;angular<(fixed?1u:offsets.size());++angular)
                out.push_back({fixed?bearing:center+offsets[angular]*Pi/Sectors,0.4f+0.15f*radial});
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
