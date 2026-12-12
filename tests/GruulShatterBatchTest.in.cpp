#include "GruulScatterFixture.h"
#include <cassert>
#include <cstdint>
#include <iostream>
using uint64=std::uint64_t;
namespace scatter=ai::gruul::scatter;
struct Goal {Point point;bool valid=false;bool repair=false;};
struct Member {struct {struct {unsigned guid;} member;} role;Goal goal;Point proposalPoint;bool proposalMade=false,proposalValid=false;
 unsigned scatterCandidate=0;Point scatterCandidateOrigin;};
struct Player {unsigned id;Point point;unsigned GetGUIDLow() const{return id;}};
Point Position(Player* p){return p->point;}
struct Attempt {unsigned guid;Point point;bool repair,accepted;};
struct State {std::vector<Member> members;unsigned cursor=0,frame=0,calls=0,localJobs=0,repairsLeft=4,repairCandidates=0;uint64 paths=0,geometry=0;Point center;
 bool reject=false,project=false,jointMade=false,repairPending=true,rejectFirstPoint=false;
 std::array<bool,25> seen{};std::array<Point,25> blocked{};std::vector<Attempt> attempts;};
void TraceMemberRoute(State&,Player*,char const*,char const*,Point const* =nullptr,float=-1.0f){}
unsigned pathCount=0;void ProbeFrame(){}
bool Route(Player* p,Point& point,State& s,float maxLength,Goal& goal,bool shortStep,bool repair=false){
 assert(shortStep);++s.calls;if(s.frame>=4)return false;
 if(repair && s.repairCandidates>=s.repairsLeft)return false;
 ++s.frame;++s.paths;++pathCount;
 bool rejected=s.reject;
 if(s.rejectFirstPoint){if(!s.seen[p->id]){s.seen[p->id]=true;s.blocked[p->id]=point;}rejected|=Distance(point,s.blocked[p->id])<.01f;}
 s.attempts.push_back({p->id,point,repair,!rejected});
 if(rejected)return false;
 if(s.project)point=Position(p);
 goal={point,true,repair};if(repair)++s.repairCandidates;return true;
}
bool SkillGoal(Player*,void*,State&,float,Goal&){return false;}
void SolveBatch(Plan& plan,State& s){
 std::array<Player,25> storage{};std::array<Player*,25> players{};std::array<Member*,25> members{};
 std::array<Goal,25> skillGoals{},pending{};std::array<float,25> seconds{};Player* main=nullptr;Player* off=nullptr;void* boss=nullptr;
 for(unsigned i=0;i<plan.count;++i){storage[i].id=i;storage[i].point=plan.actors[i].point;players[i]=&storage[i];
  for(auto& member:s.members)if(member.role.member.guid==i){members[i]=&member;break;}}
 uint64 const pathsBefore=s.paths;pathCount=s.frame;s.repairCandidates=0;
 plan.Snapshot();
 // INSERT_PRODUCTION
}
State Members(unsigned count){State s;for(unsigned i=0;i<count;++i){Member m;m.role.member.guid=i;s.members.push_back(m);}return s;}
Plan OneMovable(){Plan p;p.count=2;for(unsigned i=0;i<2;++i){p.actors[i].point={float(1-i),0,0};p.actors[i].distance=10;
 p.actors[i].health=10000;p.actors[i].reach=0;p.actors[i].movable=i==0;p.actors[i].emitter=true;}
 p.base[0][1]=p.base[1][0]=8000;return p;}
