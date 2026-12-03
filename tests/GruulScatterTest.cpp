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
 assert(Better(p.Risk(p.damage),before));assert(p.pairs<=6+6*3);assert(p.candidates<=6);assert(p.accepted==1);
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
 Budget b;b.Build(1000,7,1);assert(b.Remaining(1000)>b.Remaining(1500));assert(b.Remaining(9000)==0);
 b.Build(1000,7,5);assert(b.Remaining(1000)==0);
 b.Build(1000,7,1);assert(std::fabs(b.SecondsRemaining(1500)-2.5f)<0.001f);
 Score deaths{1,0.1,0.1},survive{0,0.99,10};assert(Better(survive,deaths));
 std::cout<<"PASS scatter: summed hits, survival ordering, humans, path rejection, cached edges, projected endpoint, skill beyond walk budget, 876+96 cap, distance budget\n";
}
