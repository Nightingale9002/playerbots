#include "GruulScatterFixture.h"
#include <cassert>
#include <cstdint>
#include <iostream>
using uint64=std::uint64_t;
namespace scatter=ai::gruul::scatter;
struct Goal {Point point;bool valid=false;};
struct Member {struct {struct {unsigned guid;} member;} role;Goal goal;Point proposalPoint;bool proposalMade=false,proposalValid=false;};
struct Player {unsigned id;unsigned GetGUIDLow() const{return id;}};
struct State {std::vector<Member> members;unsigned cursor=0,frame=0,calls=0,localJobs=0;uint64 paths=0,geometry=0;Point center;bool reject=false,project=false;};
unsigned pathCount=0;void ProbeFrame(){}
bool Route(Player* p,Point& point,State& s,float maxLength,Goal& goal,bool shortStep){
 assert(shortStep);++s.calls;if(s.frame>=4)return false;++s.frame;++s.paths;++pathCount;
 if(s.reject)return false;
 if(s.project)point={float(int(p->id%5)-2)*12,float(int(p->id/5)-2)*12,0};
 goal={point,true};return true;
}
bool SkillGoal(Player*,void*,State&,float,Goal&){return false;}
void SolveBatch(Plan& plan,State& s){
 std::array<Player,25> storage{};std::array<Player*,25> players{};std::array<Member*,25> members{};
 std::array<Goal,25> skillGoals{},pending{};std::array<float,25> seconds{};Player* main=nullptr;Player* off=nullptr;void* boss=nullptr;
 for(unsigned i=0;i<plan.count;++i){storage[i].id=i;players[i]=&storage[i];members[i]=&s.members[i];}
 uint64 const pathsBefore=s.paths;pathCount=s.frame;
 plan.Snapshot();
 // INSERT_PRODUCTION
}
State Members(unsigned count){State s;for(unsigned i=0;i<count;++i){Member m;m.role.member.guid=i;s.members.push_back(m);}return s;}
int main(){
 auto scenarios=Generate();Plan initial=scenarios[100].plan;
 auto p=initial;auto s=Members(25);SolveBatch(p,s);
 assert(s.frame==4 && s.calls==4 && s.localJobs==0 && p.accepted>0 && p.accepted<=4);
 unsigned moved=0;
 for(unsigned i=0;i<25;++i){assert(s.members[i].proposalMade);if(p.moved[i]){++moved;assert(s.members[i].goal.valid);assert(Distance(s.members[i].goal.point,p.actors[i].point)<.01f);}else assert(Distance(p.actors[i].point,initial.actors[i].point)==0);}
 assert(moved==p.accepted);
 // Another raid may have consumed the shared native budget already. Keep
 // queued proposals untouched for the next frame and skip local geometry.
 p=initial;s=Members(25);s.frame=4;SolveBatch(p,s);assert(s.calls==0 && p.accepted==0 && s.localJobs==0);
 auto expected=initial;expected.Snapshot();auto queued=expected.Propose();
 for(unsigned i=0;i<25;++i)assert(s.members[i].proposalValid==queued.moved[i]);
 s.frame=0;SolveBatch(p,s);assert(s.calls==4 && p.accepted>0);
 // Full rejection must never authorize a goal or score an unchecked teammate.
 p=initial;s=Members(25);s.reject=true;SolveBatch(p,s);assert(s.frame==4 && s.calls==4 && p.accepted==0);
 for(unsigned i=0;i<25;++i){assert(!p.moved[i] && !s.members[i].goal.valid);assert(Distance(p.actors[i].point,initial.actors[i].point)==0);}
 // Native projection back to each origin eliminates the optimistic benefit.
 p=initial;s=Members(25);s.project=true;SolveBatch(p,s);assert(s.frame==4 && p.accepted==0);
 for(unsigned i=0;i<25;++i)assert(Distance(p.actors[i].point,initial.actors[i].point)==0);
 // Humans/airborne are fixed. A later landing generates its own proposal once.
 p=initial;p.actors[0].movable=p.actors[1].movable=false;s=Members(25);SolveBatch(p,s);
 assert(!s.members[0].proposalMade && !s.members[1].proposalMade);assert(!p.moved[0] && !p.moved[1]);
 s.frame=s.calls=s.localJobs=0;p=initial;p.actors[0].movable=false;SolveBatch(p,s);
 assert(!s.members[0].proposalMade && s.members[1].proposalMade && s.frame<=4);
 // Accepted native goals remain immutable reservations on following batches.
 p=initial;s=Members(25);SolveBatch(p,s);auto first=p;unsigned generated=0;
 for(unsigned i=0;i<25;++i){generated+=s.members[i].proposalMade;if(p.moved[i])p.actors[i].movable=false;}
 s.frame=s.calls=s.localJobs=0;SolveBatch(p,s);assert(s.frame<=4);
 for(unsigned i=0;i<25;++i)if(first.moved[i])assert(Distance(p.actors[i].point,first.actors[i].point)==0);
 assert(generated==25);
 std::cout<<"PASS actual scatter batch: native admission, projected endpoints, <=4 probes, early execution, fixed humans/airborne, delayed landing and persistent reservations\n";
}
