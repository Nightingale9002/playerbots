#include "playerbot/BossPullGeometry.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace ai::spread;
static int checks=0;
static void require(bool value) { ++checks; if(!value) {std::cerr<<"failed check "<<checks<<"\n"; std::exit(1);} }
static Point toward(Point from,Point to,float step)
{
    float d=Distance(from,to);if(d<=step)return to;
    from.x+=(to.x-from.x)*step/d;from.y+=(to.y-from.y)*step/d;from.z+=(to.z-from.z)*step/d;return from;
}
int main()
{
    Point c{}, seat{6.98f,0,0}, tank=seat,boss{10,0,0};
    auto goal=[&](bool aggro,bool moving,bool casting,float tolerance=2.0f){return BossPullDestination(boss,tank,c,seat,tolerance,.5f,3.8f,5.7f,aggro,moving,casting);};
    require(goal(true,false,false).phase==BossPullPhase::Guide); // standing on tank seat is not boss arrival
    require(goal(false,false,false).phase==BossPullPhase::Wait);
    require(goal(true,false,true).phase==BossPullPhase::Wait);
    boss={0,0,0};require(goal(true,true,false).phase==BossPullPhase::Settle);
    auto g=goal(true,false,false);require(g.phase==BossPullPhase::Seat);
    require(Distance(g.point,c)<Distance(seat,c));
    require(Distance(g.point,boss)+.5f<=5.7001f);
    // Residual boss error in every direction must still leave a safe tank seat.
    for(int angle=0;angle<360;angle+=5)
    {
        boss={2*std::cos(angle*Pi/180),2*std::sin(angle*Pi/180),0};
        g=goal(true,false,false,2.001f);require(g.phase==BossPullPhase::Seat);
        require(Distance(g.point,boss)+.5f<=5.7001f);
    }
    boss={0,0,4};require(goal(true,false,false).phase==BossPullPhase::Wait);
    boss={std::numeric_limits<float>::quiet_NaN(),0,0};require(goal(true,false,false).phase==BossPullPhase::Wait);
    require(BossPullDestination(c,tank,c,seat,2,.5f,0,0,true,false,false).phase==BossPullPhase::Wait);
    // Admission is for the next short leg, so distant hazards/navmesh failures
    // cannot prevent a safe first step. Native route admission still follows.
    Point probe=BossCarryProbe({0,0,0},{40,0,0});require(Distance(probe,{5,0,0})<.001f);
    probe=BossCarryProbe({0,0,0},{3,0,4});require(Distance(probe,{3,0,4})<.001f);
    probe=BossCarryProbe({0,0,0},{6,0,8});require(Distance(probe,{3,0,4})<.001f);
    // Regression: restarting inward inside a wide native chase dead zone
    // stopped on alternating sides of center (+0.975/-1.675) at 0.5 tolerance.
    boss={-1.675f,0,0};tank={.75f,0,0};
    g=BossPullDestination(boss,tank,c,seat,.5f,.25f,3.8f,7.6f,true,false,false);
    require(g.phase==BossPullPhase::Guide && g.point.x<boss.x);
    require(Distance(g.point,boss)>7.6f);
    require(BossPullDestination(boss,tank,c,seat,.5f,.25f,3.8f,7.6f,true,false,true).phase==BossPullPhase::Wait);
    require(BossPullDestination(boss,tank,c,seat,.5f,.25f,3.8f,7.6f,false,false,false).phase==BossPullPhase::Wait);
    // Close-loop chase model: actual tank run-back movement and boss chase
    // hysteresis, with boss stopped during casts. This tests ordering and
    // convergence, not navmesh/gameplay correctness.
    int scenarios=0;
    for(float chase: {5.7f,7.6f}) for(float tolerance: {2.0f,.5f})for(float arrival: {.5f,.25f})
    for(int angle=0;angle<360;angle+=30)for(float initial: {.6f,2.338f,3.0f,6.851f,10.0f,30.0f})
    {
        c={0,0,0};seat={6.98f,0,0};tank=seat;
        boss={initial*std::cos(angle*Pi/180),initial*std::sin(angle*Pi/180),0};
        bool moving=false,completed=false; int stable=0;
        Point target=tank;
        int lastMove=-20;
        for(int tick=0;tick<6000;++tick)
        {
            bool casting=tick>=30 && tick<70;
            g=BossPullDestination(boss,tank,c,seat,tolerance,arrival,3.8f,chase,true,moving,casting);
            if(g.phase==BossPullPhase::Seat)require(Distance(boss,c)<=tolerance+.001f && !moving);
            if(g.phase==BossPullPhase::Wait || Distance(tank,g.point)<=arrival)target=tank;
            else if(Distance(tank,target)<.001f || tick-lastMove>=20)
            {
                if(Distance(target,g.point)>arrival || Distance(tank,target)<.001f)
                { target=BossCarryProbe(tank,g.point);lastMove=tick; }
            }
            tank=toward(tank,target,.175f);
            float d=Distance(tank,boss);
            if(casting)moving=false;
            else
            {
                if(!moving && d>chase)moving=true;
                if(moving)
                {
                    boss=toward(boss,tank,std::min(.35f,std::max(0.0f,d-3.8f)));
                    if(Distance(boss,tank)<=3.8001f)moving=false;
                }
            }
            if(g.phase==BossPullPhase::Seat && Distance(tank,g.point)<=arrival && Distance(boss,c)<=tolerance && !moving)++stable;
            else stable=0;
            if(stable>=400){completed=true;break;}
        }
        if(!completed)std::cerr<<"no converge tol="<<tolerance<<" angle="<<angle<<" initial="<<initial<<" boss="<<boss.x<<","<<boss.y<<" tank="<<tank.x<<","<<tank.y<<" phase="<<int(g.phase)<<"\n";
        require(completed);++scenarios;
    }
    std::cout<<"PASS checks="<<checks<<" chase_scenarios="<<scenarios<<" stable_seconds=20\n";
}
