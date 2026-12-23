#include "playerbot/playerbot.h"
#include "playerbot/TankCarryMovement.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/encounters/gruul/gruul.h"
#include "playerbot/EncounterCombat.h"
#include <algorithm>
#include <cstddef>
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovement.h"
#include "playerbot/HazardModel.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/HunterMisdirection.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/ServerFacade.h"
#include "Combat/HostileRefManager.h"
#include "Combat/ThreatManager.h"
#include "Entities/DynamicObject.h"
#include "Entities/GameObject.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/gruuls_lair/gruuls_lair.h"
#include "MotionGenerators/PathFinder.h"
#include "Movement/MoveSpline.h"
#include "Movement/MoveSplineInit.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"
#include <chrono>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <tuple>

namespace ai::gruul::scatter
{
    constexpr unsigned Limit=25;
    struct Point { float x=0,y=0,z=0; };
    inline float Distance(Point a,Point b)
    {float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return std::sqrt(x*x+y*y+z*z);}
    // Built only on a slow-stack/speed/control change. Remaining() is O(1).
    struct Budget
    {
        std::array<float,6> suffix{};
        unsigned start=0,steps=0;
        void Build(unsigned now,float baseSpeed,unsigned stack)
        {
            start=now;steps=stack<5?5-stack:0;suffix.fill(0);
            for(int i=int(steps)-1;i>=0;--i)
                suffix[i]=suffix[i+1]+baseSpeed*std::max(0.0f,1.0f-0.2f*(stack+i));
        }
        float Remaining(unsigned now) const
        {
            float t=float(now-start)*0.001f;unsigned i=unsigned(t);
            return i>=steps?0.0f:suffix[i]-(suffix[i]-suffix[i+1])*(t-i);
        }
        float SecondsRemaining(unsigned now) const
        {return std::max(0.0f,float(steps)-float(now-start)*0.001f);}
    };
    struct Actor
    {
        Point point;
        float health=1,absorb=0,reserve=0,reach=1.5f,distance=0,preferred=0;
        bool movable=false,emitter=true,skill=false;
        Point skillPoint;
    };
    struct Score { unsigned deaths=0;float worst=0,total=0,margin=0; };
    inline bool Better(Score a,Score b)
    {
        if(a.deaths!=b.deaths)return a.deaths<b.deaths;
        if(std::fabs(a.margin-b.margin)>0.001f)return a.margin<b.margin;
        if(std::fabs(a.total-b.total)>0.1f)return a.total<b.total;
        return a.worst+0.005f<b.worst;
    }
    struct Plan
    {
        unsigned count=0,pairs=0,candidates=0,accepted=0;
        std::array<Actor,Limit> actors{};
        std::array<bool,Limit> moved{};
        std::array<std::array<float,Limit>,Limit> base{},edges{};
        std::array<float,Limit> damage{};
        bool HasWork() const
        {
            for(unsigned i=0;i<count;++i)
                if(actors[i].movable && (actors[i].distance>0.1f || actors[i].skill))return true;
            return false;
        }
        float Edge(unsigned from,unsigned to,float distance) const
        {
            return actors[from].emitter?base[from][to]*std::max(0.0f,
                1.0f-std::max(0.0f,distance-actors[from].reach)/20.0f):0.0f;
        }
        Score Risk(std::array<float,Limit> const& values) const
        {
            Score s;
            for(unsigned i=0;i<count;++i)
            {
                float const hit=std::max(0.0f,values[i]-actors[i].absorb)+actors[i].reserve;
                float const risk=hit/std::max(1.0f,actors[i].health);
                s.deaths+=risk>=1.0f;s.worst=std::max(s.worst,risk);
                s.margin+=std::pow(std::max(0.0f,risk-0.85f),2.0f);
                s.total+=std::max(0.0f,values[i]-actors[i].absorb);
            }
            return s;
        }
        void Snapshot()
        {
            pairs=candidates=accepted=0;damage.fill(0);moved.fill(false);
            for(unsigned i=0;i<count;++i)for(unsigned j=i+1;j<count;++j)
            {
                float d=Distance(actors[i].point,actors[j].point);++pairs;
                damage[j]+=(edges[i][j]=Edge(i,j,d));
                damage[i]+=(edges[j][i]=Edge(j,i,d));
            }
        }
        void Relocate(unsigned i,Point point)
        {
            float incoming=0;
            for(unsigned j=0;j<count;++j)if(i!=j)
            {
                float d=Distance(point,actors[j].point);++pairs;
                float outgoing=Edge(i,j,d),in=Edge(j,i,d);
                damage[j]+=outgoing-edges[i][j];incoming+=in;
                edges[i][j]=outgoing;edges[j][i]=in;
            }
            actors[i].point=point;damage[i]=incoming;
        }
        // Only native-admitted endpoints enter this batch. Enumerate all <=16
        // subsets using Gray order (one actor changes per step), then recompute
        // the selected subset exactly before publication. Unchecked targets
        // elsewhere in the joint proposal never contribute to this risk score.
        bool CommitBatch(std::array<unsigned,4> const& ids,std::array<Point,4> const& goals,unsigned size)
        {
            if(!size || size>4)return false;
            for(unsigned k=0;k<size;++k)
            {
                if(ids[k]>=count || !actors[ids[k]].movable)return false;
                for(unsigned j=0;j<k;++j)if(ids[k]==ids[j])return false;
            }
            Plan trial=*this;trial.pairs=0;
            Score best=Risk(damage);unsigned chosen=0,previous=0;
            for(unsigned n=1;n<(1u<<size);++n)
            {
                unsigned mask=n^(n>>1),delta=mask^previous,k=0;
                while(!(delta&(1u<<k)))++k;
                trial.Relocate(ids[k],mask&(1u<<k)?goals[k]:actors[ids[k]].point);
                Score score=trial.Risk(trial.damage);++candidates;
                if(Better(score,best)){chosen=mask;best=score;}
                previous=mask;
            }
            pairs+=trial.pairs;
            if(!chosen)return false;
            trial=*this;trial.pairs=0;
            for(unsigned k=0;k<size;++k)if(chosen&(1u<<k))trial.actors[ids[k]].point=goals[k];
            trial.Snapshot();pairs+=trial.pairs;
            if(!Better(trial.Risk(trial.damage),Risk(damage)))return false;
            for(unsigned k=0;k<size;++k)if(chosen&(1u<<k))
            {actors[ids[k]].point=goals[k];moved[ids[k]]=true;++accepted;}
            damage=trial.damage;edges=trial.edges;
            return true;
        }
        // Four movable actors in a rotating window, six candidates each. A
        // blocked actor cannot starve the rest of the raid. Validate first
        // choices across the window before retrying alternate directions.
        // Only the moved actor's incident edges change; at most four native
        // probes per call, including projected endpoints that fail rescoring.
        template<class Candidates,class Validate>
        void Improve(Candidates make,Validate validate,unsigned begin=0)
        {
            if(!HasWork() || Risk(damage).total<=0.1f)return;
            struct Option {Point point;Score score;};
            struct Work {unsigned pick=0,size=0,next=0;bool done=false;std::array<Option,6> ranked{};};
            std::array<Work,4> work{};unsigned jobs=0;
            unsigned probes=0;
            auto tryNext=[&](Work& job)
            {
                unsigned const pick=job.pick;
                if(job.done || job.next==job.size || probes>=4)return;
                Point goal=job.ranked[job.next++].point;++probes;
                if(!validate(pick,goal))return;
                std::array<float,Limit> bestOut{},bestIn{},bestValues=damage;
                bestValues[pick]=0;
                for(unsigned j=0;j<count;++j)if(j!=pick)
                {
                    float d=Distance(goal,actors[j].point);++pairs;
                    bestOut[j]=Edge(pick,j,d);bestIn[j]=Edge(j,pick,d);
                    bestValues[j]+=bestOut[j]-edges[pick][j];bestValues[pick]+=bestIn[j];
                }
                if(!Better(Risk(bestValues),Risk(damage)))return;
                actors[pick].point=goal;damage=bestValues;moved[pick]=true;++accepted;
                job.done=true;
                for(unsigned j=0;j<count;++j)if(j!=pick)
                {edges[pick][j]=bestOut[j];edges[j][pick]=bestIn[j];}
            };
            for(unsigned offset=0;offset<count && jobs<work.size();++offset)
            {
                unsigned const pick=(begin+offset)%count;
                if(moved[pick] || !actors[pick].movable || (actors[pick].distance<=0.1f && !actors[pick].skill))continue;
                auto& job=work[jobs++];job.pick=pick;
                auto const options=make(pick);
                Score const current=Risk(damage);
                for(Point const& candidate:options)
                {
                    ++candidates;
                    bool skill=actors[pick].skill && Distance(candidate,actors[pick].skillPoint)<0.01f;
                    if(!skill && Distance(candidate,actors[pick].point)>actors[pick].distance+0.001f)continue;
                    bool duplicate=Distance(candidate,actors[pick].point)<0.01f;
                    for(unsigned k=0;k<job.size;++k)duplicate|=Distance(candidate,job.ranked[k].point)<0.01f;
                    if(duplicate)continue;
                    auto values=damage;float incoming=0;
                    for(unsigned j=0;j<count;++j)if(j!=pick)
                    {
                        float d=Distance(candidate,actors[j].point);++pairs;
                        values[j]+=Edge(pick,j,d)-edges[pick][j];incoming+=Edge(j,pick,d);
                    }
                    values[pick]=incoming;Score score=Risk(values);
                    if(Better(score,current) && job.size<job.ranked.size())job.ranked[job.size++]={candidate,score};
                }
                // Better deliberately has score tolerances, so it is not a
                // strict weak ordering for std::sort.
                for(unsigned i=0;i<job.size;++i)
                    for(unsigned j=i+1;j<job.size;++j)
                        if(Better(job.ranked[j].score,job.ranked[i].score))std::swap(job.ranked[i],job.ranked[j]);
                // Rank the next actor after committing this one: its best
                // direction must account for already reserved destinations.
                tryNext(job);
            }
            for(unsigned round=1;round<6 && probes<4;++round)
                for(unsigned turn=0;turn<jobs && probes<4;++turn)
                    tryNext(work[turn]);
        }
        // Build a joint destination proposal before admitting any native path.
        // Global expansion seeds can cross coordinate descent's local minima;
        // bounded refinement reduces deaths, safety deficits, then total damage.
        // Proposals are unchecked: only native-admitted actual endpoints may
        // enter CommitBatch, which compares again before publishing a subset.
        Plan Propose(bool joint=true) const
        {
            Plan best=*this;
            best.pairs=best.candidates=best.accepted=0;best.moved.fill(false);
            if(!HasWork() || Risk(damage).total<=0.1f)return best;
            unsigned workPairs=0,workCandidates=0;
            Point center{};
            for(unsigned i=0;i<count;++i)
            {center.x+=actors[i].point.x;center.y+=actors[i].point.y;center.z+=actors[i].point.z;}
            center.x/=count;center.y/=count;center.z/=count;
            for(unsigned seed=0;joint && seed<3;++seed)
            {
                Plan trial=*this;
                for(unsigned i=0;i<count;++i)if(actors[i].movable && actors[i].distance>0.1f)
                {
                    Point const p=actors[i].point;
                    float dx=p.x-center.x,dy=p.y-center.y,d=std::hypot(dx,dy);
                    if(d<0.01f){float a=i*2.39996323f;dx=std::cos(a);dy=std::sin(a);d=1;}
                    float step=seed==0?d*0.5f:seed==1?d:actors[i].distance;
                    step=std::min(step,actors[i].distance);
                    trial.actors[i].point={p.x+dx*step/d,p.y+dy*step/d,p.z};++workCandidates;
                }
                trial.Snapshot();workPairs+=trial.pairs;
                if(Better(trial.Risk(trial.damage),best.Risk(best.damage)))best=trial;
            }
            for(unsigned sweep=0;sweep<2;++sweep)
            {
                bool changed=false;
                for(unsigned i=0;i<count;++i)if(actors[i].movable && actors[i].distance>0.1f)
                {
                    Point const origin=actors[i].point,p=best.actors[i].point;
                    float fx=0,fy=0;
                    for(unsigned j=0;j<count;++j)if(i!=j)
                    {
                        float dx=p.x-best.actors[j].point.x,dy=p.y-best.actors[j].point.y;
                        float scale=(best.edges[i][j]+best.edges[j][i])/(dx*dx+dy*dy+1);
                        fx+=dx*scale;fy+=dy*scale;
                    }
                    float angle=std::hypot(fx,fy)>0.01f?std::atan2(fy,fx)
                        :std::atan2(origin.y-center.y,origin.x-center.x)+i*2.39996323f;
                    Point chosen=p;auto chosenValues=best.damage;
                    std::array<float,Limit> chosenOut{},chosenIn{};
                    Score score=best.Risk(best.damage);
                    for(unsigned option=0;option<13;++option)
                    {
                        Point candidate=origin;
                        if(option)
                        {
                            float a=angle+((option-1)%6)*1.0471975512f;
                            float distance=actors[i].distance*(option<=6?1.0f:0.5f);
                            candidate={origin.x+distance*std::cos(a),origin.y+distance*std::sin(a),origin.z};
                        }
                        ++workCandidates;
                        if(Distance(candidate,p)<0.01f)continue;
                        auto values=best.damage;values[i]=0;
                        std::array<float,Limit> out{},in{};
                        for(unsigned j=0;j<count;++j)if(i!=j)
                        {
                            float d=Distance(candidate,best.actors[j].point);++workPairs;
                            out[j]=best.Edge(i,j,d);in[j]=best.Edge(j,i,d);
                            values[j]+=out[j]-best.edges[i][j];values[i]+=in[j];
                        }
                        Score next=best.Risk(values);
                        if(Better(next,score)){score=next;chosen=candidate;chosenValues=values;chosenOut=out;chosenIn=in;}
                    }
                    if(Distance(chosen,p)>0.01f)
                    {
                        changed=true;best.actors[i].point=chosen;best.damage=chosenValues;
                        for(unsigned j=0;j<count;++j)if(i!=j)
                        {best.edges[i][j]=chosenOut[j];best.edges[j][i]=chosenIn[j];}
                    }
                }
                if(!changed || best.Risk(best.damage).deaths==0)break;
            }
            // A healer can trade surplus geometric spacing for an earlier cast,
            // only when the shorter endpoint preserves survival and safety.
            // This is a preference, never a hard escape-distance restriction.
            for(unsigned i=0;i<count;++i)if(actors[i].movable && actors[i].preferred>0)
            {
                Point const origin=actors[i].point,p=best.actors[i].point;
                float const d=Distance(origin,p),step=actors[i].preferred;
                if(d<=step)continue;
                Plan trial=best;trial.pairs=0;
                trial.Relocate(i,{origin.x+(p.x-origin.x)*step/d,origin.y+(p.y-origin.y)*step/d,origin.z+(p.z-origin.z)*step/d});
                workPairs+=trial.pairs;
                Score const before=best.Risk(best.damage),after=trial.Risk(trial.damage);
                if(after.deaths<=before.deaths && after.margin<=before.margin+0.001f)best=trial;
            }
            best.accepted=0;
            for(unsigned i=0;i<count;++i)
            {best.moved[i]=actors[i].movable && Distance(actors[i].point,best.actors[i].point)>0.1f;best.accepted+=best.moved[i];}
            best.pairs=workPairs;best.candidates=workCandidates;
            return best;
        }
    };
}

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
        return BearingOffset+sector*width+((rank+0.5f)/std::max(1u,count)-0.5f)*width;
    }
    inline float SeatAngleStep(unsigned count)
    {
        return 2*Pi/(Sectors*std::max(1u,count));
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

namespace ai::gruul
{
    namespace
    {
        using Point=scatter::Point;
        using Key=std::tuple<uint32,uint32>; // instance, raid
        struct Goal { Point point;Movement::PointsArray path;bool valid=false;uint32 spell=0;bool repair=false; };
        struct Member
        {
            encountergroup::ReadyMember role;
            Goal goal;
            scatter::Budget budget;
            unsigned stack=99;
            float speed=-1;
            uint32 skill=0;
            bool returnChargePending=false,knockbackSeen=false;
            uint32 carryAt=0,carryLogAt=0;
            uint32 meleeTryAt=0;
            uint32 jumpTryAt=0;
            bool navigationFailed=false,jumpFailed=false;
            bool escapeActive=false;
            bool scatterMove=false;
            Point proposalPoint;
            bool proposalMade=false,proposalValid=false;
            unsigned scatterCandidate=0;
            Point scatterCandidateOrigin;
            uint32 routeRejectAt=0,proposalRetryAt=0,goalLogAt=0,recenterLogAt=0;
            uint64 routeRejects=0,proposalRetries=0,goalInvalids=0,prefixContinues=0;
            char const* routeRejectReason=nullptr;char const* proposalRetryReason=nullptr;char const* goalReason=nullptr;
            unsigned healthBand=0;
            Goal normalGoal;
            Point normalPlanPoint;
            bool normalPlanned=false,enteredRoom=false;
            unsigned requestedSector=5,sector=0,seatRank=0,seatCount=0,normalCandidate=0;
            bool inner=false,normalActive=false,normalArrived=false;
            uint32 normalRetryAt=0,normalCheckAt=0;
        };
        struct HumanSample { Point point;unsigned healthBand; };
        struct State
        {
            ObjectGuid boss;
            encountergroup::ReadyDuties duties;
            std::vector<Member> members;
            std::map<unsigned,HumanSample> humans;
            Point center;
            bool stageEntrance=false;
            // [统一危险模型] 与莫加尔一致：来源/半径/判定都走 hazard::，不再自建 Circle。
            std::vector<hazard::Hazard> hazards;
            std::uint64_t generation=0;
            uint32 updated=0,logAt=0,phaseAt=0,combatAt=0,silenceAt=0,coeffAt=0,hazardsAt=0;
            std::array<float,625> coeffs{};
            std::array<unsigned,25> coeffGuids{};
            unsigned coeffCount=0;
            bool coeffValid=false;
            uint32 normalPathAt=0,auditAt=0,normalLayoutTryAt=0;
            bool normalLayoutReady=false;
            std::vector<formation::LayoutMember> failedLayout;
            uint32 layoutGroundFailedAt=0;
            formation::RouteSearchBudget normalSearchBudget;
            botmove::HazardEscapeBudget escapeBudget;
            unsigned cursor=0,repairsLeft=4,repairCandidates=0,normalCursor=0;
            unsigned mainTank=0,offTank=0;
            bool jointMade=false;
            bool repairPending=true;
            bool scatter=false,resolved=false,started=false,invalid=false,initialPositioned=false;
            std::map<unsigned,unsigned> charges;
            uint64 batches=0,geometry=0,paths=0,los=0,micros=0,maxMicros=0,denied=0;
            unsigned normalSearches=0,normalDeferred=0,layoutSearches=0,layoutCached=0;
            unsigned escapeMoves=0,escapeBlocked=0;
        };
        std::recursive_mutex mutex;
        std::map<Key,State> states;
        uint32 pathFrame=0;
        unsigned pathCount=0,losCount=0;
        void ProbeFrame()
        {
            uint32 const tick=WorldTimer::tickTime();
            if(tick-pathFrame>=50){pathFrame=tick;pathCount=losCount=0;}
        }
        void TraceMemberRoute(State& state,Player* bot,char const* stage,char const* reason,
            Point const* goal=nullptr,float budget=-1.0f)
        {
            if(!bot)return;
            Member* member=nullptr;
            for(auto& item:state.members)
                if(item.role.member.guid==bot->GetGUIDLow()){member=&item;break;}
            if(!member)return;
            uint32 now=WorldTimer::getMSTime();
            uint32* last=nullptr;char const** lastReason=nullptr;
            if(std::strcmp(stage,"route-reject")==0)
            {++member->routeRejects;last=&member->routeRejectAt;lastReason=&member->routeRejectReason;}
            else if(std::strcmp(stage,"proposal-retry")==0)
            {++member->proposalRetries;last=&member->proposalRetryAt;lastReason=&member->proposalRetryReason;}
            else
            {
                if(std::strcmp(stage,"continue-prefix")==0)++member->prefixContinues;
                else ++member->goalInvalids;
                last=&member->goalLogAt;lastReason=&member->goalReason;
            }
            bool const changed=!*lastReason || std::strcmp(*lastReason,reason)!=0;
            *lastReason=reason;
            if(changed || !*last || now-*last>=1000)
            {
                *last=now;
                if(goal)
                    sLog.outString("[GRUUL-ROUTE] inst=%u member=%u scatter=%u stage=%s reason=%s from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f budget=%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),unsigned(state.scatter),stage,reason,
                        bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),goal->x,goal->y,goal->z,budget);
                else
                    sLog.outString("[GRUUL-ROUTE] inst=%u member=%u scatter=%u stage=%s reason=%s from=%.3f,%.3f,%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),unsigned(state.scatter),stage,reason,
                        bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            }
        }
        bool Eligible(Player* p)
        {return p && p->IsInWorld() && !p->IsBeingTeleported() && p->GetMapId()==565 && p->GetGroup();}
        Key Scope(Player* p){return {p->GetInstanceId(),p->GetGroup()->GetId()};}
        Player* Resolve(Player* p,unsigned guid)
        {
            Player* member=p->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,guid));
            return Eligible(member) && member->IsInMap(p) && member->GetGroup()==p->GetGroup()?member:nullptr;
        }
        bool InProgress(InstanceData const* instance)
        {return instance && instance->GetData(TYPE_GRUUL_EVENT)==IN_PROGRESS;}
        GameObject const* EntranceGate(Player* scope)
        {
            auto const* instance=dynamic_cast<instance_gruuls_lair const*>(scope->GetMap()->GetInstanceData());
            return instance?instance->GetSingleGameObjectFromStorage(GO_PORT_GRONN_2,true):nullptr;
        }
        GameObject const* ClosedGate(Player* scope)
        {
            if(!InProgress(scope->GetMap()->GetInstanceData()))return nullptr;
            GameObject const* gate=EntranceGate(scope);
            return gate && gate->GetGoState()==GO_STATE_READY?gate:nullptr;
        }
        bool OutsideGate(Player const* player,GameObject const* gate)
        {
            // Portcullis 184662 spans the Y axis. Gruul's room is on its higher-X side.
            return gate && player->GetPositionX()<gate->GetPositionX();
        }
        bool ClearOfGate(Player const* player,GameObject const* gate)
        {
            return player->GetPositionX()>=gate->GetPositionX()+5.0f;
        }
        bool RaidInside(Player* scope,GameObject const* gate)
        {
            if(!gate || gate->GetGoState()!=GO_STATE_ACTIVE)return false;
            for(auto const& slot:scope->GetGroup()->GetMemberSlots())
            {
                Player* player=Resolve(scope,slot.guid.GetCounter());
                if(!player || (!player->IsGameMaster() && (!player->IsAlive() || !ClearOfGate(player,gate))))return false;
            }
            return true;
        }
        Player* ResolveInRoom(Player* scope,unsigned guid,GameObject const* gate)
        {
            Player* member=Resolve(scope,guid);
            return member && !OutsideGate(member,gate)?member:nullptr;
        }
        Point Position(Unit* u){return {u->GetPositionX(),u->GetPositionY(),u->GetPositionZ()};}
        State* Find(Player* p)
        {
            if(!Eligible(p))return nullptr;
            auto it=states.find(Scope(p));
            if(it==states.end() || it->second.invalid || !it->second.duties.plan.membership.count(p->GetGUIDLow()))return nullptr;
            return &it->second;
        }
        bool BindCenter(Unit* boss,Point& center,State* previous)
        {
            center=Position(boss);
            if(partypos::TerrainOK(boss->GetMap(),center.z,center.x,center.y,center.z))return true;
            if(previous)previous->invalid=true;
            return false;
        }
        Player* Main(Player* scope,State const& state)
        {
            GameObject const* gate=ClosedGate(scope);
            // An explicit raid MT keeps the agreed duty across temporary aggro
            // changes. A dead/absent MT releases it to the existing live tank pool.
            if(Player* tank=ResolveInRoom(scope,state.duties.manualMainTank,gate);tank && tank->IsAlive())return tank;
            // Without an explicit MT, preserve the native holder preference.
            if(Creature* boss=scope->GetMap()->GetCreature(state.boss);boss && boss->IsAlive())
                if(Unit* victim=boss->GetVictim();victim && victim->IsAlive())
                    for(unsigned guid:state.duties.gruulTanks)
                        if(Player* tank=ResolveInRoom(scope,guid,gate);tank==victim)return tank;
            for(unsigned slot:{0u,1u,2u})
                if(Player* p=ResolveInRoom(scope,state.duties.gruulTanks[slot],gate);p && p->IsAlive())return p;
            return nullptr;
        }
        Player* Off(Player* scope,State const& state,Player* main)
        {
            GameObject const* gate=ClosedGate(scope);
            for(unsigned slot:{0u,1u,2u})
                if(Player* p=ResolveInRoom(scope,state.duties.gruulTanks[slot],gate);p && p!=main && p->IsAlive())return p;
            return nullptr;
        }
        bool ManualOpening(Player* bot,Unit* boss)
        {
            PullStrategy* pull=bot && bot->GetPlayerbotAI()?PullStrategy::Get(bot->GetPlayerbotAI()):nullptr;
            return pull && pull->GetTarget()==boss && pull->HasPendingManualPull();
        }
        bool EntrancePathSafe(Player* bot,Creature* boss,Movement::PointsArray const& path)
        {
            pullback::Point const center{boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()};
            float const radius=boss->GetAttackDistance(bot)+2.0f;
            for(size_t i=1;i<path.size();++i)
            {
                auto const& a=path[i-1];
                auto const& b=path[i];
                if(pullback::SegmentDistance(center,{a.x,a.y,a.z},{b.x,b.y,b.z})<=radius)return false;
            }
            return true;
        }
        spread::Point const EntranceTerrace{178.031f,373.566f,0.628656f};
        void StageEntrance(PlayerbotAI* ai,State& state,Creature* boss)
        {
            Player* bot=ai->GetBot();
            if(bot->IsInCombat())return;
            GameObject const* gate=EntranceGate(bot);
            if(ManualOpening(Main(bot,state),boss) && RaidInside(bot,gate))
            {
                state.stageEntrance=false;
                botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return;
            }
            if(!gate || gate->GetGoState()!=GO_STATE_ACTIVE || ClearOfGate(bot,gate))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return;
            }
            MotionMaster& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.ReserveBotMovement(MovementOwner::BossMechanic) || !ai->CanMove())return;
            // Walk to the entry terrace using the native route, staying beyond
            // Gruul's detection radius on every leg of that route.
            if(!encounterposition::MoveToPoint(bot,EntranceTerrace,
                [bot,boss](Movement::PointsArray const& path){return EntrancePathSafe(bot,boss,path);}))
                botmove::Hold(bot,MovementOwner::BossMechanic);
        }
        void FinishOpening(PlayerbotAI* ai,Unit* boss)
        {
            PullStrategy* pull=PullStrategy::Get(ai);
            if(!boss || !boss->IsInCombat() || !pull || pull->GetTarget()!=boss)return;
            // The bound encounter now owns the carry destination. Retire the
            // ranged opener's return through its public cleanup path so its old
            // rally point cannot hold every DPS until the 30-second timeout.
            PullEndAction finish(ai);Event event("Gruul combat positioning");
            finish.Execute(event);
        }
        void AssignNormalSectors(Player* scope,State& s)
        {
            Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            std::vector<formation::Seat> seats;
            for(auto const& m:s.members)
            {
                formation::Seat seat;seat.guid=m.role.member.guid;seat.subgroup=m.role.subgroup;
                seat.inner=m.inner;seat.healer=m.role.member.healer;seat.requestedSector=m.requestedSector;seats.push_back(seat);
            }
            // Native aggro may exchange the two bear duties after ready check.
            // Move the GUIDs between their occupied inner sectors as a pair so
            // the new carry owner and the complete board share the -7 yd seat.
            auto anchor=[&](Player* actor,unsigned sector)
            {
                if(!actor)return;
                auto actorSeat=std::find_if(seats.begin(),seats.end(),[&](auto const& seat){return seat.guid==actor->GetGUIDLow();});
                auto oldSeat=std::find_if(seats.begin(),seats.end(),[&](auto const& seat){return seat.inner && seat.requestedSector==sector;});
                if(actorSeat!=seats.end() && oldSeat!=seats.end())std::swap(actorSeat->requestedSector,oldSeat->requestedSector);
            };
            anchor(main,formation::MainSector);anchor(off,formation::OffSector);
            for(auto const& seat:formation::Assign(seats,main?main->GetGUIDLow():0,off?off->GetGUIDLow():0))
                for(auto& m:s.members)if(m.role.member.guid==seat.guid)
                {
                    if(m.sector!=seat.sector || m.seatRank!=seat.rank || m.seatCount!=seat.count)
                    {
                        s.normalLayoutReady=false;s.normalLayoutTryAt=0;
                        for(auto& other:s.members)other.normalPlanned=false;
                        m.normalGoal.valid=m.normalActive=m.normalArrived=false;m.normalRetryAt=0;m.normalCandidate=0;
                        if(Player* p=Resolve(scope,seat.guid))botmove::StopOwned(p,MovementOwner::Seat);
                    }
                    m.sector=seat.sector;m.seatRank=seat.rank;m.seatCount=seat.count;break;
                }
        }
        void RefreshTankRoles(Player* scope,State& state)
        {
            Player* main=Main(scope,state);Player* off=Off(scope,state,main);
            unsigned mainGuid=main?main->GetGUIDLow():0,offGuid=off?off->GetGUIDLow():0;
            if(state.mainTank==mainGuid && state.offTank==offGuid)return;
            if(state.mainTank!=mainGuid && !state.scatter)
                if(Player* previous=Resolve(scope,state.mainTank))
                {
                    tankcarry::Stop(previous,ai::combatmovement::StateOf(previous).bossCarry,MovementOwner::BossMechanic);
                    botmove::StopOwned(previous,MovementOwner::BossMechanic);
                }
            sLog.outString("[GRUUL-TANK] inst=%u raid=%u main=%u off=%u previous=%u",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),mainGuid,offGuid,state.mainTank);
            state.mainTank=mainGuid;state.offTank=offGuid;
            AssignNormalSectors(scope,state);
        }
        bool Controlled(Player* p)
        {
            return !p->IsAlive() || p->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL|UNIT_STAT_ROOT|UNIT_STAT_PROPELLED)
                || p->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE
                || p->movespline->IsFalling() || p->m_movementInfo.HasMovementFlag(MovementFlags(MOVEFLAG_FALLING|MOVEFLAG_FALLINGFAR));
        }
        bool InHazard(Player* p,State const& s)
        {
            for(auto const& h:s.hazards)
                if(hazard::HazardBlocks(p,h,p->GetPositionX(),p->GetPositionY(),p->GetPositionZ()))return true;
            return false;
        }
        // Shared tactical admission checks the destination of the native route.
        bool Safe(Player* bot,Movement::PointsArray const& path,std::vector<hazard::Hazard> const& hazards)
        {return botmove::HazardPathSafe(bot,hazards,path);}
        bool AssignedTank(Player* bot,State const& s)
        {return std::find(s.duties.gruulTanks.begin(),s.duties.gruulTanks.end(),bot->GetGUIDLow())!=s.duties.gruulTanks.end();}
        bool TankMeleePath(Player* bot,State const& s,Movement::PointsArray const& path)
        {
            if(!AssignedTank(bot,s))return true;
            Creature* boss=bot->GetMap()->GetCreature(s.boss);
            if(!boss || path.empty())return false;
            float const reach=std::max(0.0f,bot->GetCombinedCombatReach(boss,true)-0.5f);
            float const limit=std::max(reach,scatter::Distance(Position(bot),Position(boss)));
            auto const& end=path.back();
            float const distance=scatter::Distance({end.x,end.y,end.z},Position(boss));
            return std::isfinite(distance) && distance<=limit+0.05f;
        }
        bool RecoverTankMelee(PlayerbotAI* ai,Creature* boss,State& s,Member& m,uint32 now)
        {
            Player* bot=ai->GetBot();
            if(!AssignedTank(bot,s) || bot->CanReachWithMeleeAttack(boss))return false;
            // Landing outside melee is recovery, before either formation or
            // Shatter spacing. Native charge has already had its first chance.
            if(m.meleeTryAt && now-m.meleeTryAt<500)return true;
            m.meleeTryAt=now?now:1;
            botmove::StopOwned(bot,MovementOwner::Seat);
            auto& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.CanChangeMovement())return true;
            PathFinder finder(bot,true);
            if(!finder.calculate(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ())
                || !finder.IsPathExecutable() || !finder.IsPathComplete())
            {m.navigationFailed=true;return true;}
            auto path=finder.getPath();
            float const reach=bot->GetCombinedCombatReach(boss,true)*0.8f;
            for(size_t i=1;i<path.size();++i)
                if(scatter::Distance({path[i].x,path[i].y,path[i].z},Position(boss))<reach)
                {path.resize(i+1);break;}
            if(path.size()<2 || !botmove::RouteAroundHazards(bot,s.hazards,path)
                || !TankMeleePath(bot,s,path))return true;
            m.navigationFailed=false;
            botmove::PathOptions options;
            options.admits=[&](Movement::PointsArray const& p){return TankMeleePath(bot,s,p) && Safe(bot,p,s.hazards);};
            botmove::MoveAlongPath(bot,path,options);
            return true;
        }
        bool RecoverNavigation(PlayerbotAI* ai,Creature* boss,State& s,Member& member,uint32 now)
        {
            if(!member.navigationFailed)return false;
            Player* bot=ai->GetBot();
            if(ai->IsJumping())return true;
            if(!bot->movespline->Finalized())return false;
            if(member.jumpTryAt && now-member.jumpTryAt<1000 && (member.jumpFailed || !s.scatter))return false;
            MotionMaster::MovementScope owner(*bot->GetMotionMaster(),MovementOwner::Escape);
            ProbeFrame();if(pathCount>=4)return false;
            ++pathCount;++s.paths;
            PathFinder finder(bot,true);
            if(finder.calculate(boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),false)
                && finder.IsPathExecutable() && finder.IsPathComplete())
            {member.navigationFailed=member.jumpFailed=false;member.jumpTryAt=now?now:1;return false;}
            member.jumpTryAt=now?now:1;
            G3D::Vector3 const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            // Reuse the ordinary bot jump. A landing may still be off mesh:
            // retry ground navigation at every landing, otherwise jump toward
            // the Boss again. Throttle repeat connectivity checks in normal play.
            bool const jumped=botmove::TryRecoveryJump(bot,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),
                [&](Movement::PointsArray const& path)
                {
                    return Safe(bot,path,s.hazards) && TankMeleePath(bot,s,path);
                });
            member.jumpFailed=!jumped;
            if(jumped)
            {
                member.goal.valid=member.normalGoal.valid=member.normalActive=member.normalArrived=false;
                member.proposalMade=member.proposalValid=false;
                sLog.outString("[GRUUL-RECOVERY-JUMP] guid=%u from=%.3f,%.3f,%.3f boss=%.3f,%.3f,%.3f",
                    bot->GetGUIDLow(),start.x,start.y,start.z,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
            }
            return jumped;
        }
        bool SafeNativePrefix(Player* bot,State const& state,Movement::PointsArray* remaining=nullptr)
        {
            if(Controlled(bot) || bot->movespline->Finalized() || !bot->movespline->HasNavmeshPath()
                || !bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))return false;
            auto const& spline=bot->movespline->_Spline();
            Movement::PointsArray suffix{bot->movespline->ComputePosition()};
            for(int32 i=bot->movespline->GetRawPathIndex()+1;i<=spline.last();++i)
                suffix.push_back(spline.getPoint(i));
            if(suffix.size()<2 || !Safe(bot,suffix,state.hazards) || !TankMeleePath(bot,state,suffix))return false;
            if(remaining)*remaining=std::move(suffix);
            return true;
        }
        bool ContinueNativePrefix(Player* bot,State& state,char const* reason)
        {
            if(SafeNativePrefix(bot,state))
            {TraceMemberRoute(state,bot,"continue-prefix",reason);return true;}
            if(Controlled(bot) || bot->movespline->Finalized() || !bot->movespline->HasNavmeshPath()
                || !bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))return false;
            // A new cave-in may invalidate only a later segment. Keep the
            // collision-checked native prefix up to its first unsafe segment.
            auto const& spline=bot->movespline->_Spline();
            Movement::PointsArray prefix{bot->movespline->ComputePosition()},accepted;
            for(int32 i=bot->movespline->GetRawPathIndex()+1;i<=spline.last();++i)
            {
                auto const begin=prefix.back(),end=spline.getPoint(i);
                prefix.push_back(end);
                if(Safe(bot,prefix,state.hazards)){accepted=prefix;continue;}
                // While starting inside a cave-in, Safe only accepts a path
                // once it has actually exited; keep checking that native exit.
                if(accepted.empty())
                {
                    Movement::PointsArray stationary{prefix.front(),prefix.front()};
                    if(!Safe(bot,stationary,state.hazards))continue;
                }
                prefix.pop_back();float lo=0,hi=1;
                for(unsigned n=0;n<8;++n)
                {
                    float mid=(lo+hi)*0.5f;auto candidate=prefix;
                    candidate.push_back(begin+(end-begin)*mid);
                    if(Safe(bot,candidate,state.hazards))lo=mid;else hi=mid;
                }
                // Stop short of the unsafe boundary, never on/in the cave-in.
                float const length=(end-begin).length();
                lo=std::max(0.0f,lo-(length>0?0.05f/length:0.0f));
                prefix.push_back(begin+(end-begin)*lo);
                if(Safe(bot,prefix,state.hazards))accepted=std::move(prefix);
                break;
            }
            float length=0;for(size_t i=1;i<accepted.size();++i)length+=(accepted[i]-accepted[i-1]).length();
            if(length<=0.1f || !TankMeleePath(bot,state,accepted))return false;
            botmove::PathOptions options;
            options.complete=false;
            options.admits=[bot,&state](Movement::PointsArray const& path){return Safe(bot,path,state.hazards) && TankMeleePath(bot,state,path);};
            botmove::HazardRouteValidationScope validation(bot);
            if(!botmove::MoveAlongPath(bot,accepted,options))return false;
            TraceMemberRoute(state,bot,"continue-prefix","trim-before-new-hazard");return true;
        }
        bool Route(Player* bot,Point& point,State& state,float maxLength,Goal& goal,bool shortStep=false,bool repair=false)
        {
            if(!ai::movementplanning::Frame::Allowed())return false;
            ProbeFrame();
            auto reject=[&](char const* reason)
            {
                if(std::strcmp(reason,"no-path")==0)
                    for(auto& member:state.members)if(member.role.member.guid==bot->GetGUIDLow())member.navigationFailed=true;
                TraceMemberRoute(state,bot,"route-reject",reason,&point,maxLength);
                return false;
            };
            if(repair && !state.repairsLeft)return reject("repair-budget");
            if(repair && state.repairCandidates>=state.repairsLeft)return reject("repair-batch-reserved");
            if(pathCount>=4){++state.denied;return reject("probe-budget");}
            ++pathCount;++state.paths;
            if(!MaNGOS::IsValidMapCoord(point.x,point.y,point.z))return reject("coordinate");
            float z;
            if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,z))
            {
                // Keep a reachable fraction of a ray that ends beyond the floor.
                if(!shortStep)return reject("height");
                point.x=(point.x+bot->GetPositionX())*0.5f;
                point.y=(point.y+bot->GetPositionY())*0.5f;
                if(!partypos::TerrainOK(bot->GetMap(),point.z,point.x,point.y,z))return reject("height");
            }
            if(!shortStep && std::fabs(z-point.z)>5)return reject("height");
            point.z=z;
            G3D::Vector3 const start(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
            G3D::Vector3 const end(point.x,point.y,point.z);
            Movement::PointsArray path;
            bool complete=true;
            bool const nativeObstacles=botmove::UsesGroundObstacles(bot,state.hazards)
                && (!shortStep || botmove::OutsideHazards(bot,state.hazards,end));
            if(nativeObstacles)
            {
                if(!botmove::FindGroundRoute(bot,state.hazards,start,end,path,&complete))return reject("hazard-route");
            }
            else
            {
                PathFinder finder(bot,true);
                if(!finder.calculate(start,end,false) || !finder.IsPathExecutable())return reject("no-path");
                complete=finder.IsPathComplete();
                path=finder.getPath();
            }
            if(!shortStep && !complete)return reject("incomplete");
            if(path.size()<2 || (!shortStep && (path.back()-G3D::Vector3(point.x,point.y,point.z)).length()>0.75f))return reject("endpoint");
            float length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(shortStep)
            {
                Movement::PointsArray step{path.front()};float left=maxLength;
                for(size_t i=1;i<path.size() && left>0;++i)
                {
                    auto const delta=path[i]-step.back();float const d=delta.length();
                    if(d>left){step.push_back(step.back()+delta*(left/d));break;}
                    step.push_back(path[i]);left-=d;
                }
                if(step.size()<2)return reject("empty-step");
                path=std::move(step);
                auto const end=path.back();point={end.x,end.y,end.z};
                length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            }
            if(length>maxLength+0.001f)return reject("distance-budget");
            // Judge only the executable native prefix that will actually be
            // walked. The projected endpoint is rescored by the scatter plan.
            auto const query=[&](G3D::Vector3 const& start,G3D::Vector3 const& end,Movement::PointsArray& leg)
            {
                if(pathCount>=4){++state.denied;return false;}
                ++pathCount;++state.paths;
                PathFinder detour(bot,true);
                if(!detour.calculate(start,end,false) || !detour.IsPathExecutable() || !detour.IsPathComplete())return false;
                leg=detour.getPath();return true;
            };
            if(nativeObstacles ? !Safe(bot,path,state.hazards)
                : !botmove::RouteAroundHazards(bot,state.hazards,path,false,query))return reject("hazard");
            if(auto const* gate=ClosedGate(bot))
            {
                float const edge=std::min(bot->GetPositionX(),gate->GetPositionX()+5.0f);
                if(path.back().x<edge)return reject("entrance");
            }
            if(!TankMeleePath(bot,state,path))return reject("tank-melee-range");
            length=0;for(size_t i=1;i<path.size();++i)length+=(path[i]-path[i-1]).length();
            if(length>maxLength+0.001f)return reject("detour-distance-budget");
            goal={point,path,true};goal.repair=repair;
            for(auto& member:state.members)if(member.role.member.guid==bot->GetGUIDLow())member.navigationFailed=false;
            if(repair)++state.repairCandidates;
            // The budget pays when Solve commits this candidate, not for a
            // rejected probe or a safe candidate rejected by the joint score.
            return true;
        }
        bool AcquiringMain(Player* bot,Creature* boss,State const& s)
        {
            Player* main=Main(bot,s);
            if(bot!=main)return false;
            auto const& carry=ai::combatmovement::StateOf(bot).bossCarry;
            // A live carry may open a melee gap. Once paused for actual threat,
            // allow normal approach again instead of waiting out of skill range.
            return boss->GetVictim()!=bot || (!bot->CanReachWithMeleeAttack(boss) && !carry.spline);
        }
        void DriveMain(PlayerbotAI* ai,Creature* boss,State& s,Member& member)
        {
            Player* bot=ai->GetBot();member.goal.valid=false;
            Player* main=Main(bot,s);
            if(bot!=main || AcquiringMain(bot,boss,s))
            {
                tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
                botmove::StopOwned(bot,MovementOwner::BossMechanic);
                return;
            }
            // Boss 被带离开怪中心后，由当前持怪坦克带回 center-7；中心本身不改。
            float const offset=std::hypot(boss->GetPositionX()-s.center.x,boss->GetPositionY()-s.center.y);
            uint32 const now=WorldTimer::getMSTime();
            if(offset>5.0f && (!member.recenterLogAt || now-member.recenterLogAt>=2000))
            {
                member.recenterLogAt=now?now:1;
                sLog.outString("[GRUUL-RECENTER] inst=%u tank=%u offset=%.2f boss=%.3f,%.3f,%.3f center=%.3f,%.3f,%.3f",
                    bot->GetInstanceId(),bot->GetGUIDLow(),offset,boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),
                    s.center.x,s.center.y,s.center.z);
            }
            encounterposition::FixedBossPoint point;
            point.boss=boss;point.center={s.center.x,s.center.y,s.center.z};
            point.seat={s.center.x-7,s.center.y,s.center.z};
            point.tolerance=4.0f;point.arrivalTolerance=2.0f;
            // The shared driver keeps carrying while the Boss targets this
            // tank; DPS admission owns the numeric threat margin.
            point.requireThreatLead=false;point.steerHazards=true;
            if(encounterposition::DriveBossToPoint(ai,bot,point,MovementOwner::BossMechanic,member.carryAt,member.carryLogAt))
                s.initialPositioned=true;
        }
        void Hazards(PlayerbotAI* ai,State& state)
        {
            uint32 const now=WorldTimer::tickTime();
            // 50ms 的 Solve 不需要每帧重扫危险；150ms 足够覆盖落石预警。
            if(state.hazardsAt && now-state.hazardsAt<150)return;
            state.hazardsAt=now?now:1;
            auto previous=state.hazards;
            state.hazards.clear();
            Player* bot=ai?ai->GetBot():nullptr;
            if(!bot||!bot->IsInWorld())return;
            // [统一危险模型] 地面/读条/自光环/脚本点/敌方增益地面/点名光环统一取；
            // 36240（Ground Slam 落石）即使暂时没覆盖队友也保留整圈，保持原绕行语义。
            std::list<hazard::Hazard> list;
            hazard::BuildHazards(bot,list,
                hazard::KindBit(hazard::HazardKind::GroundAoe)
                |hazard::KindBit(hazard::HazardKind::SelfAuraAoe)
                |hazard::KindBit(hazard::HazardKind::CastAoe)
                |hazard::KindBit(hazard::HazardKind::ScriptPoint)
                |hazard::KindBit(hazard::HazardKind::EnemyBuffGround)
                |hazard::KindBit(hazard::HazardKind::PlayerAura));
            auto* value=ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los");
            if(value)for(ObjectGuid guid:value->Get())
                if(DynamicObject* d=bot->GetMap()->GetDynamicObject(guid);
                    d && d->GetSpellId()==36240 && d->GetDuration()>0)
                {
                    hazard::Hazard zone;
                    zone.kind=hazard::HazardKind::GroundAoe;
                    zone.spell=36240;
                    zone.x=d->GetPositionX();zone.y=d->GetPositionY();zone.z=d->GetPositionZ();
                    zone.radius=d->GetRadius();
                    list.push_back(zone);
                }
            state.hazards.assign(list.begin(),list.end());
            if(previous.size()!=state.hazards.size()){state.repairPending=true;return;}
            for(size_t i=0;i<state.hazards.size();++i)
                if(std::hypot(previous[i].x-state.hazards[i].x,previous[i].y-state.hazards[i].y)>0.1f
                    ||previous[i].radius!=state.hazards[i].radius
                    ||previous[i].kind!=state.hazards[i].kind)
                {state.repairPending=true;break;}
        }
        void Report(State& s,Player* bot,char const* phase)
        {
            sLog.outString("[GRUUL-PLAN] inst=%u raid=%u phase=%s generation=%llu batches=%llu geometry=%llu paths=%llu los=%llu denied=%llu cpu_us=%llu max_us=%llu normal_searches=%u normal_deferred=%u layout_searches=%u layout_cached=%u escape_grants=%u escape_deferred=%u escape_moves=%u escape_blocked=%u",
                bot->GetInstanceId(),bot->GetGroup()->GetId(),phase,(unsigned long long)s.generation,
                (unsigned long long)s.batches,(unsigned long long)s.geometry,(unsigned long long)s.paths,
                (unsigned long long)s.los,(unsigned long long)s.denied,(unsigned long long)s.micros,(unsigned long long)s.maxMicros,
                s.normalSearches,s.normalDeferred,s.layoutSearches,s.layoutCached,s.escapeBudget.Grants(),
                s.escapeBudget.Deferrals(),s.escapeMoves,s.escapeBlocked);
        }
        Point NormalPoint(Player* p,Member const& member,Creature* boss,State const& s);
        bool NormalArrived(Player* bot,Member const& member,State const& s)
        {
            return member.normalGoal.valid && partypos::ReachedPoint2d(bot,member.normalGoal.point.x,member.normalGoal.point.y,formation::ArrivalTolerance);
        }
        bool NormalSectorAllowed(Point point,State const& s,Creature* boss,Member const& member)
        {
            // The five validated board bearings differ from the search lanes.
            if(!member.inner && member.normalPlanned && point.x==member.normalPlanPoint.x
                && point.y==member.normalPlanPoint.y)return true;
            Point const base=member.inner&&boss?Position(boss):s.center;
            float const angle=std::atan2(point.y-base.y,point.x-base.x);
            return member.inner ? formation::SectorAt(angle)==member.sector
                : formation::OwnBearing(angle,member.sector,member.seatRank,member.seatCount);
        }
        float HurtfulClearance(Player* p,Creature* boss)
        {
            // Hurtful Strike uses the boss's native horizontal melee reach,
            // including movement leeway. Keep arrival error outside that reach.
            return boss->GetCombinedCombatReach(p,true,MELEE_LEEWAY)+formation::ArrivalTolerance;
        }
        std::vector<hazard::Hazard> NormalHazards(Player* p,Creature* boss,State const& s,Member const& member)
        {
            auto zones=s.hazards;
            if(!member.inner)
            {
                hazard::Hazard zone;
                // Make the melee exclusion circle a native route obstacle, including
                // when a cave-in already requires ground obstacle navigation.
                zone.kind=hazard::HazardKind::GroundAoe;
                zone.x=boss->GetPositionX();zone.y=boss->GetPositionY();zone.z=boss->GetPositionZ();
                zone.radius=HurtfulClearance(p,boss)-hazard::HAZARD_MARGIN;
                zones.push_back(zone);
            }
            return zones;
        }
        bool EscapeDanger(PlayerbotAI* ai,Creature* boss,State& s,Member& member)
        {
            Player* bot=ai->GetBot();
            Point const at=Position(bot);
            bool const moving=!bot->movespline->Finalized() && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Escape);
            bool const avoidMelee=!s.scatter && !member.inner;
            auto release=[&]()
            {
                if(!member.escapeActive)return;
                s.escapeBudget.Release(bot->GetGUIDLow());
                combatmovement::StateOf(bot).escapeHazards.searchCursor=0;
                member.escapeActive=false;
            };
            if(!moving && (!avoidMelee || std::hypot(at.x-boss->GetPositionX(),at.y-boss->GetPositionY())>HurtfulClearance(bot,boss))
                && !InHazard(bot,s) && partypos::SafeFromHazards(bot,at.x,at.y))
            {
                release();
                return false;
            }
            auto zones=avoidMelee?NormalHazards(bot,boss,s,member):s.hazards;
            for(auto const& local:hazard::CurrentHazards(bot))
                if(std::none_of(zones.begin(),zones.end(),[&](hazard::Hazard const& seen)
                    {
                        return seen.kind==local.kind && seen.spell==local.spell && seen.source==local.source
                            && seen.x==local.x && seen.y==local.y && seen.z==local.z && seen.radius==local.radius;
                    }))zones.push_back(local);
            if(!moving && botmove::OutsideHazards(bot,zones,{at.x,at.y,at.z}))
            {
                release();
                return false;
            }
            tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::Seat);
            if(member.goal.valid || member.normalGoal.valid)TraceMemberRoute(s,bot,"goal-invalid","hazard-escape");
            member.scatterMove=member.goal.valid=member.normalGoal.valid=member.normalActive=member.normalArrived=false;
            member.proposalMade=member.proposalValid=false;
            member.scatterCandidate=0;
            member.escapeActive=true;
            botmove::HazardPathAdmission admits;
            if(AssignedTank(bot,s))admits=[&](Movement::PointsArray const& path){return TankMeleePath(bot,s,path);};
            uint32 const spline=bot->movespline->GetId();
            auto const escape=botmove::EscapeFromHazards(bot,zones,s.escapeBudget,admits);
            if(escape==botmove::HazardEscape::Blocked)++s.escapeBlocked;
            if(escape==botmove::HazardEscape::Moving && bot->movespline->GetId()!=spline)
            {++s.escapeMoves;member.navigationFailed=false;}
            if(escape==botmove::HazardEscape::NotNeeded){release();return false;}
            (void)dpsfsm::TickEmergencyInstants(ai);
            return true;
        }
        bool NormalRangeAllowed(Player* p,Point const& point,Creature* boss,Member const& member,Point const* expectedBoss=nullptr)
        {
            if(!boss)return false;
            Point const reference=expectedBoss?*expectedBoss:Position(boss);
            float const distance=scatter::Distance(point,reference);
            if(member.inner)return distance+0.5f<p->GetCombinedCombatReach(boss,true);
            if(std::hypot(point.x-boss->GetPositionX(),point.y-boss->GetPositionY())<=HurtfulClearance(p,boss))return false;
            if(std::hypot(point.x-reference.x,point.y-reference.y)<=HurtfulClearance(p,boss))return false;
            if(member.role.member.healer)return true;
            if(distance+0.5f>=partypos::UsableCombatCenterRange(p,boss,partypos::RoleOf(p,boss)))return false;
            return p->getClass()!=CLASS_HUNTER || distance-0.5f>=partypos::HunterMinimumShotCenterRange(p,boss);
        }
        void AuditState(State& s,Player* scope,Creature* boss,uint32 now)
        {
            if(!std::getenv("BOT_KARA_AUDIT") || (s.auditAt && now-s.auditAt<1000))return;
            s.auditAt=now?now:1;
            auto const wall=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            sLog.outString("[GRUUL-STATE] inst=%u raid=%u now=%u wall_ms=%llu combat_ms=%u scatter=%u boss=%.3f,%.3f,%.3f center=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),now,(unsigned long long)wall,now-s.combatAt,unsigned(s.scatter),
                boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),s.center.x,s.center.y,s.center.z);
            std::vector<Point> living;
            for(auto const& m:s.members)if(Player* p=Resolve(scope,m.role.member.guid))
            {
                sLog.outString("[GRUUL-STATE-MEMBER] inst=%u raid=%u now=%u wall_ms=%llu combat_ms=%u scatter=%u guid=%u pos=%.3f,%.3f,%.3f hp=%.2f moving=%u sector=%u inner=%u active=%u arrived=%u party=%u rank=%u range=%.2f healer=%u",
                    scope->GetInstanceId(),scope->GetGroup()->GetId(),now,(unsigned long long)wall,now-s.combatAt,unsigned(s.scatter),p->GetGUIDLow(),
                    p->GetPositionX(),p->GetPositionY(),p->GetPositionZ(),p->GetHealthPercent(),unsigned(p->IsMoving()),
                    m.sector,unsigned(m.inner),unsigned(m.normalActive),unsigned(m.normalArrived && NormalArrived(p,m,s)),
                    unsigned(m.role.subgroup),m.seatRank,m.inner?0.0f:partypos::UsableCombatCenterRange(p,boss,partypos::RoleOf(p,boss)),
                    unsigned(m.role.member.healer));
                if(p->IsAlive())living.push_back(Position(p));
                sLog.outString("[GRUUL-HURTFUL-RANGE] wall_ms=%llu scatter=%u guid=%u alive=%u inner=%u distance_2d=%.3f clearance=%.3f native_melee=%u off=%u threat=%.1f",
                    (unsigned long long)wall,unsigned(s.scatter),p->GetGUIDLow(),unsigned(p->IsAlive()),unsigned(m.inner),
                    std::hypot(p->GetPositionX()-boss->GetPositionX(),p->GetPositionY()-boss->GetPositionY()),
                    HurtfulClearance(p,boss),unsigned(boss->CanReachWithMeleeAttack(p)),unsigned(p==Off(scope,s,Main(scope,s))),
                    boss->getThreatManager().getThreat(p));
            }
            float nearest=-1;unsigned closePairs=0;
            for(unsigned i=0;i<living.size();++i)for(unsigned j=i+1;j<living.size();++j)
            {
                float const distance=std::hypot(living[i].x-living[j].x,living[i].y-living[j].y);
                if(nearest<0 || distance<nearest)nearest=distance;
                if(distance<formation::MinimumSpacing)++closePairs;
            }
            sLog.outString("[GRUUL-SPACING] inst=%u raid=%u wall_ms=%llu scatter=%u alive=%u minimum_2d=%.3f required=%.3f close_pairs=%u",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),(unsigned long long)wall,unsigned(s.scatter),
                unsigned(living.size()),nearest,formation::MinimumSpacing,closePairs);
        }
        float NormalRadius(Player* p,Member const& member,Creature* boss,State const& s,float angle)
        {
            uint8 const role=partypos::RoleOf(p,boss);
            float maximum=partypos::UsableCombatCenterRange(p,boss,role);
            if(member.role.member.healer)
            {
                maximum=std::min(maximum,dpsfsm::HealingTargetRange(p));
                auto duty=s.duties.gruulHealers.find(p->GetGUIDLow());
                if(duty!=s.duties.gruulHealers.end() && duty->second)
                    if(Player* primary=Resolve(p,duty->second);primary && primary->IsAlive())
                    {
                        float const range=std::min(partypos::UsableCombatRange(p,primary,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(p));
                        Point target=Position(primary);
                        for(auto const& other:s.members)if(other.role.member.guid==primary->GetGUIDLow() && !other.role.human)
                        {
                            if(other.normalGoal.valid)target=other.normalGoal.point;
                            else if(other.normalPlanned)target=other.inner?NormalPoint(primary,other,boss,s):other.normalPlanPoint;
                            break;
                        }
                        maximum=std::min(maximum,formation::PatientRadius(target.x-s.center.x,
                            target.y-s.center.y,target.z-s.center.z,angle,range));
                    }
            }
            float const radius=formation::Radius(member.inner,member.role.member.healer,maximum);
            return radius;
        }
        Point OuterPoint(Player* p,Member const& member,Creature* boss,State const& s,float angle)
        {
            float radius=NormalRadius(p,member,boss,s,angle);
            if(!member.role.member.healer && (s.initialPositioned || s.scatter))
            {
                Point const target=Position(boss);
                radius=formation::PatientRadius(target.x-s.center.x,target.y-s.center.y,target.z-s.center.z,angle,radius);
            }
            return {s.center.x+radius*std::cos(angle),s.center.y+radius*std::sin(angle),s.center.z};
        }
        Point NormalPoint(Player* p,Member const& member,Creature* boss,State const& s)
        {
            float const angle=formation::Angle(member.sector,member.seatRank,member.seatCount);
            if(!member.inner)return OuterPoint(p,member,boss,s,angle);
            if(p==Off(p,s,Main(p,s)))return {boss->GetPositionX()+7,boss->GetPositionY(),boss->GetPositionZ()};
            Point const center=Position(boss);
            if(member.normalPlanned)
                return {center.x+(member.normalPlanPoint.x-s.center.x),
                        center.y+(member.normalPlanPoint.y-s.center.y),
                        center.z+(member.normalPlanPoint.z-s.center.z)};
            float const radius=NormalRadius(p,member,boss,s,angle);
            return {center.x+radius*std::cos(angle),center.y+radius*std::sin(angle),center.z};
        }
        std::vector<Point> NormalCandidates(Player* p,Creature* boss,State const& s,Member const& member)
        {
            if(!member.inner)
            {
                float const angle=formation::Angle(member.sector,member.seatRank,member.seatCount);
                float const offset=0.35f*formation::SeatAngleStep(member.seatCount);
                std::array<Point,3> outer{{OuterPoint(p,member,boss,s,angle),
                    OuterPoint(p,member,boss,s,angle-offset),OuterPoint(p,member,boss,s,angle+offset)}};
                // Rank the validated board point alongside the outer rings. A
                // primary healer's range is bounded by the assigned patient.
                Point const anchor=s.initialPositioned?Position(boss):s.center;
                std::vector<Point> out;
                out.reserve(22);
                for(float fraction:{1.0f,0.95f,0.9f,0.8f,0.7f,0.55f,0.4f})
                    for(Point const& point:outer)
                        out.push_back({s.center.x+fraction*(point.x-s.center.x),s.center.y+fraction*(point.y-s.center.y),s.center.z});
                if(member.normalPlanned)out.push_back(member.normalPlanPoint);
                // Preserve the central lane when distances differ only by rounding.
                auto band=[&](Point const& p)
                {
                    float const x=p.x-anchor.x,y=p.y-anchor.y;
                    return std::round(4.0f*std::sqrt(x*x+y*y));
                };
                std::stable_sort(out.begin(),out.end(),[&](Point const& a,Point const& b)
                    {return band(a)>band(b);});
                return out;
            }
            std::vector<Point> out{NormalPoint(p,member,boss,s)};
            if(p!=Off(p,s,Main(p,s)))
                for(auto const& polar:formation::Candidates(member.sector))
                {
                    float const radius=NormalRadius(p,member,boss,s,polar.angle)*polar.fraction;
                    out.push_back({boss->GetPositionX()+radius*std::cos(polar.angle),
                        boss->GetPositionY()+radius*std::sin(polar.angle),boss->GetPositionZ()});
                }
            return out;
        }
        bool NormalCovered(Player* scope,Player* healer,Point seat,State const& s,Creature* boss,Member const& member)
        {
            auto duty=s.duties.gruulHealers.find(healer->GetGUIDLow());
            for(auto const& other:s.members)if(Player* patient=Resolve(scope,other.role.member.guid);patient && patient->IsAlive())
            {
                if(patient==healer)continue;
                bool const primary=duty!=s.duties.gruulHealers.end() && duty->second==patient->GetGUIDLow();
                if(!primary && other.sector!=member.sector)continue;
                Point target=other.role.human?Position(patient)
                    :other.normalGoal.valid?other.normalGoal.point:NormalPoint(patient,other,boss,s);
                float range=std::min(partypos::UsableCombatRange(healer,patient,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(healer));
                if(scatter::Distance(seat,target)+0.75f>=range
                    || !scope->GetMap()->IsInLineOfSight(seat.x,seat.y,seat.z+1.5f,target.x,target.y,target.z+1.5f,false))return false;
            }
            return true;
        }
        bool NormalEndpoint(Player* p,Point& point,State const& s,Creature* boss,Member const& member)
        {
            // 近战以 boss 实时位置为圆心；远程/治疗固定用开怪中心。
            Point const base=member.inner&&boss?Position(boss):s.center;
            // Start the fixed outer formation as soon as combat begins. The
            // opening destination need not already reach the travelling boss;
            // native spell admission still checks the actual target at cast time.
            Point const sight=boss && (member.inner || s.initialPositioned || s.scatter)?Position(boss):s.center;
            bool const offTank=boss && p==Off(p,s,Main(p,s));
            if(offTank && std::hypot(point.x-(sight.x+7),point.y-sight.y)>formation::ArrivalTolerance)return false;
            if(!partypos::TerrainOK(p->GetMap(),base.z,point.x,point.y,point.z)
                || !partypos::SafeFromHazards(p,point.x,point.y))return false;
            if(!NormalRangeAllowed(p,point,boss,member,&sight))return false;
            for(auto const& zone:s.hazards)
                if(hazard::HazardBlocks(p,zone,point.x,point.y,point.z))return false;
            if(!p->GetMap()->IsInLineOfSight(point.x,point.y,point.z+1.5f,
                sight.x,sight.y,sight.z+1.5f,false))return false;
            if(member.role.member.healer)return NormalCovered(p,p,point,s,boss,member);
            for(auto const& other:s.members)if(other.role.member.healer)
                if(Player* healer=Resolve(p,other.role.member.guid);healer && healer->IsAlive())
                {
                    Point const seat=other.role.human?Position(healer)
                        :other.normalGoal.valid?other.normalGoal.point:NormalPoint(healer,other,boss,s);
                    float range=std::min(partypos::UsableCombatRange(healer,p,partypos::ROLE_HEALER),dpsfsm::HealingTargetRange(healer));
                    auto covers=[&](Point const& from)
                    {
                        return scatter::Distance(point,from)+0.75f<range
                            && p->GetMap()->IsInLineOfSight(point.x,point.y,point.z+1.5f,from.x,from.y,from.z+1.5f,false);
                    };
                    // The live tank anchor can move before the healers reach their seats.
                    if(covers(seat) || (offTank && !other.role.human && covers(Position(healer))))return true;
                }
            return false;
        }
        bool BuildNormalLayout(Player* scope,Creature* boss,State& s,uint32 now)
        {
            if(s.normalLayoutTryAt && now-s.normalLayoutTryAt<1000)return s.normalLayoutReady;
            s.normalLayoutTryAt=now?now:1;
            std::vector<formation::LayoutMember> roster;
            for(auto const& m:s.members)
            {
                Player* p=Resolve(scope,m.role.member.guid);if(!p)return false;
                uint8 const role=partypos::RoleOf(p,boss);
                float maximum=partypos::UsableCombatCenterRange(p,boss,role)-formation::ArrivalTolerance;
                if(m.role.member.healer)maximum=std::min(maximum,dpsfsm::HealingTargetRange(p)-formation::ArrivalTolerance);
                float minimum=0;
                if(!m.inner)minimum=HurtfulClearance(p,boss)+formation::ArrivalTolerance;
                if(p->getClass()==CLASS_HUNTER)minimum=std::max(minimum,
                    partypos::HunterMinimumShotCenterRange(p,boss)+formation::ArrivalTolerance);
                roster.push_back({m.role.member.guid,m.sector,m.inner,m.role.member.healer,minimum,maximum});
            }
            if(s.normalLayoutReady)
            {
                bool usable=true;
                for(size_t i=0;i<roster.size();++i)
                {
                    auto const& m=s.members[i];auto const& r=roster[i];
                    float const radius=std::hypot(m.normalPlanPoint.x-s.center.x,m.normalPlanPoint.y-s.center.y);
                    usable=usable && m.normalPlanned && radius>=r.minimum && radius<=r.maximum;
                }
                if(usable)return true;
                if(s.started)
                {
                    // Growth can invalidate individual radii. Keep the original
                    // bearings and let DriveNormal validate each replacement.
                    for(size_t i=0;i<roster.size();++i)
                    {
                        auto& m=s.members[i];auto const& r=roster[i];
                        if(!m.normalPlanned || m.inner || m.role.human)continue;
                        float const dx=m.normalPlanPoint.x-s.center.x,dy=m.normalPlanPoint.y-s.center.y;
                        float const radius=std::hypot(dx,dy);
                        if(radius<=0 || r.minimum>r.maximum || (radius>=r.minimum && radius<=r.maximum))continue;
                        float const scale=std::clamp(radius,r.minimum,r.maximum)/radius;
                        Point adjusted{s.center.x+dx*scale,s.center.y+dy*scale,s.center.z};
                        if(partypos::TerrainOK(scope->GetMap(),s.center.z,adjusted.x,adjusted.y,adjusted.z))
                        {
                            m.normalPlanPoint=adjusted;
                            m.normalCandidate=0;
                        }
                    }
                    return true;
                }
                s.normalLayoutReady=false;
            }
            // A range-capacity failure is deterministic for this roster. Ground
            // can change with dynamic collision, so retry it at a lower cadence.
            if(roster==s.failedLayout && (!s.layoutGroundFailedAt || now-s.layoutGroundFailedAt<10000))
            {
                ++s.layoutCached;
                return false;
            }
            ++s.layoutSearches;
            auto const board=formation::Layout(roster);
            if(board.size()!=s.members.size())
            {
                s.failedLayout=std::move(roster);
                s.layoutGroundFailedAt=0;
                sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=blocked reason=role-range-capacity members=%u planned=%u",
                    scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(s.members.size()),unsigned(board.size()));
                return false;
            }
            std::vector<Point> ground;
            for(auto const& seat:board)
            {
                Point point{s.center.x+seat.x,s.center.y+seat.y,s.center.z};
                if(!partypos::TerrainOK(scope->GetMap(),s.center.z,point.x,point.y,point.z))
                {
                    s.failedLayout=std::move(roster);
                    s.layoutGroundFailedAt=now?now:1;
                    sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=blocked reason=terrain guid=%u point=%.3f,%.3f,%.3f",
                        scope->GetInstanceId(),scope->GetGroup()->GetId(),seat.guid,point.x,point.y,point.z);
                    return false;
                }
                ground.push_back(point);
            }
            for(unsigned i=0;i<board.size();++i)for(auto& m:s.members)if(m.role.member.guid==board[i].guid)
            {m.normalPlanPoint=ground[i];m.normalPlanned=true;}
            s.normalLayoutReady=true;
            s.failedLayout.clear();
            s.layoutGroundFailedAt=0;
            float nearest=std::numeric_limits<float>::max();
            for(unsigned i=0;i<board.size();++i)for(unsigned j=i+1;j<board.size();++j)
                nearest=std::min(nearest,std::hypot(board[i].x-board[j].x,board[i].y-board[j].y));
            sLog.outString("[GRUUL-LAYOUT] inst=%u raid=%u phase=complete members=%u minimum_2d=%.3f required=%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(board.size()),nearest,
                formation::MinimumSpacing+2*formation::ArrivalTolerance);
            for(unsigned i=0;i<board.size();++i)
                sLog.outString("[GRUUL-LAYOUT-MEMBER] inst=%u guid=%u sector=%u slot=%u point=%.3f,%.3f,%.3f",
                    scope->GetInstanceId(),board[i].guid,board[i].sector,board[i].slot,ground[i].x,ground[i].y,ground[i].z);
            return true;
        }
        void ReassignNearestMeleeSlots(Player* scope,Creature* boss,State& s)
        {
            if(!s.normalLayoutReady||!boss)return;
            struct Slot {Point point;Point planned;unsigned sector,rank,count;bool healer;};
            std::vector<Slot> innerSlots;
            std::vector<Member*> inner;
            Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            for(auto& m:s.members)
            {
                Player* p=Resolve(scope,m.role.member.guid);
                if(!m.inner || !p || p==main || p==off)continue;
                Point const point=NormalPoint(p,m,boss,s);
                innerSlots.push_back({point,m.normalPlanPoint,m.sector,m.seatRank,m.seatCount,m.role.member.healer});
                inner.push_back(&m);
            }
            auto assign=[&](std::vector<Slot>& slots,std::vector<Member*> members)
            {
                if(members.empty())return;
                std::vector<std::pair<float,size_t>> order;
                for(size_t i=0;i<members.size();++i)
                {
                    Player* p=Resolve(scope,members[i]->role.member.guid);
                    float best=1.0e9f;
                    if(p)for(auto const& slot:slots)best=std::min(best,scatter::Distance(Position(p),slot.point));
                    order.push_back({best,i});
                }
                std::sort(order.begin(),order.end(),[](auto const& a,auto const& b){return a.first<b.first;});
                // Augment previous assignments to keep every viable melee slot unique.
                std::vector<std::vector<size_t>> choices(members.size());
                for(size_t i=0;i<members.size();++i)
                {
                    Player* p=Resolve(scope,members[i]->role.member.guid);
                    if(!p)continue;
                    for(size_t k=0;k<slots.size();++k)
                        if(slots[k].healer==members[i]->role.member.healer && NormalRangeAllowed(p,slots[k].point,boss,*members[i]))choices[i].push_back(k);
                    std::stable_sort(choices[i].begin(),choices[i].end(),[&](size_t a,size_t b)
                        {return scatter::Distance(Position(p),slots[a].point)<scatter::Distance(Position(p),slots[b].point);});
                }
                std::vector<int> occupied(slots.size(),-1),assigned(members.size(),-1);
                std::function<bool(size_t,std::vector<bool>&)> match=[&](size_t i,std::vector<bool>& visited)
                {
                    for(size_t k:choices[i])if(!visited[k])
                    {
                        visited[k]=true;
                        if(occupied[k]<0 || match(size_t(occupied[k]),visited))
                        {occupied[k]=int(i);assigned[i]=int(k);return true;}
                    }
                    return false;
                };
                for(auto const& item:order)
                {
                    std::vector<bool> visited(slots.size(),false);
                    if(!match(item.second,visited))return; // Retain the previous complete board.
                }
                for(size_t i=0;i<members.size();++i)
                {
                    size_t const best=size_t(assigned[i]);Member& m=*members[i];
                    m.sector=slots[best].sector;m.seatRank=slots[best].rank;m.seatCount=slots[best].count;
                    m.normalPlanPoint=slots[best].planned;m.normalPlanned=true;
                    m.normalGoal.valid=false;m.normalActive=m.normalArrived=false;
                }
            };
            assign(innerSlots,inner);
            sLog.outString("[GRUUL-NEAREST] inst=%u raid=%u inner=%u boss=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),unsigned(inner.size()),
                boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
        }
        bool NormalPositionAllowed(Player* bot,State const& s)
        {
            // Only the holding tank drives the boss. The off tank follows its
            // live boss-relative anchor through the ordinary Seat route.
            Player* main=Main(bot,s);
            return bot!=main && !Controlled(bot) && !InHazard(bot,s)
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY());
        }
        bool NormalPositionActive(Player* bot,State const& s)
        {
            if(!NormalPositionAllowed(bot,s))return false;
            for(auto const& m:s.members)if(m.role.member.guid==bot->GetGUIDLow())return m.normalActive;
            return false;
        }
        std::vector<Point> NormalOccupiedSeats(Player* bot,State const& s,GameObject const* gate)
        {
            // Reserve reached and in-flight seats while leaving travelling bots room
            // to cross the formation. A real player's feet are their seat.
            std::vector<Point> occupied;
            for(auto const& other:s.members)
            {
                if(other.role.member.guid==bot->GetGUIDLow() || (!other.role.human && !other.normalGoal.valid))continue;
                Player* p=ResolveInRoom(bot,other.role.member.guid,gate);
                if(!p || !p->IsAlive())continue;
                occupied.push_back(other.role.human?Position(p):other.normalGoal.point);
            }
            return occupied;
        }

        void DriveNormal(PlayerbotAI* ai,Creature* boss,State& s,Member& member,uint32 now)
        {
            Player* bot=ai->GetBot();auto& motion=*bot->GetMotionMaster();
            auto release=[&]()
            {member.normalActive=member.normalArrived=false;member.normalGoal.valid=false;botmove::StopOwned(bot,MovementOwner::Seat);};
            if(!NormalPositionAllowed(bot,s))
            {release();return;}
            Goal& goal=member.normalGoal;
            GameObject const* gate=nullptr;
            std::vector<Point> occupied;
            auto refreshSeats=[&]()
            {gate=ClosedGate(bot);occupied=NormalOccupiedSeats(bot,s,gate);};
            auto admitted=[&](Point& point)
            {
                if(bot!=Off(bot,s,Main(bot,s)) && (!NormalSectorAllowed(point,s,boss,member)
                    || !formation::Separated(point,occupied,formation::MinimumSpacing)))return false;
                return NormalEndpoint(bot,point,s,boss,member);
            };
            auto const zones=NormalHazards(bot,boss,s,member);
            if(goal.valid && (!member.normalCheckAt || now-member.normalCheckAt>=1000))
            {
                member.normalCheckAt=now?now:1;Point checked=goal.point;refreshSeats();
                if(!admitted(checked) || (!goal.path.empty() && !NormalArrived(bot,member,s)
                    && (!Safe(bot,goal.path,zones) || !TankMeleePath(bot,s,goal.path))))release();
            }
            MotionMaster::MovementScope owner(motion,MovementOwner::Seat);
            if(!motion.CanChangeMovement())return;
            if(!goal.valid)
            {
                // Hold formation ownership while this member waits for a
                // route. This avoids a second search in the generic planner.
                member.normalActive=botmove::Reserve(bot,MovementOwner::Seat);
                uint32 const worldTick=WorldTimer::tickTime();
                if(!s.normalSearchBudget.Available(worldTick))
                {
                    ++s.normalDeferred;
                    return;
                }
                if(!gate)refreshSeats();
                if(member.normalRetryAt)
                {
                    if(!movementplanning::Frame::Allowed())return;
                    if(!formation::RouteRetryDue(now,member.normalRetryAt) || (s.normalPathAt && now-s.normalPathAt<100))return;
                    for(unsigned n=0;n<s.members.size();++n)
                    {
                        Member const& next=s.members[s.normalCursor];Player* p=ResolveInRoom(bot,next.role.member.guid,gate);
                        if(p && p->IsAlive() && !next.role.human && p!=Main(bot,s) && !Controlled(p) && !InHazard(p,s)
                            && !next.escapeActive && partypos::SafeFromHazards(p,p->GetPositionX(),p->GetPositionY()) && !next.normalGoal.valid
                            && formation::RouteRetryDue(now,next.normalRetryAt))break;
                        s.normalCursor=(s.normalCursor+1)%s.members.size();
                    }
                    if(s.members[s.normalCursor].role.member.guid!=bot->GetGUIDLow())return;
                    s.normalCursor=(s.normalCursor+1)%s.members.size();
                }
                s.normalSearchBudget.Record(worldTick);
                ++s.normalSearches;
                member.normalRetryAt=formation::RouteRetryDeadline(now,false);
                s.normalPathAt=now?now:1;
                BuildNormalLayout(bot,boss,s,now);
                auto const candidates=NormalCandidates(bot,boss,s,member);
                bool found=false;
                Point point;
                for(unsigned i=0;i<candidates.size();++i)
                {
                    unsigned const index=(member.normalCandidate+i)%candidates.size();
                    point=candidates[index];
                    if(!admitted(point))continue;
                    member.normalCandidate=(index+1)%candidates.size();
                    found=true;
                    break;
                }
                char const* reason="endpoint-domain";
                if(found)
                {
                    Point const start=Position(bot);
                    if(partypos::ReachedPoint2d(bot,point.x,point.y,formation::ArrivalTolerance))
                        goal={point,{},true};
                    else
                    {
                        unsigned queries=0;
                        auto native=[&](G3D::Vector3 const& from,G3D::Vector3 const& to,Movement::PointsArray& path)
                        {
                            if(queries>=3)return false;
                            ++queries;
                            PathFinder finder(bot,true);
                            if(!finder.calculate(from,to,false) || !finder.IsPathExecutable() || !finder.IsPathComplete())return false;
                            path=finder.getPath();
                            return true;
                        };
                        G3D::Vector3 const end(point.x,point.y,point.z);
                        Movement::PointsArray path;
                        reason="native-route";
                        G3D::Vector3 const from(start.x,start.y,start.z);
                        bool const nativeObstacles=botmove::UsesGroundObstacles(bot,zones);
                        bool const routed=nativeObstacles ? botmove::FindGroundRoute(bot,zones,from,end,path)
                            : native(from,end,path);
                        // RecoverNavigation first checks ordinary connectivity to
                        // Gruul. Only a disconnected actor may attempt a recovery jump.
                        if(!routed)member.navigationFailed=true;
                        else if(routed && path.size()>=2 && (path.back()-end).length()<=formation::ArrivalTolerance
                            && (nativeObstacles || botmove::RouteAroundHazards(bot,zones,path,false,native)) && TankMeleePath(bot,s,path))
                            goal={point,std::move(path),true};
                        else reason="route-safety";
                    }
                }
                if(!goal.valid)
                {
                    if(!found)member.normalRetryAt=formation::RouteRetryDeadline(now,true);
                    if(std::getenv("BOT_KARA_AUDIT"))sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=blocked sector=%u reason=%s",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,reason);
                    return;
                }
                member.normalCheckAt=now?now:1;
                member.navigationFailed=false;
                sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=assigned sector=%u inner=%u point=%.3f,%.3f,%.3f distance=%.2f",
                    bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,unsigned(member.inner),
                    point.x,point.y,point.z,scatter::Distance(point,Position(boss)));
            }
            if(!botmove::Reserve(bot,MovementOwner::Seat))return;
            member.normalActive=true;
            if(NormalArrived(bot,member,s))
            {
                botmove::Hold(bot,MovementOwner::Seat);
                if(!member.normalArrived)
                    sLog.outString("[GRUUL-SECTOR] inst=%u guid=%u phase=arrived sector=%u actual=%.3f,%.3f,%.3f",
                        bot->GetInstanceId(),bot->GetGUIDLow(),member.sector,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
                member.normalArrived=true;
                member.normalCandidate=0;
                return;
            }
            member.normalArrived=false;
            bool const same=!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(goal.point.x,goal.point.y,goal.point.z)).length()<0.75f;
            bool const interruptCast=encounterposition::SlotMayInterruptCast(ai);
            if(same || (bot->IsNonMeleeSpellCasted(false,false,true) && !interruptCast))return;
            // A replaced route is re-admitted from the actor's actual position.
            if(goal.path.empty() || scatter::Distance(Position(bot),{goal.path.front().x,goal.path.front().y,goal.path.front().z})>1)
            {release();return;}
            botmove::PathOptions options;
            options.admits=[bot,&zones,&s](Movement::PointsArray const& path){return Safe(bot,path,zones) && TankMeleePath(bot,s,path);};
            botmove::HazardRouteValidationScope validation(bot);
            if(!botmove::MoveAlongPath(bot,goal.path,options)){release();return;}
            if(interruptCast && !bot->movespline->Finalized())encounterposition::InterruptSlotCast(ai,bot);
        }
        bool Cast(PlayerbotAI* ai,uint32 id,Unit* target)
        {
            Player* bot=ai->GetBot();SpellCastResult result=SPELL_CAST_OK;
            botmove::Face(bot,target);
            return bot->HasSpell(id) && bot->IsSpellReady(id) && !bot->HasGCD(nullptr)
                && ai->CanCastSpell(id,target,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result)
                && ai->CastSpell(id,target);
        }
        bool SupportThreat(PlayerbotAI* ai,State& state,Creature* boss)
        {
            Player* bot=ai->GetBot();
            auto duty=state.duties.misdirection.find(bot->GetGUIDLow());
            if(!boss->IsInCombat() || duty==state.duties.misdirection.end())return false;
            Player* tank=Resolve(bot,duty->second);
            if(!tank || !tank->IsAlive())return false;
            uint32 shot=ai->GetAiObjectContext()->GetValue<uint32>("spell id","arcane shot")->Get();
            if(auto* aura=bot->GetSpellAuraHolder(34477))
            {
                if(bot->getHostileRefManager().GetThreatRedirectionTarget()!=tank)return false;
                unsigned charges=aura->GetAuraCharges();
                if(state.charges[bot->GetGUIDLow()]!=charges)
                {
                    state.charges[bot->GetGUIDLow()]=charges;
                    sLog.outString("[GRUUL-MD] hunter=%u receiver=%u remaining=%u",bot->GetGUIDLow(),duty->second,charges);
                }
                // Native shots consume the charges. Keep the normal rotation
                // from spending the short redirection window on other actions.
                if (!misdirection::Shoot(ai,tank,boss) && !bot->IsMoving() && !bot->IsNonMeleeSpellCasted(false))
                    Cast(ai,ai->GetAiObjectContext()->GetValue<uint32>("spell id","steady shot")->Get(),boss);
                return true;
            }
            // The tank opens. Approach first, then cast MD only when the next
            // native shot is ready and in range/LOS; never wait on raid formation.
            if(bot->IsMoving() || bot->IsNonMeleeSpellCasted(false) || !bot->HasSpell(34477)
                || !bot->IsSpellReady(34477) || bot->HasGCD(nullptr)
                || !bot->HasSpell(shot) || !bot->IsSpellReady(shot))return false;
            SpellCastResult result=SPELL_CAST_OK;
            botmove::Face(bot,boss);
            if(!ai->CanCastSpell(shot,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;
            if(!Cast(ai,34477,tank))return false;
            sLog.outString("[GRUUL-MD] phase=cast hunter=%u receiver=%u",bot->GetGUIDLow(),duty->second);
            return true;
        }
        bool ChargeGoal(Player* p,Creature* boss,State& state,char const* name,float seconds,Goal& goal)
        {
            PlayerbotAI* ai=p->GetPlayerbotAI();
            if(!ai || p->HasGCD(nullptr))return false;
            uint32 id=ai->GetAiObjectContext()->GetValue<uint32>("spell id",name)->Get();
            SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(id);
            bool charge=false;if(spell)for(unsigned k=0;k<MAX_EFFECT_INDEX;++k)charge|=spell->Effect[k]==SPELL_EFFECT_CHARGE;
            SpellCastResult result=SPELL_CAST_OK;
            if(!charge || !p->HasSpell(id) || !p->IsSpellReady(id)
                || !ai->CanCastSpell(id,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;
            // Match MotionMaster::MoveCharge(Unit&): collision endpoint and
            // native navmesh route, never a manufactured leap to the center.
            ::Position landing;boss->GetFirstCollisionPosition(landing,boss->GetCombatReach(),boss->GetAngle(p));
            Point point{landing.x,landing.y,landing.z+1};Goal candidate;
            float speed=spell->speed>0?spell->speed:BASE_CHARGE_SPEED;
            float cast=float(GetSpellCastTime(spell,p))*0.001f;
            if(seconds>=0 && seconds<=cast)return false;
            // Direct return uses native charge travel; scatter proposals keep
            // their existing deadline rather than borrowing a walking budget.
            float budget=seconds<0?std::numeric_limits<float>::max():(seconds-cast)*speed;
            if(!Route(p,point,state,budget,candidate,false,seconds>=0))return false;
            candidate.spell=id;goal=std::move(candidate);return true;
        }
        bool SkillGoal(Player* p,Creature* boss,State& state,float seconds,Goal& goal)
        {
            if(p->getClass()!=CLASS_WARRIOR || seconds<=0)return false;
            for(char const* name:{"charge","intercept"})
                if(ChargeGoal(p,boss,state,name,seconds,goal))return true;
            return false;
        }
        bool BearReturnCharge(PlayerbotAI* ai,Creature* boss,State& state,Member& member)
        {
            Player* bot=ai->GetBot();
            if(!member.returnChargePending || !member.knockbackSeen || bot->getClass()!=CLASS_DRUID
                || !PlayerbotAI::IsTank(bot)
                || (bot->GetShapeshiftForm()!=FORM_BEAR && bot->GetShapeshiftForm()!=FORM_DIREBEAR))return false;
            // Knockback return is a native skill request, kept immediate.
            movementplanning::Frame chargePlanning(true);
            Goal goal;
#ifdef MANGOSBOT_TWO
            char const* name="feral charge - bear";
#else
            char const* name="feral charge";
#endif
            Hazards(ai,state);
            if(!ChargeGoal(bot,boss,state,name,-1.0f,goal))return false;
            auto& motion=*bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion,MovementOwner::BossMechanic);
            if(!motion.CanChangeMovement())return false;
            tankcarry::Stop(bot,ai::combatmovement::StateOf(bot).bossCarry,MovementOwner::BossMechanic);
            botmove::StopOwned(bot,MovementOwner::Seat);
            if(!botmove::Reserve(bot,MovementOwner::BossMechanic))return false;
            // Keep this knockback intent until a native launch succeeds. Every
            // retry still passes readiness, policy and safe-route admission.
            if(!Cast(ai,goal.spell,boss))return false;
            member.returnChargePending=false;
            member.skill=goal.spell;member.goal.valid=false;
            member.proposalMade=member.proposalValid=false;member.scatterCandidate=0;
            state.repairPending=true;state.updated=0;
            sLog.outString("[GRUUL-RETURN-SKILL] inst=%u guid=%u spell=%u phase=knockback-return",
                bot->GetInstanceId(),bot->GetGUIDLow(),goal.spell);
            return true;
        }
        void Solve(PlayerbotAI* ai,State& s,Creature* boss,uint32 now)
        {
            auto start=std::chrono::steady_clock::now();
            uint64 const pathsBefore=s.paths;
            s.repairCandidates=0;
            Hazards(ai,s);
            Player* scope=ai->GetBot();Player* main=Main(scope,s);Player* off=Off(scope,s,main);
            std::array<Player*,25> players{};std::array<Goal,25> skillGoals{},pending{};scatter::Plan plan;
            std::array<Member*,25> members{};
            std::array<float,25> seconds{};
            GameObject const* gate=ClosedGate(scope);
            auto addActor=[&](Player* p)
            {
                unsigned const i=plan.count++;
                players[i]=p;
                auto& actor=plan.actors[i];
                actor.point=Position(p);actor.health=float(p->GetHealth());actor.reach=p->GetCombatReach();
                // All living players on this side of the gate can acquire Stoned before the cast.
                for(Aura* aura:p->GetAurasByType(SPELL_AURA_SCHOOL_ABSORB))
                    if(aura->GetModifier()->m_miscvalue&SPELL_SCHOOL_MASK_NORMAL)
                        actor.absorb+=std::max(0,aura->GetModifier()->m_amount);
                if(p==main || p==off)
                    actor.reserve=Unit::CalcArmorReducedDamage(boss,p,boss->GetFloatValue(UNIT_FIELD_MAXDAMAGE));
                return i;
            };
            // Read the live raid, including humans who joined after the duties were locked.
            // A human contributes both incoming and outgoing damage at their real position.
            std::map<unsigned,HumanSample> humans;
            for(GroupReference* ref=scope->GetGroup()->GetFirstMember();ref;ref=ref->next())
            {
                Player* p=ref->getSource();
                if(!Eligible(p) || !p->IsInMap(scope) || !p->IsAlive() || !p->isRealPlayer() || p->IsGameMaster() || OutsideGate(p,gate))continue;
                if(plan.count>=scatter::Limit)break;
                unsigned const i=addActor(p);
                unsigned const band=1+unsigned(p->GetHealthPercent()/10);
                Point const point=plan.actors[i].point;
                auto previous=s.humans.find(p->GetGUIDLow());
                bool const moved=previous==s.humans.end() || scatter::Distance(point,previous->second.point)>1.0f;
                if(moved || previous->second.healthBand!=band)s.repairPending=true;
                humans.emplace(p->GetGUIDLow(),HumanSample{moved?point:previous->second.point,band});
            }
            if(humans.size()!=s.humans.size())s.repairPending=true;
            s.humans=std::move(humans);
            for(auto& member:s.members)
            {
                if(member.role.human)continue;
                Player* p=ResolveInRoom(scope,member.role.member.guid,gate);
                if(!p || !p->IsAlive())
                {if(member.healthBand)s.repairPending=true;member.healthBand=0;member.goal.valid=false;continue;}
                if(p->isRealPlayer() || p->IsGameMaster())continue;
                // The core advances this native spline before the bot AI, but
                // ordinary monster-move positions may otherwise be cached for
                // 400 ms. Plan and pathfind from its already-advanced position.
                if(s.scatter && !Controlled(p) && !p->movespline->Finalized()
                    && p->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))p->UpdateSplinePosition();
                unsigned band=1+unsigned(p->GetHealthPercent()/10);
                if(band!=member.healthBand){s.repairPending=true;member.healthBand=band;}
                if(plan.count>=scatter::Limit)break;
                unsigned const i=addActor(p);
                members[i]=&member;
                auto& actor=plan.actors[i];
                actor.preferred=s.duties.plan.healers.count(p->GetGUIDLow())?3.0f:0.0f;
                actor.movable=!Controlled(p)
                    && partypos::SafeFromHazards(p,p->GetPositionX(),p->GetPositionY());
                if(s.scatter)
                {
                    auto* aura=p->GetSpellAuraHolder(33572);unsigned stack=aura?aura->GetStackAmount():0;
                    float speed=p->GetSpeed(MOVE_RUN);
                    if(member.stack!=stack || std::fabs(member.speed-speed)>0.01f)
                    {
                        member.stack=stack;member.speed=speed;
                        member.budget.Build(now,stack<5?speed/std::max(0.2f,1.0f-0.2f*stack):0,stack);
                    }
                    actor.distance=member.budget.Remaining(now);
                    seconds[i]=member.budget.SecondsRemaining(now);
                    if(member.scatterCandidate>=13 && scatter::Distance(Position(p),member.scatterCandidateOrigin)>1)
                    {member.scatterCandidate=0;member.proposalValid=false;}
                    bool const movingPrefix=SafeNativePrefix(p,s);
                    bool const routeSafe=member.goal.valid &&
                        (movingPrefix || Safe(p,member.goal.path,s.hazards));
                    bool const withinBudget=member.goal.spell
                        || scatter::Distance(Position(p),member.goal.point)<=actor.distance;
                    if(member.goal.valid && actor.movable && routeSafe && (movingPrefix || withinBudget))
                    {
                        actor.point=member.goal.point;
                        actor.movable=partypos::ReachedPoint2d(p,member.goal.point.x,member.goal.point.y,formation::ArrivalTolerance);
                    }
                    else
                    {
                        if(member.goal.valid && movingPrefix && routeSafe && !withinBudget)
                        {
                            // The cached position can lag the live spline while its
                            // time budget keeps shrinking. Keep the already-issued
                            // safe native prefix and replan after the next position
                            // sample instead of stopping it as "unreachable".
                            TraceMemberRoute(s,p,"continue-prefix","cached-position-budget");
                            // Keep the issued route; it is only the complete
                            // target estimate that needs another proposal.
                            member.proposalMade=member.proposalValid=false;
                            s.repairPending=true;
                        }
                        else
                        {
                            if(member.goal.valid)
                            {
                                s.repairPending=true;
                                TraceMemberRoute(s,p,"goal-invalid",routeSafe?"budget-or-position":"unsafe-route");
                            }
                            member.goal.valid=false;member.proposalMade=false;member.proposalValid=false;
                        }
                    }
                }

            }
            // Goals already being walked are reservations, not new work. Do
            // not recalculate 600 native damage coefficients every 50 ms when
            // everyone is moving to an accepted goal or unable to move.
            bool queued=false;
            for(unsigned i=0;i<plan.count;++i)
                queued|=plan.actors[i].movable && plan.actors[i].distance>0.1f
                    && ((!members[i]->proposalMade && members[i]->scatterCandidate<13) || members[i]->proposalValid);
            if(s.scatter && plan.HasWork() && (queued || (s.repairsLeft && s.repairPending)))
            {
                SpellEntry const* spell=sSpellTemplate.LookupEntry<SpellEntry>(33671);
                if(!spell){s.invalid=true;return;}
                // 伤害系数只随阵容/属性变化；缓存 500ms，避免每 50ms 重算 600 组。
                bool const sameRoster=s.coeffValid && s.coeffCount==plan.count && [&]()
                {
                    for(unsigned i=0;i<plan.count;++i)
                        if(s.coeffGuids[i]!=players[i]->GetGUIDLow())return false;
                    return true;
                }();
                if(!sameRoster || !s.coeffAt || now-s.coeffAt>=500)
                {
                    float raw=float(spell->CalculateSimpleValue(EFFECT_INDEX_0));
                    for(unsigned i=0;i<plan.count;++i)
                    {
                        s.coeffGuids[i]=players[i]->GetGUIDLow();
                        for(unsigned j=0;j<plan.count;++j)if(i!=j)
                        {
                            float damage=raw;
                            damage=players[i]->SpellDamageBonusDone(players[j],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                            damage=players[j]->SpellDamageBonusTaken(players[i],SPELL_SCHOOL_MASK_NORMAL,spell,EFFECT_INDEX_0,damage,SPELL_DIRECT_DAMAGE);
                            s.coeffs[i*25+j]=Unit::CalcArmorReducedDamage(players[i],players[j],damage);
                        }
                    }
                    s.coeffCount=plan.count;s.coeffValid=true;s.coeffAt=now?now:1;
                }
                for(unsigned i=0;i<plan.count;++i)for(unsigned j=0;j<plan.count;++j)if(i!=j)
                    plan.base[i][j]=s.coeffs[i*25+j];
                plan.Snapshot();
                // Reuse the refinement planner's six directions. The persistent
                // member cursor tries each full/half step once after its initial
                // joint proposal fails, without a phase-wide success cap.
                auto choices=[&](unsigned i,float fraction,bool allowSkill){
                    std::array<Point,6> points{};Point p=plan.actors[i].point;
                    float distance=plan.actors[i].distance*fraction;
                    float a=std::atan2(p.y-s.center.y,p.x-s.center.x)+float(i)*2.39996323f;
                    for(unsigned k=0;k<6;++k)
                        points[k]={p.x+distance*std::cos(a+k*float(M_PI)/3),p.y+distance*std::sin(a+k*float(M_PI)/3),p.z};
                    if(players[i]==main || players[i]==off)
                    {
                        Point center{s.center.x+(players[i]==main?-7.0f:7.0f),s.center.y,s.center.z};
                        float d=scatter::Distance(p,center);
                        if(d>0){float t=std::min(1.0f,distance/d);points[0]={p.x+(center.x-p.x)*t,p.y+(center.y-p.y)*t,p.z};}
                        if(allowSkill && members[i]->proposalMade && s.repairsLeft && s.paths-pathsBefore<4 && pathCount<4
                            && SkillGoal(players[i],boss,s,seconds[i],skillGoals[i]))
                        {plan.actors[i].skill=true;plan.actors[i].skillPoint=skillGoals[i].point;}
                    }
                    if(allowSkill && plan.actors[i].skill)points[1]=plan.actors[i].skillPoint;
                    return points;
                };
                // One joint expansion per phase. Late landings get only cheap
                // coordinate refinement, once per actor, without waiting for
                // the rest of the raid. Existing native goals are reservations.
                scatter::Plan fresh=plan;bool propose=false;
                for(unsigned i=0;i<plan.count;++i)
                {
                    fresh.actors[i].movable=plan.actors[i].movable && plan.actors[i].distance>0.1f
                        && !members[i]->proposalMade && !members[i]->proposalValid && !members[i]->scatterCandidate;
                    propose|=fresh.actors[i].movable;
                }
                if(propose)
                {
                    auto joint=fresh.Propose(!s.jointMade);s.jointMade=true;s.repairPending=true;s.geometry+=joint.pairs;
                    for(unsigned i=0;i<plan.count;++i)if(fresh.actors[i].movable)
                    {
                        // proposalMade means an executable route was accepted;
                        // a geometric proposal remains retryable until Route()
                        // validates and Plan::CommitBatch selects it.
                        members[i]->proposalValid=joint.moved[i];
                        if(!joint.moved[i])TraceMemberRoute(s,players[i],"proposal-retry","no-safe-proposal");
                        members[i]->proposalPoint=joint.actors[i].point;
                    }
                }
                std::array<unsigned,4> batchIds{};std::array<Point,4> batchGoals{};
                unsigned batchSize=0,tried=0;
                ProbeFrame();
                for(unsigned offset=0;offset<plan.count && tried<4 && pathCount<4;++offset)
                {
                    unsigned i=(s.cursor+offset)%plan.count;
                    if(!plan.actors[i].movable || plan.actors[i].distance<=0.1f
                        || members[i]->proposalMade || members[i]->scatterCandidate>=13)continue;
                    ++tried;
                    unsigned candidate=members[i]->scatterCandidate++;
                    if(!candidate)members[i]->scatterCandidateOrigin=Position(players[i]);
                    Point goal;
                    if(!candidate && members[i]->proposalValid)goal=members[i]->proposalPoint;
                    else
                    {
                        if(!candidate){candidate=members[i]->scatterCandidate++;}
                        unsigned choice=candidate-1;
                        auto points=choices(i,choice<6?1.0f:0.5f,false);
                        goal=points[choice%6];
                    }
                    members[i]->proposalValid=false;
                    s.repairPending=true;
                    Goal next;
                    float distance=plan.actors[i].distance;
                    if(plan.actors[i].preferred>0 && scatter::Distance(Position(players[i]),goal)<=plan.actors[i].preferred+0.001f)
                        distance=std::min(distance,plan.actors[i].preferred);
                    if(candidate)TraceMemberRoute(s,players[i],"proposal-retry",
                        candidate<=6?"finite-full-step":"finite-half-step",&goal,distance);
                    if(!Route(players[i],goal,s,distance,next,true))
                    {TraceMemberRoute(s,players[i],"proposal-retry","route-reject");continue;}
                    batchIds[batchSize]=i;batchGoals[batchSize++]=goal;pending[i]=std::move(next);
                }
                // Only validated actual endpoints enter the subset search.
                // The chosen <=4 members can start now; no wait for all 25.
                plan.CommitBatch(batchIds,batchGoals,batchSize);
                if(s.repairPending && s.repairsLeft && s.paths-pathsBefore<4 && pathCount<4)
                {
                s.repairPending=false;
                plan.Improve([&](unsigned i){return choices(i,1.0f,true);},[&](unsigned i,Point& goal){
                    if(!members[i]->proposalMade || members[i]->scatterCandidate>=13)return false;
                    Goal next;
                    if(plan.actors[i].skill && scatter::Distance(goal,plan.actors[i].skillPoint)<0.01f)
                    {pending[i]=skillGoals[i];return true;}
                    if(s.paths-pathsBefore>=4)return false;
                    if(!Route(players[i],goal,s,plan.actors[i].distance,next,true,true))
                    {TraceMemberRoute(s,players[i],"proposal-retry","improve-route-reject");return false;}
                    pending[i]=std::move(next);return true;
                },s.cursor);
                }
                if(plan.count)s.cursor=(s.cursor+4)%plan.count;
                for(unsigned i=0;i<plan.count;++i)if(plan.moved[i])
                    for(auto& member:s.members)if(member.role.member.guid==players[i]->GetGUIDLow())
                    {
                        member.goal=std::move(pending[i]);
                        if(member.goal.repair && s.repairsLeft)--s.repairsLeft;
                        member.proposalMade=true;member.proposalValid=false;
                    }
                s.geometry+=plan.pairs;
                if(!s.logAt || now-s.logAt>=1000)
                {
                    s.logAt=now;auto risk=plan.Risk(plan.damage);
                    sLog.outString("[GRUUL-SCATTER] inst=%u raid=%u actors=%u humans=%u pairs=%u candidates=%u accepted=%u deaths=%u worst=%.3f damage=%.1f",
                        scope->GetInstanceId(),scope->GetGroup()->GetId(),plan.count,unsigned(s.humans.size()),plan.pairs,plan.candidates,plan.accepted,risk.deaths,risk.worst,risk.total);
                }
            }
            uint64 us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
            ++s.batches;s.micros+=us;s.maxMicros=std::max(s.maxMicros,us);
        }
    }
    void Bind(Player* scope,Unit* boss,encountergroup::ReadyDuties const& duties,
        std::vector<encountergroup::ReadyMember> const& roster,std::uint64_t generation,bool stageEntrance)
    {
        if(!Eligible(scope) || !boss || boss->GetEntry()!=19044)return;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        State s;s.boss=boss->GetObjectGuid();s.duties=duties;s.generation=generation;s.stageEntrance=stageEntrance;
        auto previous=states.find(Scope(scope));
        if(!BindCenter(boss,s.center,previous!=states.end()?&previous->second:nullptr))
        {
            sLog.outError("[GRUUL-BIND] inst=%u raid=%u phase=rejected reason=no-ground spawn=%.3f,%.3f,%.3f",
                scope->GetInstanceId(),scope->GetGroup()->GetId(),boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ());
            return;
        }
        for(auto const& role:roster)
        {
            Member member;member.role=role;
            auto configured=duties.gruulFormationSector.find(role.member.guid);
            if(configured!=duties.gruulFormationSector.end())member.requestedSector=configured->second;
            s.members.push_back(member);
        }
        std::sort(s.members.begin(),s.members.end(),[](Member const& a,Member const& b){
            return a.role.subgroup!=b.role.subgroup?a.role.subgroup<b.role.subgroup:a.role.member.guid<b.role.member.guid;
        });
        for(auto& m:s.members)
        {
            if(Player* p=Resolve(scope,m.role.member.guid))
            {uint8 role=partypos::RoleOf(p,boss);m.inner=role==partypos::ROLE_TANK || role==partypos::ROLE_MELEE;}
        }
        AssignNormalSectors(scope,s);
        BuildNormalLayout(scope,static_cast<Creature*>(boss),s,WorldTimer::getMSTime());
        states[Scope(scope)]=std::move(s);Report(states[Scope(scope)],scope,"ready");
    }
    void NativeSpellLaunched(Unit* caster,SpellEntry const* spell,Unit*)
    {
        if(!caster || caster->GetMapId()!=565 || caster->GetEntry()!=19044 || !spell
            || (spell->Id!=33525 && spell->Id!=33654 && spell->Id!=36297))return;
        std::lock_guard<std::recursive_mutex> lock(mutex);
        for(auto& item:states)if(std::get<0>(item.first)==caster->GetInstanceId() && item.second.boss==caster->GetObjectGuid())
        {
            State& s=item.second;
            if(spell->Id==36297){s.silenceAt=WorldTimer::getMSTime();continue;}
            if(spell->Id==33525)
            {
                s.scatter=true;s.resolved=false;s.phaseAt=WorldTimer::getMSTime();s.updated=0;
                s.jointMade=false;s.repairsLeft=4;s.repairPending=true;s.humans.clear();
                for(auto& member:s.members)
                {member.goal.valid=false;member.normalGoal.valid=false;member.normalActive=member.normalArrived=false;
                    member.returnChargePending=std::find(s.duties.gruulTanks.begin(),s.duties.gruulTanks.end(),member.role.member.guid)!=s.duties.gruulTanks.end();
                    member.knockbackSeen=false;
                    member.stack=99;member.proposalMade=member.proposalValid=false;member.scatterCandidate=0;}
            }
            else s.resolved=true;
            sLog.outString("[GRUUL-PHASE] inst=%u raid=%u spell=%u scatter=%u",caster->GetInstanceId(),std::get<1>(item.first),spell->Id,unsigned(s.scatter));
        }
    }
    bool FormationReady(Player* scope)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(scope);
        return s && s->normalLayoutReady && std::all_of(s->members.begin(),s->members.end(),
            [](Member const& m){return m.normalPlanned;});
    }
    bool OwnsMisdirection(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        Creature* boss=s?bot->GetMap()->GetCreature(s->boss):nullptr;
        return boss && boss->IsAlive() && s->duties.misdirection.count(bot->GetGUIDLow());
    }
    static bool PreSilence(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || !s->started || s->scatter)return false;
        // Native boss_gruulAI: first at 115 s, later at 35--45 s. Start
        // maintenance 8 s before the earliest possible cast; actual casts
        // reset this window, including any delay caused by Ground Slam.
        uint32 elapsed=WorldTimer::getMSTimeDiff(s->silenceAt?s->silenceAt:s->combatAt,WorldTimer::getMSTime());
        return elapsed>=(s->silenceAt?27000u:107000u);
    }
    static bool PreparingShatter(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || !s->started)return false;
        if(s->scatter)return true;
        // Native first Slam 35--40 s, subsequent Slams 70--80 s from launch.
        uint32 elapsed=WorldTimer::getMSTimeDiff(s->phaseAt?s->phaseAt:s->combatAt,WorldTimer::getMSTime());
        return elapsed>=(s->phaseAt?62000u:27000u);
    }
    bool EncounterInProgress(Player const* scope)
    {
        return scope && scope->IsInWorld() && scope->GetMapId()==565 && InProgress(scope->GetMap()->GetInstanceData());
    }
    bool WaitAtClosedGate(PlayerbotAI* ai)
    {
        Player* bot=ai->GetBot();
        if(!Eligible(bot) || bot->isRealPlayer() || !bot->IsAlive() || !OutsideGate(bot,ClosedGate(bot)))return false;
        dpsfsm::SuspendOffense(bot);
        // A knockback can push an active participant just beyond the gate plane.
        // Only members previously seen inside may try the normal entrance route.
        std::lock_guard<std::recursive_mutex> lock(mutex);
        State* state=Find(bot);
        if(state && state->started && !state->invalid)
            for(auto& member:state->members)
            {
                if(!member.enteredRoom || member.role.member.guid!=bot->GetGUIDLow())continue;
                Creature* boss=bot->GetMap()->GetCreature(state->boss);
                if(!boss || !boss->IsInCombat())break;
                if(Controlled(bot))return true;
                Hazards(ai,*state);
                if(EscapeDanger(ai,boss,*state,member))return true;
                (void)dpsfsm::TickEmergencyInstants(ai);
                if(!ai->CanMove() || !bot->movespline->Finalized())return true;
                uint32 const now=WorldTimer::getMSTime();
                if(member.normalRetryAt && !formation::RouteRetryDue(now,member.normalRetryAt))return true;
                member.normalRetryAt=now+1000;
                MotionMaster::MovementScope owner(*bot->GetMotionMaster(),MovementOwner::BossMechanic);
                if(botmove::Reserve(bot,MovementOwner::BossMechanic))
                    encounterposition::MoveToPoint(bot,EntranceTerrace,[&](Movement::PointsArray const& path)
                    {
                        return Safe(bot,path,state->hazards);
                    },nullptr,1.0f,false,nullptr,spread::RouteEnd::Exact,nullptr,false);
                return true;
            }
        botmove::Hold(bot,MovementOwner::BossMechanic);
        return true;
    }
    bool Tick(PlayerbotAI* ai)
    {
        Player* bot=ai?ai->GetBot():nullptr;
        if(!Eligible(bot) || bot->isRealPlayer())return false;
        // Validate the advertised generation outside our mutex (ready check binds
        // in the opposite direction). No bot independently assigns duties.
        encountergroup::Plan ready;std::uint64_t generation=0;
        if(!encountergroup::ReadyPlan(bot,ready,nullptr,nullptr,&generation))
        {
            std::lock_guard<std::recursive_mutex> lock(mutex);
            if(State* old=Find(bot))old->invalid=true;
            return false;
        }
        std::lock_guard<std::recursive_mutex> lock(mutex);State* s=Find(bot);
        if(!s || s->generation!=generation){if(s)s->invalid=true;return false;}
        Creature* boss=bot->GetMap()->GetCreature(s->boss);
        if(!boss || !boss->IsAlive())return false;
        if(s->started && !boss->IsInCombat() && !EncounterInProgress(bot))
        {Report(*s,bot,"ended");s->invalid=true;return false;}
        // Ready check freezes combat duties, not pre-pull positions. Leave the
        // native tank pull and out-of-combat preparation free to run.
        if(!boss->IsInCombat() && s->stageEntrance)StageEntrance(ai,*s,boss);
        if(!boss->IsInCombat())return false;
        FinishOpening(ai,boss);
        RefreshTankRoles(bot,*s);
        if(boss->IsInCombat() && !s->started)
        {s->started=true;s->combatAt=WorldTimer::getMSTime();}
        uint32 now=WorldTimer::getMSTime();
        // A real player may be the active tank. Record the Boss's first arrival
        // independently of whether a bot ran the carry executor.
        if(!s->initialPositioned && partypos::ReachedPoint2d(boss,s->center.x,s->center.y,4.0f))s->initialPositioned=true;
        AuditState(*s,bot,boss,now);
        if(s->scatter && s->resolved)
        {
            bool pending=false;
            GameObject const* gate=ClosedGate(bot);
            for(auto const& m:s->members)if(Player* p=ResolveInRoom(bot,m.role.member.guid,gate))
                pending|=p->HasAura(33652) || p->HasAura(33572);
            if(!pending)
            {
                s->scatter=false;s->updated=0;
                for(auto& m:s->members)
                {
                    m.goal.valid=false;
                    m.normalGoal.valid=m.normalActive=m.normalArrived=false;
                    // The knockback changed the route starts. Admit fresh searches
                    // under the raid-wide budget as soon as normal movement resumes.
                    m.normalRetryAt=0;m.normalCandidate=0;
                }
                ReassignNearestMeleeSlots(bot,boss,*s);
                Report(*s,bot,"shatter-settled");
            }
        }
        auto member=std::find_if(s->members.begin(),s->members.end(),[&](auto const& m){return m.role.member.guid==bot->GetGUIDLow();});
        if(member==s->members.end())return false;
        if(!member->enteredRoom)
            if(auto const* gate=EntranceGate(bot))member->enteredRoom=ClearOfGate(bot,gate);
        // [2026-12-04] 格鲁尔战斗中输出职业不得因没有 victim 空转：
        // FSM 的 no-victim 会让整轮让路（实测 1459 次）。治疗不强制攻击。
        if(boss->IsAlive() && bot->IsAlive() && !PlayerbotAI::IsHeal(bot) && !bot->GetVictim())
            bot->Attack(boss, true);
        if(std::find(s->duties.gruulTanks.begin(),s->duties.gruulTanks.end(),bot->GetGUIDLow())!=s->duties.gruulTanks.end())
        {
            std::vector<uint32> remove;
            for(auto const& item:bot->GetSpellAuraHolderMap())
            {
                SpellEntry const* spell=item.second->GetSpellProto();
                if(spell->SpellFamilyName!=SPELLFAMILY_PALADIN)continue;
                for(unsigned i=0;i<MAX_EFFECT_INDEX;++i)
                    if(spell->EffectApplyAuraName[i]==SPELL_AURA_MOD_THREAT && spell->EffectBasePoints[i]<0)
                    {remove.push_back(item.first);break;}
            }
            for(uint32 id:remove)
            {
                bot->RemoveAurasDueToSpell(id);
                sLog.outString("[GRUUL-BUFF] phase=cancel-salvation tank=%u spell=%u",bot->GetGUIDLow(),id);
            }
        }
        if(member->returnChargePending && s->scatter
            && (bot->hasUnitState(UNIT_STAT_PROPELLED) || bot->movespline->IsFalling()
                || bot->m_movementInfo.HasMovementFlag(MovementFlags(MOVEFLAG_FALLING|MOVEFLAG_FALLINGFAR))))
            member->knockbackSeen=true;
        // Native charge movement keeps ownership until the effect has ended.
        if(member->skill)
        {
            if(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE)return true;
            member->skill=0;member->goal.valid=false;
            member->proposalMade=member->proposalValid=false;
            TraceMemberRoute(*s,bot,"proposal-retry","native-skill-ended");
        }
        if(Controlled(bot))
        {
            s->escapeBudget.Release(bot->GetGUIDLow());
            return s->scatter;
        }
        auto& motion=*bot->GetMotionMaster();
        Hazards(ai,*s);
        if(EscapeDanger(ai,boss,*s,*member))return true;
        if(BearReturnCharge(ai,boss,*s,*member))return true;
        if(RecoverNavigation(ai,boss,*s,*member,now))return true;
        if(RecoverTankMelee(ai,boss,*s,*member,now))return true;
        if((!s->scatter || movementplanning::Frame::Allowed())
            && (!s->updated || now-s->updated>=(s->scatter?50u:200u)))
        {s->updated=now?now:1;if(s->scatter)Solve(ai,*s,boss,now);else Hazards(ai,*s);}
        if(!s->scatter)
        {
            if(member->scatterMove)
            {botmove::StopOwned(bot,MovementOwner::BossMechanic);member->scatterMove=false;}
            Player* mainTank=Main(bot,*s);
            if(bot==mainTank && !InHazard(bot,*s))DriveMain(ai,boss,*s,*member);
            else botmove::StopOwned(bot,MovementOwner::BossMechanic);
            DriveNormal(ai,boss,*s,*member,now);
            return SupportThreat(ai,*s,boss);
        }
        member->scatterMove=true;
        MovementOwner owner=s->scatter?MovementOwner::BossMechanic:MovementOwner::Mechanic;
        MotionMaster::MovementScope movementOwner(motion,owner);
        if(!botmove::Reserve(bot,owner))return s->scatter;
        Goal& goal=member->goal;
        if(!goal.valid && bot->IsMoving() && (s->scatter || motion.OwnsBotMovement(owner)))
        {
            if(!ContinueNativePrefix(bot,*s,"goal-needs-replan"))
            {
                TraceMemberRoute(*s,bot,"goal-invalid","no-safe-native-prefix");
                botmove::Stop(bot);
            }
        }
        if(goal.valid && !partypos::ReachedPoint2d(bot,goal.point.x,goal.point.y,formation::ArrivalTolerance))
        {
            if(goal.spell)
            {
                uint32 spell=goal.spell;
                if(Safe(bot,goal.path,s->hazards) && Cast(ai,spell,boss))
                {
                    member->skill=spell;
                    sLog.outString("[GRUUL-RETURN-SKILL] inst=%u guid=%u spell=%u",bot->GetInstanceId(),bot->GetGUIDLow(),spell);
                }
                else
                {
                    goal.valid=false;member->proposalMade=member->proposalValid=false;
                    TraceMemberRoute(*s,bot,"proposal-retry","native-skill-rejected");
                }
                return true;
            }
            bool same=!bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(goal.point.x,goal.point.y,goal.point.z)).length()<0.75f;
            if(!same && (!bot->IsNonMeleeSpellCasted(false) || s->scatter))
            {
                if(s->scatter)bot->InterruptNonMeleeSpells(false);
                // Revalidate the stored route from the current point when launching.
                bool const staleStart=goal.path.empty()
                    || scatter::Distance(Position(bot),{goal.path.front().x,goal.path.front().y,goal.path.front().z})>1;
                if(staleStart || !Safe(bot,goal.path,s->hazards) || !TankMeleePath(bot,*s,goal.path))
                {
                    bool const continuePrefix=ContinueNativePrefix(bot,*s,
                        staleStart?"stored-start-moved":"stored-route-unsafe");
                    goal.valid=false;member->proposalMade=member->proposalValid=false;s->repairPending=true;
                    TraceMemberRoute(*s,bot,continuePrefix?"continue-prefix":"goal-invalid",
                        staleStart?"stored-start-moved":"stored-route-unsafe");
                    if(!continuePrefix){botmove::Stop(bot);}
                    return s->scatter;
                }
                bool const continueOnReject=SafeNativePrefix(bot,*s);
                botmove::PathOptions options;
                options.admits=[bot,s](Movement::PointsArray const& path){return Safe(bot,path,s->hazards) && TankMeleePath(bot,*s,path);};
                botmove::HazardRouteValidationScope validation(bot);
                if(!botmove::MoveAlongPath(bot,goal.path,options))
                {
                    // Launch can reject without replacing the old spline. Its
                    // ownership was cleared above, so retain that safe prefix.
                    if(continueOnReject && !bot->movespline->Finalized())botmove::AdoptActivePath(bot);
                    goal.valid=false;member->proposalMade=member->proposalValid=false;s->repairPending=true;
                    TraceMemberRoute(*s,bot,"proposal-retry","native-launch-rejected");
                }
            }
        }
        else if(!bot->IsMoving())botmove::Hold(bot,owner);
        if(s->scatter)
        {
            dpsfsm::SuspendOffense(bot);
            // Keep BossMechanic ownership even while normal healing runs.
            // No ordinary chase/follow/formation update is admitted here.
            bool const settled=!bot->IsMoving() && !InHazard(bot,*s)
                && (!goal.valid || partypos::ReachedPoint2d(bot,goal.point.x,goal.point.y,formation::ArrivalTolerance));
            if(!settled || !dpsfsm::TickStationaryEncounterHealing(ai))
                (void)dpsfsm::TickEmergencyInstants(ai);
            return true;
        }
        return SupportThreat(ai,*s,boss);
    }
}

