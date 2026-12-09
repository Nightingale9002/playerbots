#include "../playerbot/BigBadWolfKite.h"

#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>

namespace kite = ai::bigbadwolfkite;
using kite::Point;

namespace
{
    unsigned checks = 0, failed = 0;
    void Check(bool pass, std::string const& name)
    {
        ++checks;
        if (!pass) { ++failed; std::cout << "FAIL " << name << '\n'; }
    }
    Point At(float x, float y, float z = 90.5f) { return {kite::CenterX+x, kite::CenterY+y, z}; }
    Point Lerp(Point a, Point b, float t)
    { return {a.x+(b.x-a.x)*t, a.y+(b.y-a.y)*t, a.z+(b.z-a.z)*t}; }
    float Length(std::vector<Point> const& route)
    {
        float result = 0;
        for (size_t i=1; i<route.size(); ++i) result += kite::Distance(route[i-1],route[i]);
        return result;
    }
    float SegmentGap(Point a, Point b, Point wolf)
    {
        float const dx=b.x-a.x, dy=b.y-a.y, d2=dx*dx+dy*dy;
        float const t=d2>0 ? std::clamp(((wolf.x-a.x)*dx+(wolf.y-a.y)*dy)/d2,0.0f,1.0f) : 0;
        return kite::Distance(Lerp(a,b,t),wolf);
    }
    bool Bounded(std::vector<Point> const& route)
    {
        for (size_t i=1; i<route.size(); ++i)
            for (unsigned sample=0; sample<=40; ++sample)
                if (!kite::Inside(Lerp(route[i-1],route[i],float(sample)/40))) return false;
        return true;
    }

    // Independent flat-floor navigation model: candidate entry legs are direct,
    // then follow production TrackPoint()/EntryScore() policy. It intentionally
    // does not simulate Detour, core movement ownership, fear, hitboxes or packets.
    struct Plan { std::vector<Point> path; int sign=0; float entry=0; };
    using Track = Point (*)(int);
    Point Ellipse(int index)
    {
        float const angle=6.28318530718f*float(index)/kite::TrackPoints;
        return At(18*std::cos(angle),11*std::sin(angle));
    }
    Point Capsule(int index)
    {
        constexpr float pi=3.14159265359f, r=11, straight=14;
        int const wrapped=(index%int(kite::TrackPoints)+int(kite::TrackPoints))%int(kite::TrackPoints);
        float s=(2*straight+2*pi*r)*float(wrapped)/kite::TrackPoints;
        if (s<straight) return At(7-s,11);
        s-=straight;
        if (s<pi*r) return At(-7+r*std::cos(pi/2+s/r),r*std::sin(pi/2+s/r));
        s-=pi*r;
        if (s<straight) return At(-7+s,-11);
        s-=straight;
        return At(7+r*std::cos(-pi/2+s/r),r*std::sin(-pi/2+s/r));
    }
    Plan PlanOnFlatFloor(Point bot, Point wolf, float speed, int direction=0, Track track=kite::TrackPoint,
        float planSeconds=kite::PlanSeconds)
    {
        Plan best;
        float bestScore=-std::numeric_limits<float>::infinity();
        for (int sign : {1,-1})
        {
            if (direction && direction!=sign) continue;
            for (unsigned entry=0; entry<kite::TrackPoints; ++entry)
            {
                std::vector<Point> route{bot,track(int(entry))};
                float const entryLength=kite::Distance(route[0],route[1]);
                float length=entryLength;
                int index=int(entry);
                for (unsigned count=0; length<speed*planSeconds && count<kite::TrackPoints*4; ++count)
                {
                    int const next=(index+sign+int(kite::TrackPoints))%int(kite::TrackPoints);
                    Point const p=track(next);
                    length += kite::Distance(route.back(),p);
                    route.push_back(p);
                    index=next;
                }
                float const score=kite::EntryScore(route,wolf,speed,entryLength);
                if (score>bestScore) { bestScore=score; best={std::move(route),sign,entryLength}; }
            }
        }
        return best;
    }
    struct Walker
    {
        Point position;
        std::vector<Point> path;
        size_t next=1;
        void Set(std::vector<Point> route) { path=std::move(route); next=1; }
        float Move(float step)
        {
            float const requested=step;
            while (step>0 && next<path.size())
            {
                float const d=kite::Distance(position,path[next]);
                if (d<=step) { position=path[next++]; step-=d; }
                else { position=Lerp(position,path[next],step/d); step=0; }
            }
            return requested-step;
        }
        float Remaining() const
        {
            if (next>=path.size()) return 0;
            float result=kite::Distance(position,path[next]);
            for (size_t i=next+1; i<path.size(); ++i) result+=kite::Distance(path[i-1],path[i]);
            return result;
        }
    };

