#include "playerbot/GroundPacking.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <set>
using uint8=unsigned char;
using uint32=unsigned;
constexpr uint8 ROLE_TANK=0,ROLE_MELEE=1,ROLE_MID=2,ROLE_RANGED=3,ROLE_HEALER=4;
constexpr float LEASH_DIST=40;
namespace G3D {
struct Vector3 {float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}
 Vector3 operator*(float n)const{return {x*n,y*n,z*n};}float squaredLength()const{return x*x+y*y+z*z;}float length()const{return std::sqrt(squaredLength());}};
}
struct Map {bool IsInLineOfSight(float,float,float,float,float,float,bool){return true;}};
struct Unit {float x=0,y=0,z=0;float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}float GetOrientation(){return 0;}};
struct Group {std::map<unsigned,unsigned> groups;unsigned GetMemberGroup(unsigned guid){return groups.at(guid);}};
struct Player:Unit {unsigned guid=0,role=ROLE_RANGED;bool human=false;Map* map=nullptr;Group* group=nullptr;
 bool HasCharmer(){return false;}void* GetPlayerbotAI(){return human?nullptr:this;}unsigned GetGUIDLow(){return guid;}unsigned GetObjectGuid(){return guid;}
 Map* GetMap(){return map;}Group* GetGroup(){return group;}char const* GetName(){return "fixture";}};
struct PlayerbotAI {static bool IsHeal(Player* p){return p->role==ROLE_HEALER;}};
struct Slot {unsigned guid=0,role=0;float x=0,y=0,z=0;};
struct Plan {unsigned groupId=1,mapId=565,instanceId=1,bossEntry=19044;bool tacticalSpread=false;std::vector<Slot> slots;};
namespace encountertactics {struct Rule {float separation=8,rangedBossDistance=0,subgroupRange=35;bool preferWall=false;};}
std::mutex planMutex;std::map<unsigned,Plan> plans;
auto& PlanMutex(){return planMutex;}auto& Plans(){return plans;}
uint8 RoleOf(Player* p,Unit*){return p->role;}
auto ScanHostiles(Player*,float){return std::vector<unsigned>{};}
float Dist2d(float x,float y,float a,float b){return std::hypot(x-a,y-b);}
bool TerrainOK(Map*,float,float,float,float& z){z=0;return true;}
bool SafeFromIdleHostiles(Player*,float,float,std::vector<unsigned> const&){return true;}
bool hazard=false,nativePath=true;
bool SafeFromHazards(Player*,float x,float y){return !hazard || std::hypot(x-12,y)>3;}
bool PathLooksWalkable(Map*,float,float,float,float,float,float){return true;}
bool PathSafeFromHazards(Player*,float,float,float,float,float,float){return true;}
Unit* CombatRangeTarget(Player*,Unit* boss){return boss;}
float UsableCombatCenterRange(Player*,Unit*,uint8){return 40;}
float UsableCombatRange(Player*,Unit*,uint8){return 40;}
bool WallAt(Map*,float,float,float,float,float){return false;}
constexpr unsigned PATHFIND_NOPATH=1,PATHFIND_INCOMPLETE=2;
struct PathFinder {Player* p;std::vector<G3D::Vector3> points;PathFinder(Player* actor):p(actor){}
 bool calculate(float x,float y,float z){points={{p->x,p->y,p->z},{x,y,z}};return nativePath;}
 unsigned getPathType(){return nativePath?0:PATHFIND_INCOMPLETE;}auto const& getPath(){return points;}};
struct Logger {template<class... Args>void outError(char const* format,Args... args){std::fprintf(stderr,format,args...);std::fputc('\n',stderr);}}sLog;
// INSERT_PRODUCTION
unsigned checks=0,scenarios=0;
void Check(bool ok){++checks;if(!ok){std::fprintf(stderr,"failed check %u scenario %u\n",checks,scenarios);std::abort();}}
struct Fixture {
 Map map;Group group;Unit boss;std::vector<Player> actors;std::vector<Player*> members;Plan plan;
 Fixture(unsigned count):actors(count){plans.clear();nativePath=true;hazard=false;
  for(unsigned i=0;i<count;++i){auto& p=actors[i];p.guid=i+1;p.group=&group;p.map=&map;group.groups[p.guid]=i/5;members.push_back(&p);}++scenarios;}
 void Anchor(unsigned i,float x,float y){auto& p=actors[i];p.role=ROLE_TANK;p.x=x;p.y=y;plan.slots.push_back({p.guid,p.role,x,y,0});}
 Slot At(unsigned i){for(auto s:plan.slots)if(s.guid==i+1)return s;auto p=actors[i];return {p.guid,p.role,p.x,p.y,p.z};}
 bool Run(){return ApplyTacticalSpread(&actors[0],&boss,&actors[0],members,plan,{});}
 void Verify(){Check(plan.tacticalSpread);
  auto tank=At(0);for(unsigned i=0;i<actors.size();++i)if(actors[i].role==ROLE_HEALER){auto h=At(i);Check(Dist2d(h.x,h.y,tank.x,tank.y)<=40.001f);}
  for(unsigned i=0;i<actors.size();++i)for(unsigned j=i+1;j<actors.size();++j){auto a=At(i),b=At(j);
  float d=Dist2d(a.x,a.y,b.x,b.y);if(group.groups[i+1]==group.groups[j+1])Check(d<=35.001f);
  if(actors[i].role!=ROLE_TANK || actors[j].role!=ROLE_TANK)Check(d>=7.999f);}}
};
int main(){
 {Fixture f(3);f.Anchor(0,0,0);f.actors[1].role=ROLE_HEALER;f.actors[1].x=12;f.actors[2].x=21;
  Check(f.Run());Check(std::fabs(f.At(1).x-12)<.001f);Check(std::fabs(f.At(2).x-21)<.001f);f.Verify();}
 {Fixture f(2);f.Anchor(0,0,0);f.actors[1].x=39;Check(f.Run());Check(f.At(1).x<35);Check(Dist2d(39,0,f.At(1).x,f.At(1).y)<15);f.Verify();}
 {Fixture f(2);f.Anchor(0,0,0);f.actors[1].x=12;hazard=true;Check(f.Run());Check(SafeFromHazards(&f.actors[1],f.At(1).x,f.At(1).y));f.Verify();}
 for(unsigned trial=0;trial<12;++trial){Fixture f(25);f.Anchor(0,4,0);f.Anchor(1,-4,0);
  for(unsigned i=2;i<25;++i){auto& p=f.actors[i];p.role=i<9?ROLE_HEALER:ROLE_RANGED;
   float a=trial*.1f;p.x=-18*std::cos(a);p.y=-18*std::sin(a);}
  if(trial%3==0){f.actors[24].human=true;f.actors[24].x=10;f.actors[24].y=10;}
  Check(f.Run());f.Verify();}
 {Fixture f(2);f.actors[0].human=f.actors[1].human=true;f.actors[0].x=-30;f.actors[1].x=30;
  Check(!f.Run());Check(!f.plan.tacticalSpread);}
 {Fixture f(2);f.Anchor(0,0,0);nativePath=false;Check(!f.Run());Check(!f.plan.tacticalSpread);}
 std::printf("PASS common spread: %u scenarios, %u checks; nearest, 25 players, heal coverage, mixed humans, subgroup <=35, hazards, native path rejection\n",scenarios,checks);
}
