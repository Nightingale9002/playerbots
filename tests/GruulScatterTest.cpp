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
 // Once survival ties, remove deficits above the 85% safety line, then
 // minimize total actual damage. A lower total must not hide a near death.
 Score lessDamage{0,.95f,5000,.01f},lowerRisk{0,.6f,6000,0};assert(Better(lowerRisk,lessDamage));
 lessDamage.margin=0;assert(Better(lessDamage,lowerRisk));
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
 // Joint expansion escapes single-actor local minima within each walk budget.
 Plan joint;joint.count=25;
 for(unsigned i=0;i<25;++i){auto& a=joint.actors[i];a.point={float(int(i%5)-2)*12,float(int(i/5)-2)*12,0};a.health=9000;a.distance=14;a.movable=true;for(unsigned j=0;j<25;++j)joint.base[i][j]=6500;}
 joint.Snapshot();auto proposal=joint.Propose();assert(joint.Risk(joint.damage).deaths>0);assert(proposal.Risk(proposal.damage).deaths==0);
 auto proposalExact=proposal;proposalExact.Snapshot();
 for(unsigned i=0;i<25;++i)assert(std::fabs(proposal.damage[i]-proposalExact.damage[i])<.2f);
 assert(proposal.pairs<=3*300+2*25*13*24);assert(proposal.candidates<=3*25+2*25*13);
 for(unsigned i=0;i<25;++i)assert(Distance(joint.actors[i].point,proposal.actors[i].point)<=14.001f);
 auto locked=joint;locked.actors[0].movable=false;locked.actors[1].distance=0;locked.Snapshot();auto lockedProposal=locked.Propose();
 assert(!lockedProposal.moved[0] && !lockedProposal.moved[1]);assert(Distance(lockedProposal.actors[0].point,locked.actors[0].point)==0);
 assert(Distance(lockedProposal.actors[1].point,locked.actors[1].point)==0);
 // Safe healers prefer a short move; a lethal short endpoint must retain the
 // longer escape. The preference preserves exact incremental damage edges.
 Plan healer;healer.count=2;
 healer.actors[0].movable=true;healer.actors[0].distance=20;healer.actors[0].preferred=3;
 healer.actors[0].health=healer.actors[1].health=100000;
 healer.base[0][1]=healer.base[1][0]=9000;healer.Snapshot();auto shortHeal=healer.Propose();
 assert(Distance(healer.actors[0].point,shortHeal.actors[0].point)<=3.001f);
 healer.actors[0].health=healer.actors[1].health=5000;healer.Snapshot();auto escape=healer.Propose();
 assert(escape.Risk(escape.damage).deaths==0 && Distance(healer.actors[0].point,escape.actors[0].point)>3);
 auto healExact=escape;healExact.Snapshot();
 for(unsigned i=0;i<2;++i)assert(std::fabs(escape.damage[i]-healExact.damage[i])<.1f);
 // Only admitted endpoints are supplied. Other actors remain at actual points.
 std::array<unsigned,4> ids{{0,1,2,3}};std::array<Point,4> ends{};
 for(unsigned k=0;k<4;++k)ends[k]=proposal.actors[ids[k]].point;
 auto batch=joint;assert(batch.CommitBatch(ids,ends,4));auto batchExact=batch;batchExact.Snapshot();
 for(unsigned i=0;i<25;++i){assert(std::fabs(batch.damage[i]-batchExact.damage[i])<.1f);if(i>=4)assert(Distance(batch.actors[i].point,joint.actors[i].point)==0);}
 assert(batch.accepted<=4 && batch.candidates<=15 && batch.pairs<=300+15*24+300);
 auto unchanged=joint;std::array<Point,4> clippedEnds{};for(unsigned k=0;k<4;++k)clippedEnds[k]=joint.actors[k].point;
 assert(!unchanged.CommitBatch(ids,clippedEnds,4));assert(!unchanged.CommitBatch(ids,ends,0));assert(!unchanged.CommitBatch(ids,ends,5));
 ids[1]=ids[0];assert(!unchanged.CommitBatch(ids,ends,4));ids[1]=1;ids[0]=25;assert(!unchanged.CommitBatch(ids,ends,4));
 ids[0]=0;unchanged.actors[0].movable=false;assert(!unchanged.CommitBatch(ids,ends,4));
 // Cooperative moves can outperform either isolated move.
 Plan cooperative;cooperative.count=3;
 cooperative.actors[0].point={0,0,0};cooperative.actors[1].point={10,0,0};cooperative.actors[2].point={-5,0,0};
 for(unsigned i=0;i<3;++i){cooperative.actors[i].health=5000;cooperative.actors[i].distance=20;cooperative.actors[i].movable=i<2;}
 for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)cooperative.base[i][j]=9000;cooperative.Snapshot();
 std::array<unsigned,4> pairIds{{0,1,0,0}};std::array<Point,4> pairEnds{{{15,0,0},{30,0,0}}};
 auto single=cooperative;single.CommitBatch(pairIds,pairEnds,1);
 auto other=cooperative;std::array<unsigned,4> otherIds{{1}};std::array<Point,4> otherEnds{{pairEnds[1]}};other.CommitBatch(otherIds,otherEnds,1);
 assert(cooperative.CommitBatch(pairIds,pairEnds,2));assert(Better(cooperative.Risk(cooperative.damage),single.Risk(single.damage)));
 assert(Better(cooperative.Risk(cooperative.damage),other.Risk(other.damage)));
 // Local refinement cannot overwrite native goals already accepted this batch.
 auto preserved=batch;std::array<bool,25> wasMoved=batch.moved;
 preserved.Improve([&](unsigned i){assert(!wasMoved[i]);return std::array<Point,6>{};},[](unsigned,Point&){return false;});
 for(unsigned i=0;i<25;++i)if(wasMoved[i])assert(Distance(batch.actors[i].point,preserved.actors[i].point)==0);
 std::cout<<"PASS scatter: summed hits, survival ordering, humans, native paths, cached edges, projected endpoint, skill, slow stages, joint proposals, batch subsets and bounded work\n";
}