    void Geometry()
    {
        for (unsigned i=0; i<kite::TrackPoints; ++i)
        {
            Check(kite::Inside(kite::TrackPoint(int(i))),"track vertex inside stage");
            for (int sign : {1,-1})
            {
                std::vector<Point> leg{kite::TrackPoint(int(i)),kite::TrackPoint(int(i)+sign)};
                Check(Bounded(leg),"complete track segment inside stage");
            }
        }
        Check(kite::Distance(kite::TrackPoint(0),kite::TrackPoint(int(kite::TrackPoints)))<0.01f,"track closes");
        Check(!kite::Inside(At(0,28)),"negative control: old 28 yd clamp escapes stage");
        Check(!kite::Inside(At(0,0,92.0f)),"hall height rejected");
        Check(!kite::Inside(At(0,0,89.0f)),"underfloor rejected");
        Check(kite::Inside(At(18.9f,11.9f)),"stage corner inside validated rectangle");
        Check(kite::OutsideDistance(At(19,12))==0,"box boundary has zero outside distance");
        Check(std::abs(kite::OutsideDistance(At(22,16))-5)<0.01f,"outside distance uses actual nearest stage box point");
        // [2026-12-09 站长口径] 顺着轨道跑：从任意轨道点出发、任取 8 个连续点，
        //   整段都必须留在舞台内（不再逐段寻路，所以路径正确性只取决于轨道本身）。
        for (unsigned i=0; i<kite::TrackPoints; ++i)
            for (int sign : {1,-1})
            {
                std::vector<Point> window;
                for (int k=1; k<=8; ++k) window.push_back(kite::TrackPoint(int(i)+sign*k));
                Check(Bounded(window),"8-point track window inside stage");
            }
    }

    void Entry()
    {
        Point const wolf=At(0,0);
        Check(std::isfinite(kite::EntryScore({At(10,0),At(-10,0)},wolf,10.5f,20)),"safe entry endpoint admits transit near wolf");
        Check(std::isfinite(kite::EntryScore({At(10,0),At(10,4),At(-10,4)},wolf,10.5f,24)),"entry scoring does not veto intermediate points");
        // First two seconds are safe; crossing the wolf only occurs later.
        std::vector<Point> delayed{At(30,0),At(30,30),At(-30,-30)};
        Check(std::isfinite(kite::EntryScore(delayed,wolf,10.5f,Length(delayed))),"late transit does not veto endpoint admission");
        Check(!std::isfinite(kite::EntryScore({},wolf,10.5f,0)),"empty entry rejected");
        Check(!std::isfinite(kite::EntryScore({At(10,0),At(18,0)},wolf,0,8)),"zero movement speed rejected");

        unsigned admitted=0;
        for (unsigned i=0; i<kite::TrackPoints; ++i)
        {
            Point const start=kite::TrackPoint(int(i));
            Plan const plan=PlanOnFlatFloor(start,wolf,10.5f);
            if (plan.path.empty()) continue;
            ++admitted;
            Check(Bounded(plan.path),"entry and complete flat-floor route bounded");
            // Far starts must not join a point in the old 10 yd orbit. A safe
            // tangential join is allowed; zero join length is not required.
            if (kite::Distance(start,wolf)>17.0f)
                Check(SegmentGap(plan.path[0],plan.path[1],wolf)>11.0f,"far start does not shrink into old 10 yd orbit");
            float gap=std::numeric_limits<float>::infinity();
            for (size_t j=1; j<plan.path.size(); ++j)
                gap=std::min(gap,SegmentGap(plan.path[j-1],plan.path[j],wolf));
            Check(gap>10.0f,"complete fixed route avoids center wolf");
        }
        Check(admitted==kite::TrackPoints,"all track starts produce a route");
        // Deterministic old radial correction: a 25 yd start is sent to 10 yd.
        Point const oldStart=At(25,0), oldEnd=At(10*std::cos(0.4f),10*std::sin(0.4f));
        Check(SegmentGap(oldStart,oldEnd,wolf)<10.1f,"negative control: old far-distance correction shrinks gap");
    }