int main(){
 auto scenarios=Generate();Plan initial=scenarios[100].plan;
 auto p=initial;auto s=Members(25);SolveBatch(p,s);
 assert(s.frame==4 && s.calls==4 && s.localJobs==0 && p.accepted>0 && p.accepted<=4);
 unsigned moved=0;
 for(unsigned i=0;i<25;++i){assert(s.members[i].proposalMade==p.moved[i]);if(p.moved[i]){++moved;assert(s.members[i].goal.valid);assert(Distance(s.members[i].goal.point,p.actors[i].point)<.01f);}else assert(Distance(p.actors[i].point,initial.actors[i].point)==0);}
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
 s.frame=s.calls=0;p=initial;SolveBatch(p,s);assert(s.calls==4);
 for(auto const& m:s.members)assert(!m.proposalMade);
 // Native projection back to each origin eliminates the optimistic benefit.
 p=initial;s=Members(25);s.project=true;SolveBatch(p,s);assert(s.frame==4 && p.accepted==0);
 for(unsigned i=0;i<25;++i)assert(Distance(p.actors[i].point,initial.actors[i].point)==0);
 // Humans/airborne are fixed. Landing restores proposal eligibility.
 p=initial;p.actors[0].movable=p.actors[1].movable=false;s=Members(25);SolveBatch(p,s);
 assert(!s.members[0].proposalMade && !s.members[1].proposalMade);assert(!p.moved[0] && !p.moved[1]);
 s.frame=s.calls=s.localJobs=0;p=initial;p.actors[0].movable=false;SolveBatch(p,s);
 assert(!s.members[0].proposalMade && s.frame<=4);
 for(unsigned i=0;i<25;++i)assert(s.members[i].proposalMade==s.members[i].goal.valid);
 // A real player can appear after the ready roster is frozen. They have no
 // movement state but must influence proposals and native endpoint scoring.
 p=OneMovable();s=Members(1);Point const human=p.actors[1].point;
 float const startingGap=Distance(p.actors[0].point,human);
 SolveBatch(p,s);
 assert(s.members[0].goal.valid && Distance(p.actors[0].point,human)>startingGap);
 assert(!p.moved[1] && Distance(p.actors[1].point,human)==0);
 // A second landing wave only refines the new actor; no global expansion.
 auto late=initial;late.actors[0].movable=false;late.Snapshot();auto only=late;
 for(unsigned i=0;i<25;++i)only.actors[i].movable=i==1;
 auto cheap=only.Propose(false);
 late=initial;late.actors[0].movable=false;s=Members(25);s.jointMade=true;
 for(unsigned i=0;i<25;++i)s.members[i].proposalMade=i!=1;
 SolveBatch(late,s);assert(s.geometry==cheap.pairs+late.pairs);
 // Accepted native goals remain immutable reservations on following batches.
 p=initial;s=Members(25);SolveBatch(p,s);auto first=p;unsigned generated=0;
 for(unsigned i=0;i<25;++i){generated+=s.members[i].proposalMade;if(p.moved[i])p.actors[i].movable=false;}
 s.frame=s.calls=s.localJobs=0;SolveBatch(p,s);assert(s.frame<=4);
 for(unsigned i=0;i<25;++i)if(first.moved[i])assert(Distance(p.actors[i].point,first.actors[i].point)==0);
 assert(generated==first.accepted);
 // Simulate a complete phase with staggered landings and immediate arrivals.
 // The same actor cannot obtain another primary query after reaching its goal.
 for(bool reject:{false,true}){
   s=Members(25);s.reject=reject;auto actual=initial;
   for(unsigned frame=0;frame<100;++frame){
     p=actual;s.frame=0;
     for(unsigned i=0;i<25;++i){
       p.actors[i].movable=frame>=i/4;
       if(s.members[i].goal.valid)p.actors[i].point=s.members[i].goal.point;
     }
     SolveBatch(p,s);
     for(unsigned i=0;i<25;++i)if(p.moved[i])actual.actors[i].point=p.actors[i].point;
     assert(s.frame<=4 && s.paths<=4*(frame+1));
   }
   for(auto const& m:s.members)assert(m.proposalMade==m.goal.valid);
 }
 // A deterministic bad first endpoint stays bad, but the next distinct finite
 // native candidate can execute even after the optional repair budget is zero.
 auto one=OneMovable();s=Members(one.count);s.rejectFirstPoint=true;s.repairsLeft=0;
 p=one;SolveBatch(p,s);assert(!s.members[0].goal.valid && s.attempts.size()==1);
 for(unsigned frame=1;frame<13 && !s.members[0].goal.valid;++frame){s.frame=0;p=one;SolveBatch(p,s);assert(s.frame<=4);}
 assert(s.members[0].goal.valid && s.members[0].proposalMade && s.attempts.size()>1);
 assert(Distance(s.members[0].goal.point,s.blocked[0])>.01f && s.repairsLeft==0);
 // Repeated failure is finite at an unchanged origin. Every member receives
 // its own full/half direction cycle, and failed paths never spend repair wins.
 s=Members(25);s.reject=true;
 for(unsigned frame=0;frame<120;++frame){s.frame=0;p=initial;SolveBatch(p,s);assert(s.frame<=4 && s.repairsLeft==4);}
 unsigned finiteCalls=s.calls;
 for(auto const& m:s.members)assert(!m.proposalMade && m.scatterCandidate==13);
 for(unsigned frame=0;frame<20;++frame){s.frame=0;p=initial;SolveBatch(p,s);assert(s.frame<=4);}
 assert(s.calls==finiteCalls && s.repairsLeft==4);
 std::array<unsigned,25> attempts{};for(auto const& a:s.attempts)++attempts[a.guid];
 for(unsigned count:attempts)assert(count>=12 && count<=13);
 std::cout<<"PASS actual scatter batch: native admission, projected endpoints, <=4 probes, early execution, fixed humans/airborne, delayed landing and persistent reservations\n";
}
