#include "playerbot/GruulFormation.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

int main()
{
    using namespace ai::gruul::formation;
    RouteSearchBudget searchBudget;
    for(unsigned attempt=0;attempt<3;++attempt)
    {
        assert(searchBudget.Available(100));
        searchBudget.Record(100);
    }
    assert(!searchBudget.Available(100) && !searchBudget.Available(149));
    assert(searchBudget.Available(150));
    searchBudget.Record(150);
    assert(searchBudget.Available(150));

    auto const retry=RouteRetryDeadline(100,false);
    auto const blocked=RouteRetryDeadline(100,true);
    assert(!RouteRetryDue(1099,retry) && RouteRetryDue(1100,retry));
    assert(!RouteRetryDue(1100,blocked) && !RouteRetryDue(3099,blocked) && RouteRetryDue(3100,blocked));
    auto const wrapping=RouteRetryDeadline(std::numeric_limits<std::uint32_t>::max()-100,true);
    assert(!RouteRetryDue(5,wrapping) && RouteRetryDue(wrapping,wrapping));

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
    unsigned assignmentCases=0;
    auto verifyAssignment=[&assignmentCases](std::vector<Seat> const& roster,unsigned main,unsigned off)
    {
        ++assignmentCases;
        auto const seats=Assign(roster,main,off);
        std::array<unsigned,Sectors> counts{},inner{},healers{};
        std::array<std::array<unsigned,2>,Sectors> ranks{};
        for(auto const& s:seats)
        {
            assert(s.sector<Sectors);
            ++counts[s.sector];inner[s.sector]+=s.inner;healers[s.sector]+=s.healer;
            assert(s.rank==ranks[s.sector][s.inner?0:1]++);
            if(s.guid==main)assert(s.sector==MainSector);
            if(s.guid==off)assert(s.sector==OffSector);
        }
        for(unsigned count:counts)assert(count==5);
        assert(*std::max_element(inner.begin(),inner.end())-*std::min_element(inner.begin(),inner.end())<=1);
        assert(*std::max_element(healers.begin(),healers.end())-*std::min_element(healers.begin(),healers.end())<=1);
        for(auto const& s:seats)assert(s.count==ranks[s.sector][s.inner?0:1]);
        auto reversed=roster;std::reverse(reversed.begin(),reversed.end());
        auto const stable=Assign(reversed,main,off);
        assert(stable.size()==seats.size());
        for(unsigned i=0;i<seats.size();++i)
        {
            auto const& a=seats[i];auto const& b=stable[i];
            assert(a.guid==b.guid && a.subgroup==b.subgroup && a.sector==b.sector
                && a.rank==b.rank && a.count==b.count && a.inner==b.inner && a.healer==b.healer);
            if(i)assert(seats[i-1].subgroup<a.subgroup
                || (seats[i-1].subgroup==a.subgroup && seats[i-1].guid<a.guid));
        }
    };
    // Both tanks may start in the same social party. Their actual bearings stay
    // reserved while inner members and healers spread across all five sectors.
    for(unsigned main=1;main<=25;++main)for(unsigned off=1;off<=25;++off)if(main!=off)
    {
        std::vector<Seat> roster;
        for(unsigned i=1;i<=25;++i)
        {Seat s;s.guid=i;s.subgroup=(i-1)/5;s.inner=i==main || i==off || i%3==0;s.healer=i%5==0;roster.push_back(s);}
        verifyAssignment(roster,main,off);
    }
    // The seven inner members can all originate from the first two parties.
    std::vector<Seat> clustered;
    for(unsigned i=1;i<=25;++i)
    {Seat s;s.guid=i;s.subgroup=(i-1)/5;s.inner=i<=7;s.healer=i>=8 && i<=12;clustered.push_back(s);}
    verifyAssignment(clustered,1,2);
    // Exhaust every composition of the remaining 23 seats, including overlap
    // between healer/inner roles and either tank also being marked as a healer.
    for(unsigned tankHealers=0;tankHealers<4;++tankHealers)
        for(unsigned innerHealers=0;innerHealers<=23;++innerHealers)
            for(unsigned innerOthers=0;innerOthers<=23-innerHealers;++innerOthers)
                for(unsigned outerHealers=0;outerHealers<=23-innerHealers-innerOthers;++outerHealers)
                {
                    std::vector<Seat> roster;
                    for(unsigned i=0;i<25;++i)
                    {
                        Seat s;s.guid=i+1;s.subgroup=i/5;
                        s.inner=i<2 || i<2+innerHealers+innerOthers;
                        s.healer=i<2?bool(tankHealers&(1u<<i))
                            :i<2+innerHealers || (i>=2+innerHealers+innerOthers
                                && i<2+innerHealers+innerOthers+outerHealers);
                        roster.push_back(s);
                    }
                    verifyAssignment(roster,1,2);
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
        auto const domain=Candidates(sector);assert(domain.size()==35);
        bool inside=false,outside=false;
        for(auto const& p:domain)
        {assert(SectorAt(p.angle)==sector);inside|=p.fraction<0.5f;outside|=p.fraction>0.99f;}
        assert(inside && outside);
        // Extending the angular domain keeps every former candidate available.
        for(unsigned radial=0;radial<5;++radial)for(unsigned angular=0;angular<5;++angular)
        {
            float const angle=BearingOffset+sector*2*Pi/Sectors+(float(angular)-2)*0.4f*Pi/Sectors;
            float const fraction=0.4f+0.15f*radial;
            assert(std::any_of(domain.begin(),domain.end(),[&](Polar p){
                return std::fabs(p.angle-angle)<0.000001f && std::fabs(p.fraction-fraction)<0.000001f;
            }));
        }
    }
    auto const fixed=Candidates(OffSector,true,0);assert(fixed.size()==5);
    for(auto const& p:fixed)assert(p.angle==0);
    struct Point {float x=0,y=0,z=0;};
    assert(MinimumSpacing==8.0f && ArrivalTolerance==0.75f);
    std::vector<Point> const origin{{0,0,0}};
    assert(Separated(Point{8,0,0},origin));
    assert(Separated(Point{0,-8,0},origin));
    assert(!Separated(Point{7.999f,0,0},origin));
    assert(!Separated(Point{0,7.999f,1000},origin));
    assert(!Separated(Point{0,0,1000},origin));
    assert(Separated(Point{8,0,-1000},origin));
    assert(Separated(Point{9.5f,0,0},origin,MinimumSpacing+2*ArrivalTolerance));
    assert(!Separated(Point{9.499f,0,0},origin,MinimumSpacing+2*ArrivalTolerance));
    assert(!Separated(Point{8,0,0},std::vector<Point>{{0,0,0},{8,1,0}}));
    assert(Separated(Point{},std::vector<Point>{}));
    assert(!Separated(Point{},origin,-1));
    for(float invalid:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()})
    {
        assert(!Separated(Point{invalid,0,0},std::vector<Point>{}));
        assert(!Separated(Point{0,invalid,0},std::vector<Point>{}));
        assert(!Separated(Point{0,0,invalid},std::vector<Point>{}));
        assert(!Separated(Point{8,0,0},std::vector<Point>{{invalid,0,0}}));
        assert(!Separated(Point{8,0,0},std::vector<Point>{{0,invalid,0}}));
        assert(!Separated(Point{8,0,0},std::vector<Point>{{0,0,invalid}}));
        assert(!Separated(Point{8,0,0},origin,invalid));
    }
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
    // The same production board covers every occupied/vacant melee-slot mix.
    // Vacant inner slots are not obstacles and never pull ranged players into
    // the melee ring.  Validate every pair before any point is published.
    for(unsigned mask=0;mask<32;++mask)
    {
        std::vector<LayoutMember> roster;
        for(unsigned sector=0;sector<Sectors;++sector)for(unsigned i=0;i<5;++i)
        {
            LayoutMember m;m.guid=sector*5+i+1;m.sector=sector;
            m.inner=i==0 && (mask&(1u<<sector));m.healer=i==1 || (i==0 && !m.inner);
            m.minimum=m.inner?0:12;m.maximum=m.inner?13:40;
            if(i==2)m.maximum=23; // the short sustained-rotation interval
            if(i>=3)m.minimum=25; // long-range actors cannot steal middle seats
            roster.push_back(m);
        }
        auto points=Layout(roster);assert(points.size()==25);
        for(auto const& p:points)
        {
            auto m=std::find_if(roster.begin(),roster.end(),[&](auto const& v){return v.guid==p.guid;});
            assert(m!=roster.end() && m->sector==p.sector);
            float r=std::hypot(p.x,p.y);assert(r>=m->minimum && r<=m->maximum);
            assert(SectorAt(std::atan2(p.y,p.x))==p.sector);
            if(m->inner)assert(p.slot==0);
        }
        for(unsigned i=0;i<points.size();++i)for(unsigned j=i+1;j<points.size();++j)
            assert(std::hypot(points[i].x-points[j].x,points[i].y-points[j].y)>=MinimumSpacing+2*ArrivalTolerance);
        auto reversed=roster;std::reverse(reversed.begin(),reversed.end());
        auto stable=Layout(reversed);assert(stable.size()==points.size());
        for(unsigned i=0;i<points.size();++i)
            assert(stable[i].guid==points[i].guid && stable[i].x==points[i].x && stable[i].y==points[i].y);
        roster[0].maximum=1;assert(Layout(roster).empty()); // no partial board
    }
    std::vector<Seat> configured;
    // Native Growth reaches can invalidate the fixed 21-yard middle ring.
    // Rebuild an entire spaced board, retaining short casters inside their
    // usable interval rather than leaving a partially assigned raid.
    for(unsigned growth=0;growth<=11;++growth)
    {
        std::vector<LayoutMember> roster;
        for(unsigned sector=0;sector<Sectors;++sector)for(unsigned i=0;i<5;++i)
        {
            bool const inner=i==0 && sector<3;
            float const minimum=inner?0.0f:16.0f+growth;
            float const maximum=inner?14.0f: i==1?35.0f:i==2?30.0f+growth:40.0f+growth;
            roster.push_back({sector*5+i+1,sector,inner,i==1,minimum,maximum});
        }
        auto const points=Layout(roster);assert(points.size()==25);
        for(auto const& p:points)
        {
            auto const& m=roster[p.guid-1];float const r=std::hypot(p.x,p.y);
            assert(r+0.001f>=m.minimum && r<=m.maximum+0.001f);
        }
    }
    for(unsigned i=0;i<25;++i){Seat s;s.guid=i+1;s.subgroup=i/5;s.requestedSector=(i/5+2)%5;configured.push_back(s);}
    for(auto const& s:Assign(configured,1,2))assert(s.sector==s.requestedSector);
    std::printf("Gruul formation geometry passed (%u balanced and stable 25-member rosters)\n",assignmentCases);
}
