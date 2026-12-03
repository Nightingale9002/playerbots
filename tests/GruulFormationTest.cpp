#include "playerbot/GruulFormation.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>

int main()
{
    using namespace ai::gruul::formation;
    std::array<unsigned,Sectors> population{};
    for(unsigned ordinal=0;ordinal<25;++ordinal)++population[Sector(ordinal)];
    for(unsigned count:population)assert(count==5);
    // Any inner/outer composition stays strictly inside its assigned sector.
    // All five equal populations span the circle, independently of the pull side.
    for(unsigned count=1;count<=5;++count)
        for(unsigned sector=0;sector<Sectors;++sector)
            for(unsigned rank=0;rank<count;++rank)
            {
                float const a=Angle(sector,rank,count),center=BearingOffset+sector*2*Pi/Sectors;
                assert(std::fabs(a-center)<Pi/Sectors);
                assert(SectorAt(a)==sector);
                if(rank)assert(a>Angle(sector,rank-1,count));
            }
    float x=0,y=0;
    for(unsigned sector=0;sector<Sectors;++sector)
    {float a=Angle(sector,0,1);x+=std::cos(a);y+=std::sin(a);}
    assert(std::hypot(x,y)<0.00001f);
    assert(SectorAt(Pi)==MainSector && SectorAt(0)==OffSector);
    // Both tanks may start in the same social party. Reserve their actual tank
    // bearings by exchanges, while preserving exactly five seats per sector.
    for(unsigned main=1;main<=25;++main)for(unsigned off=1;off<=25;++off)if(main!=off)
    {
        std::vector<Seat> roster;
        for(unsigned i=1;i<=25;++i)
        {Seat s;s.guid=i;s.subgroup=(i-1)/5;s.inner=i==main || i==off || i%3==0;s.healer=i%5==0;roster.push_back(s);}
        std::array<unsigned,Sectors> counts{};
        auto seats=Assign(roster,main,off);
        for(auto const& s:seats)
        {
            ++counts[s.sector];assert(s.rank<s.count);
            if(s.guid==main)assert(s.sector==MainSector);
            if(s.guid==off)assert(s.sector==OffSector);
        }
        for(unsigned count:counts)assert(count==5);
    }
    assert(Radius(true,false,8.0f)<8.0f-0.5f);
    assert(Radius(false,false,35.0f)==33.5f);
    assert(Radius(false,true,35.0f)==33.5f);
    assert(Radius(false,false,45.0f)==43.5f);
    assert(Radius(false,false,15.0f)<15.0f-0.5f);
    // A tank's actual position limits a healer's maximum radius along its own
    // sector ray; it does not impose one short raid-wide outer ring.
    assert(std::fabs(PatientRadius(7,0,0,0,35)-42)<0.001f);
    assert(std::fabs(PatientRadius(-7,0,0,0,35)-28)<0.001f);
    assert(PatientRadius(0,50,0,0,35)==0);
    float const healerRadius=Radius(false,true,PatientRadius(-7,0,0,0,35));
    assert(healerRadius+7+0.75f<35);
    for(unsigned sector=0;sector<Sectors;++sector)
    {
        auto const domain=Candidates(sector);assert(domain.size()==25);
        bool inside=false,outside=false;
        for(auto const& p:domain)
        {assert(SectorAt(p.angle)==sector);inside|=p.fraction<0.5f;outside|=p.fraction>0.99f;}
        assert(inside && outside);
    }
    struct Point {float x=0,y=0,z=0;};
    Point const outer{30,0,0},inner{15,0,0};
    std::vector<Point> references{{30,1,0},{29,-1,0},{31,0,0},{-20,0,0}};
    // Moving farther from the boss loses when it crowds another person.
    assert(Better(Score(inner,references),Score(outer,references)));
    auto ranked=RankCandidates(std::vector<Point>{outer,inner},references,[](Point&){return true;});
    assert(ranked.size()==2 && ranked[0].point.x==inner.x);
    // Endpoint/coverage rejection happens before ranking; native path rejection
    // cannot publish even the best geometry. Both path count and retries bound.
    auto filtered=RankCandidates(std::vector<Point>{outer,inner},references,[](Point& p){return p.x!=15;});
    assert(filtered.size()==1 && filtered[0].point.x==outer.x);
    unsigned routes=0;
    int chosen=Choose(ranked,0,1,[&](Point){++routes;return false;});
    assert(chosen==-1 && routes==1);
    chosen=Choose(ranked,0,2,[&](Point p){return p.x!=inner.x;});
    assert(chosen==1 && ranked[unsigned(chosen)].point.x==outer.x);
    chosen=Choose(ranked,0,2,[](Point){return false;});assert(chosen==-1);
    // Ranking observes the admitted ground height, not a pre-admission Z.
    auto ground=RankCandidates(std::vector<Point>{{1,0,0},{2,0,0}},std::vector<Point>{{0,0,0}},
        [](Point& p){if(p.x==1)p.z=10;return true;});
    assert(ground[0].point.x==1 && ground[0].point.z==10);
    std::puts("Gruul formation geometry passed");
}