namespace ai::encountercombat
{
    bool EntranceReady(Player* scope,Unit* boss)
    {
        return !boss || boss->GetEntry()!=19044 || boss->IsInCombat() || !gruul::Eligible(scope)
            || gruul::RaidInside(scope,gruul::EntranceGate(scope));
    }
    bool OwnsFormation(Player* member,Unit* boss)
    {
        if(!gruul::Eligible(member) || !boss || boss->GetEntry()!=19044 || !boss->IsInMap(member)
            || !boss->IsAlive() || !boss->IsInCombat())return false;
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);
        gruul::State const* state=gruul::Find(member);
        return state && state->boss==boss->GetObjectGuid();
    }
    bool OwnsPosition(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(bot);
        Creature* boss=s?bot->GetMap()->GetCreature(s->boss):nullptr;
        return boss && boss->IsAlive() && boss->IsInCombat()
            && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY())
            && (s->scatter || gruul::NormalPositionActive(bot,*s));
    }
    bool TankThreat(Player* bot,Unit* target,unsigned rank,float& threat)
    {
        if(!gruul::Eligible(bot) || !target || target->GetEntry()!=19044 || !target->IsInMap(bot))return false;
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(bot);
        if(!s || s->boss!=target->GetObjectGuid())return false;
        Player* main=gruul::Main(bot,*s);Player* off=gruul::Off(bot,*s,main);
        Player* tank=rank==1 || bot==off || !target->CanReachWithMeleeAttack(bot)?main:off;
        threat=tank && tank->IsAlive() && (tank==main || target->CanReachWithMeleeAttack(tank))
            ?target->getThreatManager().getThreat(tank):0;
        return true;
    }
    bool AllowsTaunt(Player* bot,Unit* target)
    {
        if(!gruul::Eligible(bot) || !target || target->GetEntry()!=19044)return true;
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(bot);
        return !s || target->GetObjectGuid()!=s->boss || (gruul::Main(bot,*s)==bot
            && (!s->stageEntrance || target->IsInCombat() || gruul::ManualOpening(bot,target)));
    }
    ThreatDecision ThreatFor(Player* bot,Unit* target)
    {
        if(!gruul::Eligible(bot) || !target || target->GetEntry()!=19044 || !target->IsInMap(bot))return {};
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(bot);
        if(!s || target->GetObjectGuid()!=s->boss)return {};
        if(s->stageEntrance && !target->IsInCombat() && !gruul::ManualOpening(bot,target))
            return {ThreatAction::Hold, false};
        if(PlayerbotAI::IsHeal(bot))return {ThreatAction::Allow, false};
        Player* main=gruul::Main(bot,*s);Player* off=gruul::Off(bot,*s,main);
        Player* actor=bot;
        if(bot->getClass()==CLASS_HUNTER && bot->HasAura(34477))
            if(Unit* receiver=bot->getHostileRefManager().GetThreatRedirectionTarget();receiver && receiver->IsAlive()
                && receiver->IsInMap(bot) && std::find(s->duties.gruulTanks.begin(),s->duties.gruulTanks.end(),receiver->GetGUIDLow())!=s->duties.gruulTanks.end())
                actor=gruul::Resolve(bot,receiver->GetGUIDLow());
        if(actor==main && main)return {ThreatAction::Allow, false};
        if (actor && PlayerbotAI::IsTank(actor) && (actor != off || target->GetTypeId() != TYPEID_UNIT
            || !static_cast<Creature const*>(target)->IsWorldBoss())) return {ThreatAction::Allow, false};
        float self=actor?target->getThreatManager().getThreat(actor):0,mt=main?target->getThreatManager().getThreat(main):0;
        // Protect the native holder's lead while the other tank builds second.
        // MD is governed by the receiving tank's threat, not the hunter's.
        if (actor==off && off)
            return {(target->GetVictim()!=main || mt<=self*1.08f+200) ? ThreatAction::Hold : ThreatAction::Allow, true};
        if (actor!=bot)
            return {(!main || target->GetVictim()!=main || mt<=self*1.08f+200) ? ThreatAction::Hold : ThreatAction::Allow, true};
        // Keep MD above this gate: its damage belongs to the receiving tank.
        // Only the initial carry can hold damage for position. Cave-in escapes
        // and later recentering keep the ordinary threat gates below.
        if (!PlayerbotAI::IsTank(bot) && !s->initialPositioned && !s->scatter
            && spread::BossDamagePending({target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()},
                {s->center.x,s->center.y,s->center.z}))
            return {ThreatAction::Hold, true};
        // Ordinary damage uses the shared threat limits.
        return {};
    }
    Player* AssignedTankPatient(Player* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(bot);
        if(!s || !s->started || !s->duties.plan.healers.count(bot->GetGUIDLow()))return nullptr;
        Player* main=gruul::Main(bot,*s);Player* off=gruul::Off(bot,*s,main);
        auto duty=s->duties.gruulHealers.find(bot->GetGUIDLow());
        Player* primary=duty==s->duties.gruulHealers.end()?nullptr:gruul::Resolve(bot,duty->second);
        Player* urgent=nullptr;
        for(Player* p:{main,off})if(p && p->IsAlive() && (!urgent || p->GetHealthPercent()<urgent->GetHealthPercent()))urgent=p;
        if(urgent && urgent->GetHealthPercent()<70)return urgent;
        if(primary && primary->IsAlive())return primary;
        return urgent && urgent->GetHealthPercent()<95?urgent:nullptr;
    }
    float HealingGoal(Player* healer,Unit* patient)
    {
        std::lock_guard<std::recursive_mutex> lock(gruul::mutex);gruul::State* s=gruul::Find(healer);
        if(!s || !s->started || !patient || !patient->IsPlayer() || !patient->IsAlive()
            || !patient->IsInMap(healer) || !s->duties.plan.healers.count(healer->GetGUIDLow())
            || !s->duties.plan.membership.count(patient->GetGUIDLow()))return 0;
        // Hurtful Strike must land on a topped-up off tank between Shatters too.
        if(patient==gruul::Off(healer,*s,gruul::Main(healer,*s)))return 100.0f;
        return gruul::PreparingShatter(healer)?100.0f:90.0f;
    }
    PreventiveHealing PrepareHealing(Player* bot)
    {
        if (gruul::PreparingShatter(bot)) return PreventiveHealing::Raid;
        return gruul::PreSilence(bot) ? PreventiveHealing::Tanks : PreventiveHealing::None;
    }
}
