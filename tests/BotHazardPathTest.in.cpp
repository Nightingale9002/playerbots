#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <list>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
using uint8=unsigned char; using uint32=unsigned; using int32=int;
constexpr float M_PI_F=3.14159265358979323846f;
namespace MaNGOS {bool IsValidMapCoord(float x,float y){return std::isfinite(x)&&std::isfinite(y);}}
struct ObjectGuid {unsigned value=0; bool operator==(ObjectGuid b)const{return value==b.value;}};
namespace G3D {
struct Vector3 {
 float x=0,y=0,z=0;Vector3()=default;Vector3(float x,float y,float z):x(x),y(y),z(z){}
 Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}
 Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}
 Vector3 operator*(float f)const{return {x*f,y*f,z*f};}
 float dot(Vector3 other)const{return x*other.x+y*other.y+z*other.z;}
 float squaredLength()const{return x*x+y*y+z*z;}float length()const{return std::sqrt(squaredLength());}
}; }
using Point=G3D::Vector3;
namespace Movement {
using PointsArray=std::vector<Point>;
enum class PathOrigin {Navmesh};
struct MoveSplineInitArgs {
 PointsArray path;PathOrigin pathOrigin=PathOrigin::Navmesh;std::vector<int> pathPointIds;
 unsigned pathCycleSize=0,cyclicPathStart=1;
 struct {bool cyclic=false,enter_cycle=false;} flags;
}; }
struct Map {unsigned paths=0;bool route=true,complete=true,terrain=true,recoveryRoute=false;float snap=0;
 bool IsInLineOfSight(float,float,float,float,float,float,bool)const{return true;}};
struct Player;
struct WorldObject {ObjectGuid guid;ObjectGuid GetObjectGuid()const{return guid;}};
struct WorldTimer {inline static uint32 tick=100;static uint32 tickTime(){return tick;}};
struct Unit : WorldObject {virtual bool IsPlayer()const{return true;}
 virtual float GetPositionX()const{return 0;}virtual float GetPositionY()const{return 0;}virtual float GetPositionZ()const{return 0;}};
