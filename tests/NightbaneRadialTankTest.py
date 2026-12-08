from pathlib import Path
import sys,subprocess,json,hashlib
import argparse
parser=argparse.ArgumentParser()
parser.add_argument('--output-dir',type=Path)
args=parser.parse_args()
b=args.output_dir or Path(__file__).resolve().parent/'_radial_tmp'
b.mkdir(parents=True,exist_ok=True)
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tests'))
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture
s=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
code=r'''
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <map>
#include <mutex>
#include <utility>
#include <algorithm>
#include <cassert>
#include <vector>
#include <functional>
#include <list>
#include <set>
#include <memory>
using uint32=unsigned;using uint64=uint64_t;
constexpr float M_PI_F=3.14159265359f, TerraceX=-11126, TerraceY=-1923.7f,LocalRadius=36,InnerRadius=20,OuterRadius=50;
constexpr unsigned SPELL_AURA_MOD_FEAR=1;
namespace G3D {struct Vector3{float x=0,y=0,z=91;Vector3()=default;Vector3(float x,float y,float z):x(x),y(y),z(z){}Vector3 operator+(Vector3 p)const{return {x+p.x,y+p.y,z+p.z};}Vector3 operator-(Vector3 p)const{return {x-p.x,y-p.y,z-p.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct ObjectGuid{unsigned id=0;bool operator==(ObjectGuid o)const{return id==o.id;}bool operator!=(ObjectGuid o)const{return id!=o.id;}};
struct Map{bool usable=true;float innerWall=0,outerWall=100;unsigned hitCalls=0;
bool IsInLineOfSight(float,float,float,float,float,float,bool)const{return usable;}
bool GetHitPosition(float sx,float sy,float,float& x,float& y,float&,float margin){
 ++hitCalls;float r=std::hypot(x-TerraceX,y-TerraceY);
 if(r>=innerWall&&r<=outerWall)return false;
 float a=std::atan2(sy-TerraceY,sx-TerraceX),clipped=r>outerWall?outerWall+margin:innerWall-margin;
 x=TerraceX+clipped*std::cos(a);y=TerraceY+clipped*std::sin(a);return true;
}};
struct Group{unsigned GetId()const{return 1;}};
struct PlayerbotAI;
struct Player{PlayerbotAI* GetPlayerbotAI();unsigned GetMapId()const{return 532;}G3D::Vector3 pos;Map* map;Group* group;bool fear=false,combat=true,healer=false;std::set<unsigned> hidden;unsigned id=1,instance=1;float GetPositionX()const{return pos.x;}float GetPositionY()const{return pos.y;}float GetPositionZ()const{return pos.z;}Map* GetMap()const{return map;}Group* GetGroup()const{return group;}unsigned GetInstanceId()const{return instance;}unsigned GetGUIDLow()const{return id;}ObjectGuid GetObjectGuid()const{return {id};}bool IsInCombat()const{return combat;}bool IsWithinLOSInMap(Player const* p,bool)const{return !hidden.count(p->id);}bool HasAuraType(unsigned)const{return fear;}};
using Unit=Player;
constexpr unsigned UNIT_STAT_CONFUSED=1,UNIT_STAT_FLEEING=2,UNIT_STAT_PROPELLED=4;
namespace WorldTimer{unsigned getMSTime(){return 10000;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log{void outError(char const*,...) {}}sLog;
std::function<bool(float,float)> safeFloor=[](float,float){return true;};
std::function<float(float,float)> floorHeight=[](float,float){return 91;};
std::function<bool(float,float)> navAllowed=[](float,float){return true;};
namespace hazard {
enum class HazardKind{GroundAoe,SelfAuraAoe};constexpr unsigned KindBit(HazardKind){return 1;}
struct Hazard{unsigned spell=30129;float x=0,y=0,radius=2;HazardKind kind=HazardKind::GroundAoe;};std::list<Hazard> zones;
void BuildHazards(Player*,std::list<Hazard>& out,unsigned){out=zones;}
bool HazardBlocks(Player*,Hazard const& h,float x,float y,float){return std::hypot(x-h.x,y-h.y)<=h.radius;}
}
struct WorldPosition{unsigned map=532;unsigned getMapId()const{return map;}};
struct HazardPosition{WorldPosition first;hazard::Hazard info;};
template<class T>struct Value{T Get(){T result;for(auto const& h:hazard::zones)result.push_back({{},h});return result;}};
struct AiObjectContext{Value<std::list<HazardPosition>> value;template<class T>Value<T>* GetValue(char const*){return &value;}};
struct PlayerbotAI{AiObjectContext context;AiObjectContext* GetAiObjectContext(){return &context;}static bool IsHeal(Player* p){return p->healer;}};
PlayerbotAI* Player::GetPlayerbotAI(){static PlayerbotAI ai;return &ai;}
namespace hazard{bool SafeFromStoredHazards(Player*,float,float,bool applyEncounterPolicy=true);}
namespace partypos{unsigned terrainCalls=0,navCalls=0;bool TerrainOK(Map* m,float,float x,float y,float& z){++terrainCalls;z=floorHeight(x,y);return m->usable;}bool PathLooksWalkable(Map* m,float,float,float,float x,float y,float,bool=false){++navCalls;return m->usable&&navAllowed(x,y);}bool SafeFromHazards(Player* p,float x,float y){return hazard::SafeFromStoredHazards(p,x,y);}}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight{Player* main;Player*boss;uint64 generation=1;float groundX=-11142.7f,groundY=-1891.19f;Phase phase=Phase::Ground;std::vector<Player*> members;Player* adds=nullptr;};
Fight* currentFight=nullptr;Fight Find(Player*){return currentFight?*currentFight:Fight{};}
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
bool boneRainFinished=true;bool BonesFinished(Fight const& f){return f.phase==Phase::Air&&boneRainFinished;}
'''
code=code.replace('bool HasAuraType(unsigned)', 'bool IsPlayer()const{return true;}bool isRealPlayer()const{return false;}bool hasUnitState(unsigned)const{return false;}bool HasAuraType(unsigned)')
code+='\nbool GridPointNear(Player*,Fight const&,G3D::Vector3 p,G3D::Vector3& out,bool=false){out=p+G3D::Vector3(1,1,0);return true;}\n'
code+=s[s.index('struct GroundLayout'):s.index('bool GroundPoints(')]
code+=movement_options_fixture(root)+extract(s,'struct Geometry')
for marker in ('bool GroundPoints(', 'bool GroundPlan(', 'bool SoaksCharredEarth(', 'bool MayCrossCharredEarth('):code+='\n'+extract(s,marker)
code+=r'''
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct TerraceGrid {std::map<std::pair<int,int>,G3D::Vector3> points;};
std::shared_ptr<TerraceGrid const> FrozenGrid(Player*,Fight const&){static auto cached=std::make_shared<TerraceGrid>();return cached;}
bool GroundMelee(Player*,Fight const&){return false;}
std::shared_ptr<std::vector<G3D::Vector3> const> MeleePoints(Player*,Fight const&){return std::make_shared<std::vector<G3D::Vector3>>();}
'''
for marker in ('bool ReleasedAirTank(', 'Movement::PointsArray NavigationPoints(', 'bool SnapDestination('):code+='\n'+extract(s,marker)
shared=(root/'playerbot/strategy/values/HazardsValue.cpp').read_text()
code+='\nnamespace nightbane{bool SoaksCharredEarth(Player* p){return ::SoaksCharredEarth(p);}}\nnamespace hazard{\n'+extract(shared,'bool SafeFromStoredHazards(')+'\n}\n'
code+=r'''
namespace Movement {
enum class PathOrigin {Navmesh};
struct MoveSplineInitArgs {
 PointsArray path;PathOrigin pathOrigin=PathOrigin::Navmesh;std::vector<unsigned> pathPointIds;
 unsigned pathCycleSize=0,cyclicPathStart=1;struct {bool cyclic=false,enter_cycle=false;} flags;
};
}
namespace nightbane {
Player* MainTank(Player* p){return Find(p).main;}
bool SnapDestination(Player* p,G3D::Vector3 const& requested,G3D::Vector3& destination){return ::SnapDestination(p,requested,destination);}
}
namespace hazard {
unsigned nativeLegs=0,finalAdmissions=0;bool routeSafe=true;
bool NativeHazardLeg(Player*,G3D::Vector3 start,G3D::Vector3,Movement::PointsArray& path){
 // Controlled replay of the observed late-projection failure: a second native
 // query may return a vertical-only leg at the original XY.
 ++nativeLegs;path={start,start+G3D::Vector3(0,0,-.319f)};return true;
}
std::vector<Hazard> RouteHazards(Player*){return {};}
bool HazardPathSafe(Player*,std::vector<Hazard> const&,Movement::PointsArray const&){++finalAdmissions;return routeSafe;}
bool RouteAroundHazards(Player*,std::vector<Hazard> const&,Movement::PointsArray&){return false;}
using Point=G3D::Vector3;
'''+extract(shared,'bool PlanGroundRoute(')+'\n}\n'
code+=r'''
float error(G3D::Vector3 a,G3D::Vector3 b){return std::hypot(a.x-b.x,a.y-b.y);}
int main(){Map map;Group group;Player tank{{-11145.6f,-1885.4f,91},&map,&group},boss{{-11142.7f,-1891.19f,91},&map,&group},heal{{-11135,-1882,91},&map,&group};boss.id=2;heal.id=3;
Fight f{&tank,&boss};f.members={&tank,&heal};GroundLayout initial,moved,stable,recovered;
assert(GroundPlan(&tank,f,initial));
// The boss need not occupy the virtual grid centre. The tank is exactly five
// yards from the actual boss on the current radial axis in both directions.
assert(error(initial.center,boss.pos)>1);
for(auto seat:initial.seats)assert(std::fabs(error(seat,boss.pos)-Geometry::TankSeatRadius)<.002f);
static_assert(Geometry::SeatDeadZone==1.0f);
auto prior=initial;boss.pos.y+=.25f;
assert(GroundPlan(&tank,f,initial));assert(std::fabs(initial.anchorY-boss.pos.y)<.001f);
assert(error(initial.seats[initial.side],prior.seats[prior.side])>.1f);
for(auto seat:initial.seats)assert(std::fabs(error(seat,boss.pos)-Geometry::TankSeatRadius)<.002f);
prior=initial;boss.pos.x-=.25f;
assert(GroundPlan(&heal,f,initial));assert(std::fabs(initial.anchorX-boss.pos.x)<.001f);
assert(error(initial.seats[initial.side],prior.seats[prior.side])>.1f);
for(auto seat:initial.seats)assert(std::fabs(error(seat,boss.pos)-Geometry::TankSeatRadius)<.002f);
currentFight=&f;G3D::Vector3 snapped;
auto nav=NavigationPoints(&tank);assert(nav.size()==2);
for(auto seat:initial.seats){assert(SnapDestination(&tank,seat,snapped));assert(error(snapped,seat)<.001f);}
// Launch must retain an already admitted native endpoint in the selected
// tank's arrival tolerance, including ordinary navmesh height projection.
auto selected=initial.seats[initial.side];
auto nativeEnd=selected+G3D::Vector3(.4f,0,-.319f);
Movement::MoveSplineInitArgs args;args.path={tank.pos,nativeEnd};
assert(hazard::PlanGroundRoute(tank,args));
assert((args.path.back()-nativeEnd).squaredLength()<.00001f);
assert(error(args.path.back(),tank.pos)>.2f);
assert(hazard::nativeLegs==0&&hazard::finalAdmissions==1);
assert(SnapDestination(&tank,nativeEnd,snapped));assert((snapped-nativeEnd).squaredLength()<.00001f);
auto boundaryEnd=selected+G3D::Vector3(1.0f,0,-.319f);
assert(SnapDestination(&tank,boundaryEnd,snapped));assert((snapped-boundaryEnd).squaredLength()<.00001f);
auto outsideEnd=selected+G3D::Vector3(1.01f,0,-.319f);
assert(SnapDestination(&tank,outsideEnd,snapped));assert(error(snapped,outsideEnd)>.2f);
// Retaining the endpoint never skips the common hazard admission at launch.
hazard::routeSafe=false;args.path={tank.pos,nativeEnd};
assert(!hazard::PlanGroundRoute(tank,args));assert(hazard::finalAdmissions==2);
hazard::routeSafe=true;
auto far=selected+G3D::Vector3(3,0,0);
assert(SnapDestination(&tank,far,snapped));assert(error(snapped,far)>.5f);
f.phase=Phase::Air;assert(SnapDestination(&tank,nativeEnd,snapped));assert(error(snapped,nativeEnd)<.001f);
// Released air tanks retain chase endpoints without bypassing hazard admission.
auto admissionsBefore=hazard::finalAdmissions;hazard::routeSafe=false;args.path={tank.pos,nativeEnd};
assert(!hazard::PlanGroundRoute(tank,args));assert(hazard::finalAdmissions==admissionsBefore+1);
assert(hazard::nativeLegs==0);hazard::routeSafe=true;
boneRainFinished=false;assert(SnapDestination(&tank,nativeEnd,snapped));assert(error(snapped,nativeEnd)>1);
boneRainFinished=true;
f.phase=Phase::Ground;
assert(NavigationPoints(&heal).empty());
currentFight=nullptr;
// A displacement without fear must immediately select the new wall section.
boss.pos={TerraceX-38,TerraceY,91};assert(GroundPlan(&heal,f,moved));assert(error(moved.center,boss.pos)<.01f);assert(error(moved.center,initial.center)>18);
for(auto const& seat:moved.seats){assert(error(seat,moved.center)>4.99f);assert(error(seat,boss.pos)<36);}
// Player/fear changes and repeated queries do not move seats while boss stands.
auto terrainBefore=partypos::terrainCalls,navBefore=partypos::navCalls,hitBefore=map.hitCalls;
heal.pos={0,0,0};tank.pos.y+=8;tank.fear=true;assert(GroundPlan(&tank,f,stable));assert(error(stable.center,moved.center)<.01f);
tank.fear=false;for(int n=0;n<50;++n){assert(GroundPlan(&heal,f,stable));assert(error(stable.center,moved.center)<.01f);}
assert(partypos::terrainCalls==terrainBefore&&partypos::navCalls==navBefore);
assert(map.hitCalls==hitBefore);
// Repeated real boss movement changes the anchor again, including during fear.
boss.pos.y+=4;assert(GroundPlan(&tank,f,recovered));assert(error(recovered.center,moved.center)>3);assert(std::fabs(recovered.anchorY-boss.pos.y)<.01f);
tank.fear=true;boss.pos={TerraceX,TerraceY+38,91};assert(GroundPlan(&heal,f,recovered));assert(error(recovered.center,boss.pos)<.01f);
// Invalid new terrain cannot reuse the old section.
boss.pos={TerraceX+38,TerraceY,91};map.usable=false;assert(!GroundPlan(&tank,f,stable));
map.usable=true;assert(GroundPlan(&heal,f,stable));assert(error(stable.center,boss.pos)<.01f);
// Airborne coordinates keep the last admitted ground section; landing refreshes.
f.phase=Phase::Air;boss.pos={TerraceX,TerraceY-38,150};assert(GroundPlan(&tank,f,recovered));assert(error(stable.center,recovered.center)<.01f);
// Each native landing must abandon the old carried section before touch-down.
for (unsigned wave=0;wave<3;++wave) {
 f.phase=Phase::Landing;assert(GroundPlan(&tank,f,recovered));
 assert(std::fabs(recovered.anchorX-f.groundX)<.01f && std::fabs(recovered.anchorY-f.groundY)<.01f);
 currentFight=&f;assert(NavigationPoints(&tank).size()==2);
 for(auto seat:recovered.seats){assert(SnapDestination(&tank,seat,snapped));assert(error(snapped,seat)<.001f);}
 currentFight=nullptr;
 boss.pos={TerraceX+38,TerraceY+float(wave)*2,91};f.phase=Phase::Ground;
 assert(GroundPlan(&tank,f,stable));assert(error(stable.center,recovered.center)>18);
 f.phase=Phase::Air;assert(GroundPlan(&tank,f,recovered));assert(error(stable.center,recovered.center)<.01f);
}
f.phase=Phase::Ground;boss.pos={TerraceX,TerraceY-38,91};assert(GroundPlan(&tank,f,recovered));assert(error(recovered.center,boss.pos)<.01f);

// Normal tank seats remain collinear with the CURRENT ground anchor and circle.
auto radial=[&](GroundLayout const& p){
 for(auto const& seat:p.seats){float bx=boss.pos.x-TerraceX,by=boss.pos.y-TerraceY;
  float dx=seat.x-boss.pos.x,dy=seat.y-boss.pos.y;
  assert(std::fabs(bx*dy-by*dx)<.05f);}
};
auto setRadius=[&](float radius){boss.pos={TerraceX+radius,TerraceY,91};++f.generation;};
auto inside=[&](GroundLayout const& p){
 for(unsigned side=0;side<2;++side)if(p.seatValid[side]){
  auto point=p.seats[side];float radius=std::hypot(point.x-TerraceX,point.y-TerraceY);
  assert(radius>=InnerRadius-.002f&&radius<=OuterRadius+.002f);
 }
 assert(p.seatValid[p.side]);radial(p);
};
// The generic terrain/nav doubles deliberately accept floor beyond the walls.
// The actual production radial selector must still enforce the terrace bounds.
setRadius(48);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(std::fabs(error(recovered.seats[0],{TerraceX,TerraceY,91})-OuterRadius)<.002f);
setRadius(22);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(std::fabs(error(recovered.seats[1],{TerraceX,TerraceY,91})-InnerRadius)<.002f);
// A wall-bounded short point remains on the same side, even below the arrival
// tolerance. The tolerance never sets a minimum boss-to-seat distance.
setRadius(49.5f);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(recovered.seatValid[0]&&recovered.seatValid[1]&&recovered.side==0);
assert(std::fabs(error(recovered.seats[0],boss.pos)-.5f)<.002f);
currentFight=&f;nav=NavigationPoints(&tank);assert(nav.size()==2&&error(nav[0],recovered.seats[0])<.001f);
currentFight=nullptr;
setRadius(21);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(recovered.seatValid[0]&&recovered.seatValid[1]&&recovered.side==0);
assert(std::fabs(error(recovered.seats[1],boss.pos)-1.0f)<.002f);
// Keep an already selected inner point as the boss approaches the inner bound.
hazard::zones={{30129,recovered.seats[0].x,recovered.seats[0].y,.25f}};
safeFloor=[&](float x,float y){return std::hypot(x-recovered.seats[0].x,y-recovered.seats[0].y)>.25f;};
assert(GroundPlan(&tank,f,stable)&&stable.side==1);
hazard::zones.clear();safeFloor=[](float,float){return true;};
boss.pos.x-=.5f;assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(recovered.seatValid[1]&&recovered.side==1&&std::fabs(error(recovered.seats[1],boss.pos)-.5f)<.002f);
// Reuse the core hit-position provider to stay inside an actual wall which is
// closer than the conservative radial boundary, retaining the same head axis.
map.outerWall=45;setRadius(42);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(std::fabs(error(recovered.seats[0],{TerraceX,TerraceY,91})-44)<.002f);
map.outerWall=100;map.innerWall=35;setRadius(38);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(std::fabs(error(recovered.seats[1],{TerraceX,TerraceY,91})-36)<.002f);
map.innerWall=0;
// A wall top / lower floor with valid XY must not become a tank destination.
floorHeight=[](float x,float y){return std::hypot(x-TerraceX,y-TerraceY)>40?110.0f:91.0f;};
setRadius(38);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(!recovered.seatValid[0]&&recovered.side==1);
floorHeight=[](float,float){return 91.0f;};
navAllowed=[](float x,float y){return std::hypot(x-TerraceX,y-TerraceY)>35;};
setRadius(38);assert(GroundPlan(&tank,f,recovered));inside(recovered);
assert(!recovered.seatValid[1]&&recovered.side==0);
navAllowed=[](float,float){return false;};++f.generation;assert(!GroundPlan(&tank,f,recovered));
navAllowed=[](float,float){return true;};
boss.pos={-11142.7f,-1891.19f,91};++f.generation;safeFloor=[](float,float){return true;};
assert(GroundPlan(&tank,f,initial));radial(initial);
auto bad=initial;G3D::Vector3 tangent=initial.center+G3D::Vector3(-std::sin(initial.head)*4,std::cos(initial.head)*4,0);
assert(!GroundPoints(f,tangent,bad));
// One burning seat switches to the other, without a boss-centering detour.
hazard::zones={{30129,initial.seats[0].x,initial.seats[0].y,2}};
safeFloor=[&](float x,float y){return std::hypot(x-initial.seats[0].x,y-initial.seats[0].y)>2;};
assert(GroundPlan(&tank,f,stable));assert(stable.side==1&&!stable.soaking);radial(stable);
// Both burning seats retain the selected radial seat and soak. No virtual
// centre or third destination is installed, including repeated healer queries.
hazard::zones={{30129,initial.seats[0].x,initial.seats[0].y,2},{30129,initial.seats[1].x,initial.seats[1].y,2}};
safeFloor=[&](float x,float y){for(auto p:initial.seats)if(std::hypot(x-p.x,y-p.y)<=2)return false;return true;};
assert(GroundPlan(&tank,f,moved));assert(moved.soaking&&moved.side==1);assert(error(moved.center,initial.center)<.01f);radial(moved);
currentFight=&f;f.adds=&heal;
assert(SoaksCharredEarth(&tank));assert(!SoaksCharredEarth(&heal));
// Real common endpoint admission sees the same soak policy as the route. The
// raw query stays unsafe and does not recursively query the encounter layout.
assert(!hazard::SafeFromStoredHazards(&tank,moved.seats[1].x,moved.seats[1].y,false));
assert(partypos::SafeFromHazards(&tank,moved.seats[1].x,moved.seats[1].y));
assert(!partypos::SafeFromHazards(&heal,moved.seats[1].x,moved.seats[1].y));
hazard::zones.push_back({999,moved.seats[1].x,moved.seats[1].y,2});
assert(SoaksCharredEarth(&tank));assert(!partypos::SafeFromHazards(&tank,moved.seats[1].x,moved.seats[1].y));
hazard::zones.pop_back();

for(int n=0;n<50;++n){assert(GroundPlan(&heal,f,stable));assert(stable.soaking&&stable.side==1);assert(error(stable.center,initial.center)<.01f);radial(stable);}
// Other hazards do not grant a Charred Earth exemption.
hazard::zones.front().spell=999;assert(GroundPlan(&tank,f,stable));assert(!stable.soaking);assert(!SoaksCharredEarth(&tank));
hazard::zones.front().spell=30129;
// A clear opposite seat cancels soaking and switches back immediately.
hazard::zones.pop_front();safeFloor=[&](float x,float y){return std::hypot(x-initial.seats[1].x,y-initial.seats[1].y)>2;};
assert(GroundPlan(&heal,f,recovered));assert(!recovered.soaking&&recovered.side==0);radial(recovered);
safeFloor=[](float,float){return true;};hazard::zones.clear();
// All Nightbane roles and phases may cross Charred Earth, independently of LOS.
Player healer{{0,0,91},&map,&group},dps{{0,0,91},&map,&group};healer.id=4;healer.healer=true;dps.id=5;
assert(MayCrossCharredEarth(&healer));assert(MayCrossCharredEarth(&dps));
healer.hidden.insert(tank.id);assert(MayCrossCharredEarth(&healer));assert(MayCrossCharredEarth(&dps));
healer.hidden.clear();healer.hidden.insert(boss.id);assert(MayCrossCharredEarth(&healer));
dps.hidden.insert(tank.id);assert(MayCrossCharredEarth(&dps));dps.hidden.insert(boss.id);assert(MayCrossCharredEarth(&dps));
dps.hidden.clear();assert(MayCrossCharredEarth(&dps));
tank.hidden.insert(boss.id);heal.hidden.insert(boss.id);assert(MayCrossCharredEarth(&tank));assert(MayCrossCharredEarth(&heal));
f.phase=Phase::Air;healer.hidden.clear();healer.hidden.insert(heal.id);assert(MayCrossCharredEarth(&healer));assert(!SoaksCharredEarth(&tank));
healer.hidden.clear();healer.hidden.insert(tank.id);assert(MayCrossCharredEarth(&healer));
boss.combat=false;dps.hidden.insert(boss.id);assert(MayCrossCharredEarth(&dps));currentFight=nullptr;assert(!MayCrossCharredEarth(&dps));
f.phase=Phase::Landing;currentFight=&f;assert(MayCrossCharredEarth(&tank));assert(MayCrossCharredEarth(&heal));f.phase=Phase::Ground;
std::puts("PASS live boss-relative five-yard radial seats, sub-yard updates, stationary navigation reuse, switch burning seat, both-fire soak without a third destination, all-role Charred Earth crossing, landing reanchor and unsafe terrain rejection; world APIs are doubles");}
'''
tick=extract(s,'bool Tick(PlayerbotAI* ai,bool& moving,')
assert 'DriveBossToPoint(' not in tick and 'carryCenter' not in s
results={}
for name,body in {
 'production':code,
 'negative_virtual_centre':code.replace('anchorRadius+(side?', '38.0f+(side?'),
 'negative_no_wall_bounds':code.replace('std::clamp(anchorRadius+(side?-Geometry::TankSeatRadius:Geometry::TankSeatRadius),\n                    InnerRadius,OuterRadius)', '(anchorRadius+(side?-Geometry::TankSeatRadius:Geometry::TankSeatRadius))'),
 'negative_no_collision_clip':code.replace('map->GetHitPosition(out.anchorX', 'if (false) map->GetHitPosition(out.anchorX'),
 'negative_short_seat_rejected':code.replace('point.z=center.z;\n', 'point.z=center.z;\n                if (std::hypot(point.x-out.anchorX,point.y-out.anchorY)<=Geometry::SeatDeadZone) continue;\n'),
 'negative_wrong_floor':code.replace(' || std::fabs(point.z-center.z)>1.5f', ''),
 'negative_both_points_required':code.replace('if (!valid[0] && !valid[1])', 'if (!valid[0] || !valid[1])'),
 'negative_one_yard_threshold':code.replace('(f.boss->GetPositionX()!=layout.anchorX\n                || f.boss->GetPositionY()!=layout.anchorY)', 'std::hypot(f.boss->GetPositionX()-layout.anchorX,f.boss->GetPositionY()-layout.anchorY)>1.0f'),
 'negative_late_resnap':code.replace('if (tankPlan && std::hypot(requested.x-', 'if (false && tankPlan && std::hypot(requested.x-'),
 'negative_stationary_rebuild':code.replace('if (!layout.valid)\n            {', 'if (true)\n            {'),
 'negative_radial':code.replace('if (std::fabs(-(center.x-out.anchorX)', 'if (false && std::fabs(-(center.x-out.anchorX)'),
 'negative_no_endpoint_soak':code.replace('bool const soaking=applyEncounterPolicy', 'bool const soaking=false && applyEncounterPolicy'),
 'negative_no_soak':code.replace('soaking=(!layout.seatValid[0]', 'soaking=false && (!layout.seatValid[0]'),
 'negative_crossing':code.replace('return Find(bot).boss!=nullptr;', 'return false;'),
}.items():
 assert name=='production' or code!=body
 cpp=b/(name+'.cpp');cpp.write_text(body);binary=b/name
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],check=True)
 run=subprocess.run([str(binary)],capture_output=True,text=True)
 results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
 assert (run.returncode==0)==(name=='production'),results[name]
(b/'REGRESSION.json').write_text(json.dumps(dict(source_sha256=hashlib.sha256((s+shared).encode()).hexdigest(),scope='Production GroundLayout/GroundPoints/GroundPlan/SoaksCharredEarth/MayCrossCharredEarth and common SafeFromStoredHazards. World APIs are doubles; no third-point carry.',results=results),indent=2))
print(results['production']['output'],end='')
