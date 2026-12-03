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
        float health=1,absorb=0,reserve=0,reach=1.5f,distance=0;
        bool movable=false,emitter=true,skill=false;
        Point skillPoint;
    };
    struct Score { unsigned deaths=0;float worst=0,total=0; };
    inline bool Better(Score a,Score b)
    {
        if(a.deaths!=b.deaths)return a.deaths<b.deaths;
        if(std::fabs(a.worst-b.worst)>0.005f)return a.worst<b.worst;
        return a.total+0.01f<b.total;
    }
    struct Plan
    {
        unsigned count=0,pairs=0,candidates=0,accepted=0;
        std::array<Actor,Limit> actors{};
        std::array<bool,Limit> moved{};
        std::array<std::array<float,Limit>,Limit> base{},edges{};
        std::array<float,Limit> damage{};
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
                s.deaths+=risk>=1.0f;s.worst=std::max(s.worst,risk);s.total+=risk;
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
        // Six candidates, four actors; only 24 incident edges change per trial.
        // validate() owns the separate global native-path budget.
        template<class Candidates,class Validate>
        void Improve(Candidates make,Validate validate)
        {
            std::array<bool,Limit> tried{};
            for(unsigned turn=0;turn<4;++turn)
            {
                unsigned pick=count;float worst=-1;
                for(unsigned i=0;i<count;++i)if(!tried[i] && actors[i].movable && (actors[i].distance>0.1f || actors[i].skill))
                {
                    float risk=(damage[i]+actors[i].reserve)/std::max(1.0f,actors[i].health);
                    if(risk>worst){pick=i;worst=risk;}
                }
                if(pick==count)break;
                tried[pick]=true;
                auto const options=make(pick);
                Score const current=Risk(damage);
                struct Option {Point point;Score score;};
                std::array<Option,6> ranked{};unsigned size=0;
                for(Point const& candidate:options)
                {
                    ++candidates;
                    bool skill=actors[pick].skill && Distance(candidate,actors[pick].skillPoint)<0.01f;
                    if(!skill && Distance(candidate,actors[pick].point)>actors[pick].distance+0.001f)continue;
                    auto values=damage;float incoming=0;
                    for(unsigned j=0;j<count;++j)if(j!=pick)
                    {
                        float d=Distance(candidate,actors[j].point);++pairs;
                        values[j]+=Edge(pick,j,d)-edges[pick][j];incoming+=Edge(j,pick,d);
                    }
                    values[pick]=incoming;Score score=Risk(values);
                    if(Better(score,current))ranked[size++]={candidate,score};
                }
                // Better deliberately has score tolerances, so it is not a
                // strict weak ordering for std::sort.
                for(unsigned i=0;i<size;++i)
                    for(unsigned j=i+1;j<size;++j)
                        if(Better(ranked[j].score,ranked[i].score))std::swap(ranked[i],ranked[j]);
                // A blocked geometric optimum must not discard other viable
                // directions. validate() retains the shared native-probe cap.
                for(unsigned option=0;option<size;++option)
                {
                    Point goal=ranked[option].point;
                    if(!validate(pick,goal))continue;
                    std::array<float,Limit> bestOut{},bestIn{},bestValues=damage;
                    bestValues[pick]=0;
                    for(unsigned j=0;j<count;++j)if(j!=pick)
                    {
                        float d=Distance(goal,actors[j].point);++pairs;
                        bestOut[j]=Edge(pick,j,d);bestIn[j]=Edge(j,pick,d);
                        bestValues[j]+=bestOut[j]-edges[pick][j];bestValues[pick]+=bestIn[j];
                    }
                    if(!Better(Risk(bestValues),current))continue;
                    actors[pick].point=goal;damage=bestValues;moved[pick]=true;++accepted;
                    for(unsigned j=0;j<count;++j)if(j!=pick)
                    {
                        edges[pick][j]=bestOut[j];edges[j][pick]=bestIn[j];
                    }
                    break;
                }
            }
        }
    };
}