struct Spline {
 bool finalized=true;unsigned id=1;Point position;Movement::PointsArray path;
 bool Finalized()const{return finalized;}unsigned GetId()const{return id;}
 Point ComputePosition()const{return position;}
 int GetRawPathIndex()const{return 0;}Spline const& _Spline()const{return *this;}
 int last()const{return int(path.size())-1;}Point getPoint(int i)const{return path[i];}
 Point FinalDestination()const{return path.back();}
};
enum class MovementOwner {Ordinary,Escape,CastAvoidance,AuraSeparation,MeleeEscape,TrackedCone,BossMechanic};
struct MotionMaster {
 MovementOwner requested=MovementOwner::Ordinary,owned=MovementOwner::Ordinary;bool allowed=true;
 struct MovementScope {MotionMaster& m;MovementOwner old;MovementScope(MotionMaster& m,MovementOwner o):m(m),old(m.requested){m.requested=o;}~MovementScope(){m.requested=old;}};
 bool CanChangeMovement()const{return allowed;}bool OwnsBotMovement(MovementOwner o)const{return owned==o;}
 MovementOwner RequestedBotMovementOwner()const{return requested;}
 void StopOwnedBotMovement(MovementOwner o){if(owned==o)owned=MovementOwner::Ordinary;}
};
constexpr unsigned UNIT_STAT_CONFUSED=1,UNIT_STAT_FLEEING=2,UNIT_STAT_PROPELLED=4;
constexpr unsigned MOVE_RUN=1;
struct AI {bool movable=true;Unit source;bool CanMove()const{return movable;}Unit* GetUnit(ObjectGuid){return &source;}};
struct Player : Unit {
 Map map;AI ai;Spline spline;Spline* movespline=&spline;MotionMaster motion;unsigned mapId=565,instance=1;Point at;
 bool real=false;unsigned state=0;
 Unit* victim=nullptr;bool IsAlive()const{return true;}bool IsInWorld()const{return true;}Unit* GetVictim()const{return victim;}
 float GetPositionX()const{return at.x;}float GetPositionY()const{return at.y;}float GetPositionZ()const{return at.z;}
 Map* GetMap(){return &map;}AI* GetPlayerbotAI(){return &ai;}MotionMaster* GetMotionMaster(){return &motion;}
 unsigned GetMapId()const{return mapId;}unsigned GetInstanceId()const{return instance;}unsigned GetGUIDLow()const{return guid.value;}
 bool isRealPlayer()const{return real;}
 float GetSpeed(unsigned)const{return 7.0f;}
 bool hasUnitState(unsigned bits)const{return (state&bits)!=0;}void InterruptNonMeleeSpells(bool){}
};
namespace hazard {
enum class HazardKind {GroundAoe,CastAoe,FrontCone,SelfAuraAoe,ScriptPoint,IdleMobCircle,PlayerAura,EnemyBuffGround};
enum class WarningClock {None, ScriptForecast};
struct Hazard {float x=0,y=0,z=0,radius=0;bool dodge=true;HazardKind kind=HazardKind::GroundAoe;unsigned spell=0;ObjectGuid source;unsigned expiresAt=0;
 struct {WarningClock clock=WarningClock::None;} warning;};
unsigned geometryChecks=0;
bool Dodges(Player*,Hazard const& h){return h.dodge;}
float Reach(Hazard const& h){return h.radius;}
bool HazardBlocks(Player*,Hazard const& h,float x,float y,float){
 ++geometryChecks;
 // Explicit moving-hazard double: its future corridor crosses y=0, while
 // the current center remains ten yards away. Native spline geometry is
 // covered separately by ZuljinVortexMovementTest.
 if(h.kind==HazardKind::SelfAuraAoe&&h.spell==43120)
  return h.dodge&&std::hypot(x-std::clamp(x,0.0f,20.0f),y)<=h.radius;
 return h.dodge&&std::hypot(x-h.x,y-h.y)<=h.radius;
}
}
namespace partypos {
bool bossOwned=false;bool MechanicOwnsPosition(Player*){return bossOwned;}
bool TankWallAssigned(Player*){return false;}bool TacticalSpreadAssigned(Player*){return false;}
bool TerrainOK(Map* map,float,float,float,float&){return map->terrain;}
bool SafeFromHazards(Player*,float,float){return true;}
std::list<Unit*> ScanHostiles(Player*,float){return {};}
}
namespace castavoid {
struct Rule {unsigned spell;bool cover;};struct Threat {Unit* source;Rule rule;};
std::vector<Rule> Rules(unsigned){return {{42,true},{43,false}};}
bool SpellCovered(Player*,Threat const&,float,float y,float){return y>0;}
bool RemainingPathSafe(Player*,Movement::PointsArray const&,char const**){return true;}
}
struct PathFinder {
 struct Obstacle {Point center;float radius;};
 Player* bot;Movement::PointsArray path;PathFinder(Player* b,bool):bot(b){}
 bool calculate(Point start,Point end,bool){++bot->map.paths;end.x+=bot->map.snap;path={start,end};return bot->map.route;}
 bool CalculateAvoiding(Point start,Point end,std::vector<Obstacle> const& obstacles) {
  if(!calculate(start,end,false))return false;
  for(auto const& obstacle:obstacles){
   Point offset=start-obstacle.center,delta=end-start;offset.z=delta.z=0;
   float const len=delta.squaredLength(),heading=offset.dot(delta);
   if(len>0&&heading<0&&(offset+delta*std::clamp(-heading/len,0.f,1.f)).length()<obstacle.radius){
    float const y=obstacle.center.y+obstacle.radius+0.5f;
    path.insert(path.begin()+1,{{start.x,y,start.z},{end.x,y,end.z}});break;
   }
  }
  return true;
 }
 bool IsPathExecutable()const{return bot->map.route;}bool IsPathComplete()const{return bot->map.complete;}
 Movement::PointsArray const& getPath()const{return path;}
};
@HEADER@
namespace ai::nightbane {
Player* tank=nullptr;bool allowed=true,crossCharred=false;
Player* MainTank(Player*){return tank;}
bool MayCrossCharredEarth(Player*){return crossCharred;}
Movement::PointsArray navPoints{{0,10,0},{10,10,0},{20,10,0}};
Movement::PointsArray NavigationPoints(Player*){return navPoints;}
bool OrderEscapePoints(Player*,Movement::PointsArray&){return false;}
bool SnapDestination(Player*,Point const&,Point& out){out=navPoints[0];return true;}
bool RouteAllowed(Player*,Movement::PointsArray const&){return allowed;}
}
namespace ai::combatmovement {
struct Cache {
 unsigned pointRouteSpline=0,pointRouteMap=0,pointRouteInstance=0;
 float pointRouteX=0,pointRouteY=0,pointRouteZ=0;bool pointRouteBackpedal=false;uint8 pointRouteEnd=0;ObjectGuid pointRouteFace;
 botmove::HazardPathCache pointHazards,escapeHazards;
} cache;
Cache& StateOf(Player*){return cache;}
}
namespace ai::botmove {
using Point=G3D::Vector3;
struct WorldPosition {
 Point at;float getX()const{return at.x;}float getY()const{return at.y;}float getZ()const{return at.z;}
};
bool testRaidJump=false;
Point testLanding;
bool JumpTo(Player* bot,float,float,float,bool,
 std::function<bool(WorldPosition const&,std::vector<WorldPosition> const&)> const& admits) {
 if(!testRaidJump||!admits({testLanding},{}))return false;
 bot->at=testLanding;return true;
}
std::vector<hazard::Hazard> obstacles;
std::vector<hazard::Hazard> RouteHazards(Player*){return obstacles;}
struct PathOptions {
 std::function<bool(Movement::PointsArray const&)> admits;WorldObject* face=nullptr;char const** failure=nullptr;
 bool complete=true,backpedal=false,continueEscape=false,playerMovement=false;
};
unsigned launches=0;
unsigned stops=0;
bool completeLaunch=true;
void Stop(Player* bot){++stops;bot->spline.finalized=true;}
bool MoveAlongPath(Player* bot,Movement::PointsArray const& path,PathOptions const& options) {
 if(options.admits&&!options.admits(path))return false;
 Movement::MoveSplineInitArgs args;args.path=path;
 if(!PlanGroundRoute(*bot,args))return false;
 ++launches;completeLaunch=options.complete;bot->spline.path=args.path;bot->spline.position=bot->at;bot->spline.finalized=false;++bot->spline.id;
 bot->motion.owned=bot->motion.requested;return true;
}
@ROUTING@
}
namespace ai::botmove {
bool jumpEnabled=false;unsigned jumpChecks=0;
bool TryRecoveryJump(Player* bot,float,float,float,std::function<bool(Movement::PointsArray const&)> const& admits){
 ++jumpChecks;return jumpEnabled&&admits({bot->at,bot->at+Point{2,0,0}});
}
}
namespace ai {
namespace pullback {
struct Point {float x,y,z;};
bool MoveAllowed(Player* bot,float x,float y,float z,std::vector<Point>* checked){
 if(!bot->map.recoveryRoute)return false;
 *checked={{bot->at.x,bot->at.y,bot->at.z},{x,y,z}};return true;
}
}
namespace spread {
bool OwnsPosition(Player*){return false;}
struct Point {float x,y,z;};enum class RouteEnd {Exact,Advance};
bool Route(Player* bot,Point const& end,Movement::PointsArray& path,float&,float,char const**,RouteEnd,bool*) {
 PathFinder finder(bot,true);if(!finder.calculate(bot->at,{end.x,end.y,end.z},false))return false;path=finder.getPath();return true;
}
}
namespace shareddamage {
struct Choice {spread::Point slot;ObjectGuid source;};
bool GetChoice(Player*,Choice&){return false;}
bool Route(Player*,Unit*,spread::Point const&,Movement::PointsArray&,float&,std::list<Unit*> const&){return false;}
void TrackRoute(Player*,Movement::PointsArray const&){}
}
namespace encounterposition {
unsigned unstuck=0;
@UNSTUCK@
@POINT@
}
}
unsigned checks=0;
void Check(bool ok,char const* reason){++checks;if(!ok){std::fprintf(stderr,"FAIL %u %s\n",checks,reason);std::abort();}}
int main(){
 using namespace ai::botmove;
 Player bot;Movement::PointsArray path{{-10,0,0},{10,0,0}};
 Check(RouteAroundHazards(&bot,{},path),"clear route");Check(bot.map.paths==0,"no native query for accepted path");
 obstacles={{0,0,0,3}};
 Check(RouteAroundHazards(&bot,obstacles,path),"obstacle participates in route selection");
 Check(bot.map.paths==1,"a static obstacle takes one native query");
 Check(path.size()>2&&HazardPathSafe(&bot,obstacles,path,false),"continuous hazard uses safe native detour");
 {
  Movement::MoveSplineInitArgs launch;
  launch.path={{-10,0,0},{10,0,0}};
  unsigned const queries=bot.map.paths;
  {
   HazardRouteValidationScope validation(&bot);
   Check(!PlanGroundRoute(bot,launch)&&bot.map.paths==queries,"the core adds no probes to a checked route obstructed by a new hazard");
  }
  Check(PlanGroundRoute(bot,launch)&&bot.map.paths>queries,"ordinary launches may still calculate their own detour");
 }
 Check((path.back()-Point(10,0,0)).length()<.01f,"native destination retained");
 Check(!HazardPathSafe(&bot,obstacles,{{-10,0,0},{0,0,0}},false),"unsafe endpoint rejected");
 Check(!HazardPathSafe(&bot,obstacles,{{-10,0,0},{0,0,0},{10,0,0}},false),"continuous hazard blocks unsafe intermediate vertex");
 unsigned count=bot.map.paths;
 path={{0,0,0},{10,0,0}};
 Check(RouteAroundHazards(&bot,obstacles,path),"unsafe origin can return directly to a safe goal");Check(bot.map.paths==count,"unsafe origin never starts goal navigation");
 // Escape only checks the final destination, including native bends/re-entry
 // and an independent floor along the route. A safe origin still checks all legs.
 Movement::PointsArray bent{{0,0,0},{5,0,0},{0,0,0},{10,0,0}};
 Check(HazardPathSafe(&bot,obstacles,bent),"unsafe origin allows a native route that re-enters before reaching safety");
 auto another=obstacles;another.push_back({6,0,0,1});
 Check(HazardPathSafe(&bot,another,bent),"escape may cross another intermediate hazard to reach a safe endpoint");
 Check(!HazardPathSafe(&bot,another,{{0,0,0},{6,0,0}}),"escape still rejects an unsafe final destination");
 auto direct=bent;count=bot.map.paths;Check(RouteAroundHazards(&bot,another,direct)&&bot.map.paths==count,"escape route needs no hazard detour query");
 Check(!HazardPathSafe(&bot,another,{{-5,0,0},{10,0,0}}),"safe origin retains route checks");
 bot.at={0,0,0};
 Check(EscapeFromHazards(&bot,obstacles)==HazardEscape::Moving,"escape starts");
 Check(bot.spline.path.back().length()<5&&OutsideHazards(&bot,obstacles,bot.spline.path.back()),"escape ends just outside danger");
 count=bot.map.paths;unsigned spline=bot.spline.id;
 unsigned geometry=hazard::geometryChecks;
 for(unsigned i=0;i<50;++i)Check(EscapeFromHazards(&bot,obstacles)==HazardEscape::Moving,"continue accepted escape");
 Check(bot.map.paths==count&&bot.spline.id==spline,"escape does not recalculate or relaunch during movement");
 Check(hazard::geometryChecks==geometry,"unchanged escape skips geometry sampling");
 // A caller's melee constraint also applies to already cached movement.
 auto const allowed=[](Movement::PointsArray const& p){return p.back().x>1;};
 Check(EscapeFromHazards(&bot,obstacles,allowed)==HazardEscape::Moving,"bounded escape finds another native route");
 Check(bot.spline.path.back().x>1,"bounded escape does not reuse a forbidden cached endpoint");
 Check(EscapeFromHazards(&bot,obstacles,[](Movement::PointsArray const&){return false;})==HazardEscape::Blocked,"no legal melee escape reports blocked");
 Check(bot.motion.owned==MovementOwner::Ordinary,"forbidden cached route releases its owner");
 Check(EscapeFromHazards(&bot,obstacles)==HazardEscape::Moving,"ordinary escape remains available after bounded rejection");
 bot.at=bot.spline.path.back();bot.spline.finalized=true;bot.motion.owned=MovementOwner::Ordinary;
 Check(EscapeFromHazards(&bot,obstacles)==HazardEscape::NotNeeded,"separate escape completed");
 // A fire across a narrow floor must not send an escape to the nearer
 // disconnected side when the tank's side also has an executable exit.
 for(float direction:{-1.0f,1.0f})
 {
  bot.at={-direction*1.5f,0,0};bot.spline.finalized=true;bot.motion.owned=MovementOwner::Ordinary;
  Point const towards(direction*10,0,0);
  Check(EscapeFromHazards(&bot,obstacles,{}, {false,0,&towards})==HazardEscape::Moving,"tank-side escape starts");
  Check(bot.spline.path.back().x*direction>0,"tank side outranks nearest opposite exit");
  Check(OutsideHazards(&bot,obstacles,bot.spline.path.back()),"tank-side actual endpoint is safe");
 }
 bot.at={1.5f,0,0};bot.spline.finalized=true;bot.motion.owned=MovementOwner::Ordinary;
 Point const blockedAnchor(-10,0,0);
 Check(EscapeFromHazards(&bot,obstacles,[](Movement::PointsArray const& p){return p.back().x>0;}, {false,0,&blockedAnchor})==HazardEscape::Moving,"no reachable tank-side exit still escapes fire");
 Check(bot.spline.path.back().x>0,"unreachable preferred side does not lock escape");
 // Drive the actual common point controller from the initial dangerous point.
 bot.at={0,0,0};bot.map.paths=0;launches=0;ai::combatmovement::cache={};char const* failure=nullptr;
 ai::spread::Point goal{30,0,0};
 Check(ai::encounterposition::MoveToPoint(&bot,goal,{},nullptr,1,false,&failure),"point request first escapes");
 Check((bot.spline.path.back()-Point(30,0,0)).length()<.01f,"point request uses its safe destination directly from a hazard");
 count=bot.map.paths;spline=bot.spline.id;
 for(unsigned i=0;i<50;++i)Check(ai::encounterposition::MoveToPoint(&bot,goal,{},nullptr,1,false,&failure),"point waits for active escape");
 Check(bot.map.paths==count&&bot.spline.id==spline,"original point is not replanned during escape");
 bot.at=bot.spline.path.back();bot.spline.finalized=true;bot.motion.owned=MovementOwner::Ordinary;
 Check(ai::encounterposition::MoveToPoint(&bot,goal,{},nullptr,1,false,&failure),"plan original goal after escape");
 Check((bot.spline.path.back()-Point(30,0,0)).length()<.01f,"original destination reached by plan");
 count=bot.map.paths;spline=bot.spline.id;
 geometry=hazard::geometryChecks;
 for(unsigned i=0;i<50;++i)Check(ai::encounterposition::MoveToPoint(&bot,goal,{},nullptr,1,false,&failure),"continue planned goal");
 Check(bot.map.paths==count&&bot.spline.id==spline,"normal movement queries and spline remain unchanged");
 Check(hazard::geometryChecks==geometry,"unchanged goal skips geometry sampling");
 Check(std::string(failure)=="continuing","cached route continuation reported");
 goal={35,0,0};Check(ai::encounterposition::MoveToPoint(&bot,goal,{}),"changed goal plans again");
 Check(bot.map.paths>count&&bot.spline.id!=spline,"goal change replaces previous plan");
 count=bot.map.paths;bot.spline.finalized=true;bot.at=bot.spline.path.back();
 goal={40,0,0};Check(ai::encounterposition::MoveToPoint(&bot,goal,{}),"arrival permits next route");
 Check(bot.map.paths>count,"arrival ends plan reuse");
 count=bot.map.paths;spline=bot.spline.id;
 obstacles.push_back({38,0,0,1});
 Check(ai::encounterposition::MoveToPoint(&bot,goal,{}),"new obstacle replans remaining route");
 Check(bot.map.paths>count&&bot.spline.id!=spline&&HazardPathSafe(&bot,obstacles,bot.spline.path,false),"new continuous hazard replans accepted spline");
 count=bot.map.paths;spline=bot.spline.id;
 for(unsigned i=0;i<10;++i)Check(ai::encounterposition::MoveToPoint(&bot,goal,{}),"continue replacement route");
 Check(bot.map.paths==count&&bot.spline.id==spline,"replacement route is reused");
 ++bot.spline.id;
 Check(ai::encounterposition::MoveToPoint(&bot,goal,{}),"interrupted movement plans again");
 Check(bot.map.paths>count,"spline replacement invalidates cached plan");
 obstacles.push_back({40,0,0,1});unsigned stopped=stops;
 Check(!ai::encounterposition::MoveToPoint(&bot,goal,{}),"new obstacle can make destination unreachable");
 Check(stops==stopped+1&&bot.spline.finalized,"invalid old route stops even when replanning fails");
 obstacles.clear();Movement::MoveSplineInitArgs args;args.path={{0,0,0},{1,0,0}};args.flags.cyclic=true;args.pathCycleSize=2;
 Check(PlanGroundRoute(bot,args)&&args.flags.cyclic&&args.pathCycleSize==2,"unchanged route preserves native cyclic metadata");
 obstacles={{0,0,0,3}};path={{-10,0,0},{10,0,0}};bot.map.complete=false;
 Check(!RouteAroundHazards(&bot,obstacles,path),"incomplete native detour is rejected");bot.map.complete=true;bot.map.snap=5;
 Check(!RouteAroundHazards(&bot,obstacles,path),"detour with wrong actual endpoint is rejected");bot.map.snap=0;
 hazard::Hazard warning{0,0,0,2};warning.kind=hazard::HazardKind::ScriptPoint;
 hazard::Hazard sideFire{0,7,0,2};
 bot.map.route=false;count=bot.map.paths;
 Check(!RouteAroundHazards(&bot,{sideFire,warning},path),"sealed native route stays blocked with a script hazard present");
 Check(bot.map.paths==count+1,"sealed native route does not restart the waypoint search");bot.map.route=true;
 auto mixedPath=path;count=bot.map.paths;
 Check(RouteAroundHazards(&bot,{sideFire,warning},mixedPath)&&HazardPathSafe(&bot,{sideFire,warning},mixedPath),
   "waypoints still avoid a script hazard when the ground connection is open");
 Check(bot.map.paths>count+1,"mixed-hazard detour checks its native legs");
 unsigned budget=0;
 Check(!RouteAroundHazards(&bot,obstacles,path,false,[&](Point const&,Point const&,Movement::PointsArray&){++budget;return false;}),"failed native detour query rejects crossing");
 Check(budget>0,"continuous hazard uses existing native detour query");
 hazard::Hazard cast{0,0,0,3};cast.kind=hazard::HazardKind::CastAoe;cast.spell=42;
 Check(OutsideHazards(&bot,{cast},{0,1,0}),"existing LOS cover is safe inside cast radius");
 Check(!OutsideHazards(&bot,{cast},{0,-1,0}),"exposed cast radius remains blocked");
 cast.spell=43;Check(!OutsideHazards(&bot,{cast},{0,1,0}),"non-cover spell cannot use LOS exemption");
 obstacles={cast};args.path={{0,0,0},{5,0,0}};
 for(auto owner:{MovementOwner::CastAvoidance,MovementOwner::AuraSeparation,MovementOwner::MeleeEscape,MovementOwner::TrackedCone}) {
  MotionMaster::MovementScope request(bot.motion,owner);
  Check(PlanGroundRoute(bot,args),"existing escape controller retains unsafe-origin admission");
 }
 Check(PlanGroundRoute(bot,args),"ordinary request may leave a hazard for a safe endpoint");
 for(auto kind:{hazard::HazardKind::CastAoe,hazard::HazardKind::PlayerAura,hazard::HazardKind::FrontCone,hazard::HazardKind::EnemyBuffGround}) {
  hazard::Hazard zone{0,0,0,3};zone.kind=kind;
  Check(HazardPathSafe(&bot,{zone},{{-8,0,0},{8,0,0}}),"position-only hazard does not constrain transit");
  Check(!HazardPathSafe(&bot,{zone},{{-8,0,0},{0,0,0}}),"position-only hazard still rejects unsafe destination");
 }
 for(auto kind:{hazard::HazardKind::GroundAoe,hazard::HazardKind::SelfAuraAoe,hazard::HazardKind::ScriptPoint,hazard::HazardKind::IdleMobCircle}) {
  hazard::Hazard zone{0,0,0,3};zone.kind=kind;
  Check(!HazardPathSafe(&bot,{zone},{{-8,0,0},{8,0,0}}),"continuous or aggro hazard checks route");
  Check(HazardPathSafe(&bot,{zone},{{1,0,0},{0,1,0},{8,1,0}},false),"unsafe origin may leave without monotonic distance lock");
  Check(HazardPathSafe(&bot,{zone},{{0,0,0},{8,0,0},{0,0,0},{8,0,0}}),"unsafe-origin escape checks its safe endpoint only");
 }

 Check(ai::encounterposition::unstuck==0,"successful obstacle planning did not change failed-nav escape fallback");
 {
  hazard::Hazard vortex{0,10,0,2};vortex.kind=hazard::HazardKind::SelfAuraAoe;vortex.spell=43120;
  Check(!HazardPathSafe(&bot,{vortex},{{8,-5,0},{8,5,0}},false),
   "moving vortex corridor blocks crossing");
  Check(HazardPathSafe(&bot,{vortex},{{8,-5,0},{18,-5,0}},false),
   "moving vortex corridor retains clear parallel route");
  bot.spline.finalized=true;bot.at={0,0,0};bot.map.route=false;
  unsigned before=bot.map.paths;
  Check(EscapeFromHazards(&bot,{{0,0,0,2},{1,0,0,2},{0,1,0,2},{-1,0,0,2}})==HazardEscape::Blocked,
   "blocked multi-hazard escape returns without a ring search");
  Check(bot.map.paths-before<=64,"four hazards make at most 64 native escape queries");
  auto local=LocalHazardWaypoints(&bot,{{0,0,0,2}});
  Check(local.size()==32,"local search checks sixteen directions at two speed-based steps");
  for(auto const& point:local)Check((point-bot.at).length()<=7.01f,"local candidate lies within one second of run speed");
  auto& cached=ai::combatmovement::StateOf(&bot).escapeHazards;
  cached.searchCursor=0;before=bot.map.paths;
  Check(EscapeFromHazards(&bot,{{0,0,0,2}},{},{true,4})==HazardEscape::Blocked,
   "local search rejects blocked navigation without graph fallback");
  Check(bot.map.paths-before==4&&cached.searchCursor==4,"local search honors four-query budget");
  before=bot.map.paths;
  Check(EscapeFromHazards(&bot,{{0,0,0,2}},{},{true,4})==HazardEscape::Blocked,
   "blocked local search continues next tick");
  Check(bot.map.paths-before==4&&cached.searchCursor==8,"next tick advances to untried candidates");
  bot.map.route=true;
  bot.spline.finalized=true;before=bot.map.paths;
  {
   ai::movementplanning::Frame deferred(false);
   Check(EscapeFromHazards(&bot,{{0,0,0,2}},{},{true,4})==HazardEscape::Deferred,
    "off-frame escape waits rather than claiming navigation failure");
   Check(bot.map.paths==before,"off-frame escape makes no native path query");
  }
  Check(EscapeFromHazards(&bot,{{0,0,0,2}},{},{true,4})==HazardEscape::Moving,
   "next planning frame can launch the deferred escape");
  before=bot.map.paths;unsigned const running=bot.spline.id;
  {
   ai::movementplanning::Frame deferred(false);
   Check(EscapeFromHazards(&bot,{{0,0,0,2}},{},{true,4})==HazardEscape::Moving,
    "safe issued escape continues between planning frames");
   Check(bot.map.paths==before&&bot.spline.id==running,"deferred frame preserves accepted escape spline");
  }
 }
 {
  HazardEscapeBudget raid;
  std::set<unsigned> served;
  for(uint32 tick=100;tick<350;tick+=50)
  {
   unsigned grants=0;
   for(unsigned guid=1;guid<=25;++guid)
    if(raid.Take(guid,tick)){
     ++grants;served.insert(guid);
     Check(!raid.Take(guid,tick),"an actor uses at most one probe in a window");
    }
   Check(grants==6,"one raid spends at most six probes per 50 ms");
  }
  Check(served.size()==25,"fixed actor update order still serves the entire raid");
  HazardEscapeBudget pending;
  for(unsigned guid=1;guid<=6;++guid)Check(pending.Take(guid,100),"initial probes granted");
  for(unsigned guid=7;guid<=12;++guid)Check(!pending.Take(guid,100),"remaining actors are queued");
  Check(!pending.Take(13,150),"absent early actors keep their turn briefly");
  Check(pending.Take(13,600),"absent actors release their turn after expiry");
 }
 {
  Player runner;runner.guid.value=42;runner.map.complete=false;
  HazardEscapeBudget raid;
  obstacles.clear();
  std::vector<hazard::Hazard> const fire{{0,0,0,2}};
  auto& cached=ai::combatmovement::StateOf(&runner).escapeHazards;
  cached.searchCursor=0;
  WorldTimer::tick=100;
  ai::movementplanning::Frame deferred(false);
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Moving,
   "raid escape can run off the ordinary planning frame and use a safe native prefix");
  Check(!completeLaunch && runner.map.paths==1,"native prefix keeps its incomplete spline flag");
  runner.spline.finalized=true;runner.map.route=false;runner.at={0,0,0};
  WorldTimer::tick+=50;
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Deferred && cached.searchCursor==1,
   "failed raid probe advances one candidate and defers the rest");
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Deferred && runner.map.paths==2,
   "a second request in the same frame does not recalculate");
  WorldTimer::tick+=50;
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Deferred && cached.searchCursor==2,
   "the next frame resumes at the next candidate");
  testRaidJump=true;testLanding={0,0,0};WorldTimer::tick+=50;
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Deferred,"the jump must land outside the hazard");
  cached.searchCursor=2;testLanding={5,0,0};WorldTimer::tick+=50;
  Check(EscapeFromHazards(&runner,fire,raid)==HazardEscape::Moving,"native jump can escape after repeated ground failures");
  testRaidJump=false;
 }
 {
  bot.mapId=568;hazard::Hazard bomb{0,0,0,3};bomb.spell=42630;obstacles={bomb};args.path={{-8,0,0},{8,0,0}};
  MotionMaster::MovementScope request(bot.motion,MovementOwner::BossMechanic);
  auto const straight=args.path;
  Check(PlanGroundRoute(bot,args)&&args.path.size()==straight.size(),"Janalai grid route may cross un-exploded bombs");
  obstacles[0].spell=43114;args.path={{0,0,0},{8,0,0}};
  Check(PlanGroundRoute(bot,args),"non-bomb hazard along the route does not veto a safe endpoint");
  bot.mapId=565;obstacles[0].spell=42630;
  Check(PlanGroundRoute(bot,args),"safe endpoint rule applies on every map");
  args.path={{8,0,0},{0,0,0}};Check(!PlanGroundRoute(bot,args),"hazardous endpoint remains blocked on every map");
 }
 // Every Nightbane route may cross Charred Earth; endpoint and all
 // other damaging-route checks remain active, including overlapping floors.
 {
  hazard::Hazard fire{0,0,0,2};fire.spell=30129;
  Movement::PointsArray crossing{{-6,0,0},{6,0,0}};
  Check(!HazardPathSafe(&bot,{fire},crossing),"outside Nightbane Charred Earth keeps route avoidance");
  ai::nightbane::crossCharred=true;
  Check(HazardPathSafe(&bot,{fire},crossing),"Nightbane permits crossing Charred Earth to a clear endpoint");
  Check(HazardRouteSafe(&bot,{fire},crossing),"standalone route check admits the LOS recovery crossing");
  Check(!HazardRouteSafe(&bot,{fire},{{-6,0,0},{0,0,0}}),"standalone route check also rejects a burning endpoint");
  Check(!HazardPathSafe(&bot,{fire},{{-6,0,0},{0,0,0}}),"Nightbane may not stop on Charred Earth");
  auto other=fire;other.spell=999;
  Check(!HazardPathSafe(&bot,{other},crossing),"LOS exception does not cross another ground spell");
  Check(!HazardPathSafe(&bot,{fire,other},crossing),"overlapping continuous damage still blocks a Charred Earth crossing");
  other.kind=hazard::HazardKind::SelfAuraAoe;
  Check(!HazardPathSafe(&bot,{fire,other},crossing),"LOS exception retains whirlwind route avoidance");
  other.kind=hazard::HazardKind::IdleMobCircle;
  Check(!HazardPathSafe(&bot,{fire,other},crossing),"LOS exception retains aggro route avoidance");
  ai::nightbane::allowed=false;
  Check(!HazardPathSafe(&bot,{fire},crossing),"LOS crossing still requires ordinary endpoint admission");
  ai::nightbane::allowed=true;ai::nightbane::crossCharred=false;
  Check(!HazardPathSafe(&bot,{fire},crossing),"outside Nightbane reinstates Charred Earth route avoidance");
 }
 bot.spline.finalized=false;obstacles={{0,0,0,3}};HazardPathCache cached;cached.Remember(&bot,obstacles);
 Check(cached.Unchanged(&bot,obstacles),"stable obstacle snapshot reused");
 obstacles[0].x=1;Check(!cached.Unchanged(&bot,obstacles),"moving hazard invalidates snapshot");obstacles[0].x=0;
 obstacles[0].radius=4;Check(!cached.Unchanged(&bot,obstacles),"radius change invalidates snapshot");obstacles[0].radius=3;
 obstacles[0].dodge=false;Check(!cached.Unchanged(&bot,obstacles),"role exemption updates active obstacles");
 cached.Remember(&bot,obstacles);obstacles[0].x=5;
 Check(cached.Unchanged(&bot,obstacles),"irrelevant hazard movement does not cause route work");
 obstacles[0].dodge=true;Check(!cached.Unchanged(&bot,obstacles),"newly active role constraint invalidates snapshot");
 cached.Remember(&bot,obstacles);obstacles[0].expiresAt=unsigned(time(nullptr)-1);
 Check(!cached.Unchanged(&bot,obstacles),"expiration invalidates prior active obstacle");cached.Remember(&bot,obstacles);
 Check(cached.Unchanged(&bot,obstacles),"expired obstacle needs no repeated route work");
 obstacles[0].expiresAt=0;obstacles[0].kind=hazard::HazardKind::FrontCone;cached.Remember(&bot,obstacles);
 Check(!cached.Unchanged(&bot,obstacles),"live facing geometry retains validation");
 obstacles[0].kind=hazard::HazardKind::GroundAoe;cached.Remember(&bot,obstacles);++bot.instance;
 Check(!cached.Unchanged(&bot,obstacles),"instance change invalidates obstacle cache");--bot.instance;
 ++bot.spline.id;Check(!cached.Unchanged(&bot,obstacles),"new native spline requires fresh admission");
 ai::nightbane::tank=&bot;cached.Remember(&bot,obstacles);
 Check(!cached.Unchanged(&bot,obstacles),"Nightbane live tank coverage cannot reuse a geometry snapshot");
 ai::nightbane::allowed=false;
 Check(!HazardPathSafe(&bot,{},{{0,0,0},{1,0,0}},false),"Nightbane coverage applies even without ground hazards");
 ai::nightbane::allowed=true;ai::nightbane::tank=nullptr;
 Player recovery;recovery.at={-10,0,0};
 recovery.map.route=false;recovery.map.recoveryRoute=true;obstacles.clear();
 auto deny=[](Movement::PointsArray const&){return false;};
 auto allow=[](Movement::PointsArray const&){return true;};
 ai::botmove::jumpEnabled=true;unsigned const launched=launches;
 Check(!ai::encounterposition::MoveToPoint(&recovery,{0,0,0},deny),"failed normal route cannot bypass admission through recovery jump or step");
 Check(ai::botmove::jumpChecks==1&&launches==launched&&recovery.spline.Finalized(),"rejected recovery launches no spline");
 Check(ai::encounterposition::MoveToPoint(&recovery,{0,0,0},allow)&&ai::botmove::jumpChecks==2,"admitted recovery jump works without a victim");
 partypos::bossOwned=true;recovery.spline.finalized=true;
 Check(!ai::encounterposition::UnstuckStep(&recovery,{0,0,0},nullptr,allow),"boss strategy blocks shared jump and step recovery");
 Check(!ai::encounterposition::MoveToPoint(&recovery,{0,0,0},allow),"failed boss route remains owned, without fallback");
 partypos::bossOwned=false;ai::botmove::jumpEnabled=false;
 Check(ai::encounterposition::UnstuckStep(&recovery,{0,0,0},nullptr,allow),"admitted native recovery step remains available");
 Check(launches==launched+1,"recovery step executes the checked native path");
 obstacles.clear();ai::nightbane::tank=&bot;args.path={{-10,0,0},{9,9,0}};
 Check(PlanGroundRoute(bot,args)&&args.path.back().y==10&&args.path.back().x==0,"encounter native movement snaps destination to frozen grid and uses native route");
 auto nodes=LocalHazardWaypoints(&bot,{});Check(nodes.size()==3,"hazard escape samples the same frozen grid");
 ai::nightbane::tank=nullptr;
 std::printf("PASS %u shared obstacle/escape/continuation checks; native navigation and game objects are doubles\n",checks);
}
