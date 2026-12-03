#include "playerbot/GruulScatter.h"
#include <cassert>
#include <iostream>
using namespace ai::gruul::scatter;
int main(){
 Plan p;p.count=4;
 for(unsigned i=0;i<4;++i){p.actors[i].health=10000;p.actors[i].movable=i==0;p.actors[i].distance=12;for(unsigned j=0;j<4;++j)p.base[i][j]=9000;}
 p.actors[0].point={0,0,0};p.actors[1].point={2,0,0};p.actors[2].point={0,2,0};p.actors[3].point={2,2,0};
 p.Snapshot();assert(p.damage[0]>24000);auto before=p.Risk(p.damage);
 p.Improve([](unsigned){return std::array<Point,6>{{{-10,0,0},{0,-10,0},{-8,-8,0},{0,0,0},{2,2,0},{10,0,0}}};},[](unsigned,Point&){return true;});
 assert(Better(p.Risk(p.damage),before));assert(p.pairs<=6+7*3);assert(p.candidates<=6);assert(p.accepted==1);
 Plan human=p;human.actors[0].movable=false;human.Snapshot();auto origin=human.actors[0].point;
 human.Improve([](unsigned){return std::array<Point,6>{};},[](unsigned,Point&){assert(false);return false;});
 assert(Distance(origin,human.actors[0].point)==0);
 Plan budget;budget.count=25;for(unsigned i=0;i<25;++i){budget.actors[i].health=10000;budget.actors[i].movable=true;budget.actors[i].distance=20;for(unsigned j=0;j<25;++j)budget.base[i][j]=9000;}
 budget.Snapshot();assert(budget.pairs==300);budget.Improve([](unsigned){return std::array<Point,6>{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{1,1,0},{-1,-1,0}}};},[](unsigned,Point&){return false;});
 assert(budget.pairs<=876);assert(budget.candidates<=24);assert(budget.accepted==0);
 Plan projected;projected.count=4;
 for(unsigned i=0;i<4;++i){projected.actors[i].health=10000;projected.actors[i].movable=i==0;projected.actors[i].distance=12;for(unsigned j=0;j<4;++j)projected.base[i][j]=9000;}
 projected.Snapshot();
 projected.Improve([](unsigned){return std::array<Point,6>{{{-10,0,0},{0,-10,0},{-8,-8,0},{0,0,0},{2,2,0},{10,0,0}}};},[](unsigned,Point& point){point.z=1;return true;});
 assert(projected.accepted==1);assert(projected.pairs<=6+7*3);
 auto expected=projected;expected.Snapshot();
 for(unsigned i=0;i<4;++i)assert(std::fabs(projected.damage[i]-expected.damage[i])<0.1f);
 Plan skill;skill.count=2;skill.actors[0].movable=true;skill.actors[0].skill=true;skill.actors[0].skillPoint={30,0,0};
 skill.actors[0].health=skill.actors[1].health=5000;skill.base[0][1]=skill.base[1][0]=9000;
 skill.Snapshot();skill.Improve([](unsigned){return std::array<Point,6>{{{30,0,0},{0,0,0},{0,0,0},{0,0,0},{0,0,0},{0,0,0}}};},[](unsigned,Point&){return true;});
 assert(skill.accepted==1 && skill.Risk(skill.damage).deaths==0);
 // A blocked optimum must allow a reachable second direction to save a player.
 Plan blocked;blocked.count=2;blocked.actors[0].movable=true;blocked.actors[0].distance=12;
 blocked.actors[0].health=blocked.actors[1].health=5000;blocked.base[0][1]=blocked.base[1][0]=9000;
 blocked.Snapshot();unsigned probes=0;
 blocked.Improve([](unsigned){return std::array<Point,6>{{{12,0,0},{-10,0,0},{0,0,0},{0,0,0},{0,0,0},{0,0,0}}};},
     [&](unsigned,Point& p){++probes;return p.x<0;});
 assert(probes==2 && blocked.accepted==1 && blocked.actors[0].point.x<0);
 // A projected optimum may become unsafe; the other directions still matter.
 Plan clipped=blocked;clipped.actors[0].point={0,0,0};clipped.Snapshot();probes=0;
 clipped.Improve([](unsigned){return std::array<Point,6>{{{12,0,0},{-10,0,0},{0,0,0},{0,0,0},{0,0,0},{0,0,0}}};},
     [&](unsigned,Point& p){++probes;if(p.x>0)p={0,0,0};return true;});
 assert(probes==2 && clipped.accepted==1 && clipped.actors[0].point.x<0);
 auto clippedExpected=clipped;clippedExpected.Snapshot();
 for(unsigned i=0;i<2;++i)assert(std::fabs(clipped.damage[i]-clippedExpected.damage[i])<0.1f);
 Budget b;b.Build(1000,7,1);assert(std::fabs(b.Remaining(1000)-14.0f)<0.001f);assert(b.Remaining(1000)>b.Remaining(1500));assert(b.Remaining(9000)==0);
 b.Build(1000,7,5);assert(b.Remaining(1000)==0);
 b.Build(1000,7,4);assert(std::fabs(b.Remaining(1000)-1.4f)<0.001f);assert(std::fabs(b.Remaining(1500)-0.7f)<0.001f);
 assert(b.Remaining(2000)==0);
 b.Build(1000,7,1);assert(std::fabs(b.SecondsRemaining(1500)-3.5f)<0.001f);
 Score deaths{1,0.1,0.1},survive{0,0.99,10};assert(Better(survive,deaths));
 // Once survival ties, minimize actual post-absorb damage, not risk ratios.
 Score lessDamage{0,.95f,5000},lowerRisk{0,.6f,6000};assert(Better(lessDamage,lowerRisk));
 // Blocked high-risk actors cannot consume every tick indefinitely.
 Plan fair;fair.count=25;
 for(unsigned i=0;i<25;++i){fair.actors[i].health=10000;fair.actors[i].distance=20;fair.actors[i].movable=true;for(unsigned j=0;j<25;++j)fair.base[i][j]=9000;}
 unsigned seen=0;
 for(unsigned begin=0;begin<28;begin+=4){fair.Snapshot();unsigned calls=0;
   fair.Improve([](unsigned i){float a=i*.8f;return std::array<Point,6>{{{20*std::cos(a),20*std::sin(a),0}}};},
     [&](unsigned i,Point&){++calls;seen|=1u<<i;return false;},begin);
   assert(calls<=4);assert(fair.pairs<=972);assert(fair.candidates<=24);
 }
 assert(seen==((1u<<25)-1));
 // With zero incoming blast damage there is no reason to generate/probe paths.
 Plan quiet;quiet.count=2;quiet.actors[0].movable=true;quiet.actors[0].distance=20;quiet.Snapshot();
 assert(quiet.HasWork());quiet.actors[0].distance=0;assert(!quiet.HasWork());quiet.actors[0].distance=20;
 quiet.Improve([](unsigned){assert(false);return std::array<Point,6>{};},[](unsigned,Point&){assert(false);return false;});
 // Coordinated moves must leave the incremental edge cache exactly equivalent
 // to a fresh snapshot even when earlier moves invalidate later rankings.
 fair.Snapshot();auto fairBefore=fair.Risk(fair.damage);
 fair.Improve([](unsigned i){float a=i*2.39996323f;std::array<Point,6> p{};for(unsigned k=0;k<6;++k)p[k]={20*std::cos(a+k*1.04719755f),20*std::sin(a+k*1.04719755f),0};return p;},[](unsigned,Point&){return true;});
 assert(Better(fair.Risk(fair.damage),fairBefore));auto rebuilt=fair;rebuilt.Snapshot();
 for(unsigned i=0;i<25;++i)assert(std::fabs(fair.damage[i]-rebuilt.damage[i])<.2f);
 std::cout<<"PASS scatter: summed hits, survival ordering, humans, alternate native paths, cached edges, projected endpoint, skill beyond walk budget, bounded geometry, all four slow stages\n";
}
