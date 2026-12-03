#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>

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