    void Continuity()
    {
        Check(kite::KeepRunning(42,42,false,2.001f),"running spline retained above renewal threshold");
        Check(!kite::KeepRunning(42,42,false,2.0f),"renew exactly at two seconds");
        Check(!kite::KeepRunning(42,42,false,1.999f),"renew below two seconds");
        Check(!kite::KeepRunning(42,42,true,8),"stopped spline immediately repaired");
        Check(!kite::KeepRunning(42,43,false,8),"replaced spline immediately repaired");
        Check(!kite::KeepRunning(0,42,false,8),"missing expected spline immediately repaired");
        Check(!kite::KeepRunning(42,42,false,0),"completed route replaced");
    }

    struct ModelResult { float minGap=1000; unsigned launches=0, stops=0; };
    ModelResult Pursuit(char const* name, Track track, float botSpeed=10.5f, float wolfSpeed=7.0f,
        float planSeconds=kite::PlanSeconds)
    {
        constexpr float dt=0.01f;
        ModelResult result;
        for (unsigned start=0; start<kite::TrackPoints; ++start)
        {
            Walker bot{track(int(start)),{},1};
            Point wolf=At(0,0);
            int direction=0;
            float minGap=kite::Distance(bot.position,wolf);
            unsigned stationary=0;
            for (unsigned tick=0; tick<2000; ++tick)
            {
                if (bot.Remaining()/botSpeed<=kite::RenewSeconds)
                {
                    Plan plan=PlanOnFlatFloor(bot.position,wolf,botSpeed,direction,track,planSeconds);
                    Check(!plan.path.empty(),"pursuit renewal has an admissible route");
                    if (plan.path.empty()) break;
                    Check(Bounded(plan.path),"pursuit planned route stays within stage");
                    direction=plan.sign;
                    bot.Set(std::move(plan.path));
                    ++result.launches;
                }
                if (bot.Move(botSpeed*dt)<0.005f) ++stationary;
                float const gap=kite::Distance(wolf,bot.position);
                if (gap>0) wolf=Lerp(wolf,bot.position,std::min(1.0f,wolfSpeed*dt/gap));
                minGap=std::min(minGap,kite::Distance(bot.position,wolf));
                Check(kite::Inside(bot.position),"20 s pursuit position remains on stage");
            }
            result.minGap=std::min(result.minGap,minGap);
            result.stops+=stationary;
            Check(stationary==0,"20 s pursuit has no endpoint stops");
            Check(minGap>5.0f,"20 s pursuit preserves more than five center yards");
        }
        std::cout << "MODEL shape=" << name << " plan_seconds=" << planSeconds
            << " starts=32,wolf=center,duration=20s,dt=0.01 bot=" << botSpeed << " wolf=" << wolfSpeed
            << " min_center_gap=" << result.minGap << " launches=" << result.launches << " stationary_ticks=" << result.stops << '\n';
        return result;
    }
}

int main()
{
    Geometry(); Entry(); Continuity();
    Pursuit("production",kite::TrackPoint);
    Pursuit("ellipse_18x11",Ellipse,10.5f,7.0f,8);
    Pursuit("capsule_r11_centers_x7",Capsule,10.5f,7.0f,8);
    Pursuit("ellipse_18x11",Ellipse,10.5f,7.0f,22);
    Pursuit("capsule_r11_centers_x7",Capsule,10.5f,7.0f,22);
    std::cout << "RESULT checks=" << checks << " failures=" << failed << '\n';
    std::cout << "SCOPE production geometry/scoring/continuity; flat-floor pursuit only; no live server or Detour validation\n";
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
