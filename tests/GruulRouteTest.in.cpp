#include "playerbot/GruulScatter.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
using uint32=unsigned;using Point=ai::gruul::scatter::Point;namespace scatter=ai::gruul::scatter;
namespace G3D {struct Vector3 {float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}
 Vector3 operator*(float f)const{return {x*f,y*f,z*f};}float length()const{return std::sqrt(x*x+y*y+z*z);}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
float ground=0;constexpr float INVALID_HEIGHT=-100000;
struct Map {float GetHeight(float,float,float,bool){return ground;}};
struct Player {Map map;float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}float GetCombatReach(){return 1.5f;}
 unsigned GetInstanceId(){return 1;}unsigned GetGUIDLow(){return 1;}Map* GetMap(){return &map;}};
namespace MaNGOS {bool IsValidMapCoord(float x,float y,float z){return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}}
unsigned clockAt=1000;namespace WorldTimer {unsigned getMSTime(){return clockAt;}}
namespace hazard {
struct Hazard {float x,y,z,radius;};
float Reach(Hazard const& h){return h.radius;}
bool HazardBlocks(Player* bot,Hazard const& h,float x,float y,float z)
{return std::hypot(x-h.x,y-h.y)<h.radius+bot->GetCombatReach();}
}
struct State {unsigned denied=0,routeLogAt=0,paths=0,repairsLeft=4,repairCandidates=0;bool scatter=true;std::vector<hazard::Hazard> hazards;};
struct Goal {Point point;Movement::PointsArray path;bool valid=false;unsigned spell=0;bool repair=false;};
void TraceMemberRoute(State&,Player*,char const*,char const*,Point const* =nullptr,float=-1.0f);
unsigned pathCount=0;void ProbeFrame(){}
bool calculated=true,executable=true,complete=true;
Movement::PointsArray nativePath;
struct PathFinder {PathFinder(Player*,bool){}bool calculate(G3D::Vector3,G3D::Vector3,bool){return calculated;}
 bool IsPathExecutable(){return executable;}bool IsPathComplete(){return complete;}auto const& getPath(){return nativePath;}};
struct Logger {template<class... Args>void outString(char const*,Args...){}}sLog;
void TraceMemberRoute(State&,Player*,char const*,char const*,Point const*,float){}
// INSERT_PRODUCTION
unsigned checks=0;
void Check(bool ok){++checks;if(!ok){std::fprintf(stderr,"failed check %u\n",checks);std::abort();}}
void Reset(){pathCount=0;clockAt+=1000;ground=0;calculated=executable=complete=true;nativePath={{0,0,0},{20,0,0}};}
int main(){Player bot;State state;Goal goal;Point p;
 Reset();complete=false;nativePath.back()={8,0,0};p={20,0,0};Check(Route(&bot,p,state,10,goal,true));Check(std::fabs(p.x-8)<.001f);Check(goal.valid);
 Reset();complete=false;p={20,0,0};Check(!Route(&bot,p,state,30,goal));
 Reset();executable=false;p={20,0,0};Check(!Route(&bot,p,state,30,goal,true));
 Reset();calculated=false;p={20,0,0};Check(!Route(&bot,p,state,30,goal,true));
 Reset();p={20,0,0};state.hazards={{16,0,0,3}};Check(Route(&bot,p,state,10,goal,true));Check(std::fabs(p.x-10)<.001f);
 Reset();p={20,0,0};state.hazards={{5,0,0,2}};Check(!Route(&bot,p,state,10,goal,true));state.hazards.clear();
 Reset();ground=10;nativePath.back()={10,0,10};p={10,0,0};Check(Route(&bot,p,state,30,goal,true));Check(std::fabs(p.z-10)<.001f);
 Reset();ground=10;p={10,0,0};Check(!Route(&bot,p,state,30,goal));
 Reset();nativePath.back()={40,0,0};p={20,0,0};Check(!Route(&bot,p,state,50,goal));
 Reset();for(unsigned i=0;i<4;++i){p={20,0,0};Check(Route(&bot,p,state,10,goal,true));}p={20,0,0};Check(!Route(&bot,p,state,10,goal,true));Check(pathCount==4);
 // Failed native queries leave repair credits available for another member.
 state.repairsLeft=4;unsigned before=state.paths;
 for(unsigned i=0;i<4;++i){Reset();executable=false;p={20,0,0};Check(!Route(&bot,p,state,10,goal,true,true));}
 Check(state.paths==before+4 && state.repairsLeft==4);
 Reset();ground=INVALID_HEIGHT;p={20,0,0};Check(!Route(&bot,p,state,10,goal,true,true));
 Check(state.repairsLeft==4 && state.repairCandidates==0);
 Reset();p={20,0,0};Check(Route(&bot,p,state,10,goal,true,true));Check(goal.repair && state.repairsLeft==4);
 Check(state.repairCandidates==1);
 // Three more validated candidates reserve the rest of this solve, while a
 // fifth cannot overbook the four successful-repair credits.
 for(unsigned i=0;i<3;++i){Reset();p={20,0,0};Check(Route(&bot,p,state,10,goal,true,true));}
 Reset();p={20,0,0};Check(!Route(&bot,p,state,10,goal,true,true));Check(pathCount==0 && state.repairsLeft==4);
 // Route only marks a validated repair. Solve owns the eventual commit debit.
 state.repairsLeft=0;Reset();p={20,0,0};Check(!Route(&bot,p,state,10,goal,true,true));Check(pathCount==0);
 // The independent first query for a late landing is still allowed.
 Check(Route(&bot,p,state,10,goal,true));
 std::printf("PASS %u route checks: native executable prefix, actual endpoint, path budget, slope, unsafe segment rejection, future hazard ignored\n",checks);
}
