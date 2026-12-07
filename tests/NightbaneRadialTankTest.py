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
constexpr float M_PI_F=3.14159265359f, TerraceX=-11126, TerraceY=-1923.7f,LocalRadius=36;
constexpr unsigned SPELL_AURA_MOD_FEAR=1;
namespace G3D {struct Vector3{float x=0,y=0,z=91;Vector3()=default;Vector3(float x,float y,float z):x(x),y(y),z(z){}Vector3 operator+(Vector3 p)const{return {x+p.x,y+p.y,z+p.z};}Vector3 operator-(Vector3 p)const{return {x-p.x,y-p.y,z-p.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct ObjectGuid{unsigned id=0;bool operator==(ObjectGuid o)const{return id==o.id;}bool operator!=(ObjectGuid o)const{return id!=o.id;}};
struct Map{bool usable=true;bool IsInLineOfSight(float,float,float,float,float,float,bool)const{return usable;}};
struct Group{unsigned GetId()const{return 1;}};
struct PlayerbotAI;
struct Player{PlayerbotAI* GetPlayerbotAI();unsigned GetMapId()const{return 532;}G3D::Vector3 pos;Map* map;Group* group;bool fear=false,combat=true,healer=false;std::set<unsigned> hidden;unsigned id=1,instance=1;float GetPositionX()const{return pos.x;}float GetPositionY()const{return pos.y;}float GetPositionZ()const{return pos.z;}Map* GetMap()const{return map;}Group* GetGroup()const{return group;}unsigned GetInstanceId()const{return instance;}unsigned GetGUIDLow()const{return id;}ObjectGuid GetObjectGuid()const{return {id};}bool IsInCombat()const{return combat;}bool IsWithinLOSInMap(Player const* p,bool)const{return !hidden.count(p->id);}bool HasAuraType(unsigned)const{return fear;}};
using Unit=Player;
namespace WorldTimer{unsigned getMSTime(){return 10000;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log{void outError(char const*,...) {}}sLog;
std::function<bool(float,float)> safeFloor=[](float,float){return true;};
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
namespace partypos{bool TerrainOK(Map* m,float,float,float,float& z){z=91;return m->usable;}bool PathLooksWalkable(Map* m,float,float,float,float,float,float,bool=false){return m->usable;}bool SafeFromHazards(Player* p,float x,float y){return hazard::SafeFromStoredHazards(p,x,y);}}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight{Player* main;Player*boss;uint64 generation=1;float groundX=-11142.7f,groundY=-1891.19f;Phase phase=Phase::Ground;std::vector<Player*> members;Player* adds=nullptr;};
Fight* currentFight=nullptr;Fight Find(Player*){return currentFight?*currentFight:Fight{};}
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
'''
code+='\nbool GridPointNear(Player*,Fight const&,G3D::Vector3 p,G3D::Vector3& out,bool=false){out=p+G3D::Vector3(1,1,0);return true;}\n'
code+=s[s.index('struct GroundLayout'):s.index('bool GroundPoints(')]
code+=extract(s,'struct Geometry')
for marker in ('bool GroundPoints(', 'bool GroundPlan(', 'bool SoaksCharredEarth(', 'bool MayCrossCharredEarth('):code+='\n'+extract(s,marker)
code+=r'''
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct TerraceGrid {std::map<std::pair<int,int>,G3D::Vector3> points;};
std::shared_ptr<TerraceGrid const> FrozenGrid(Player*,Fight const&){static auto cached=std::make_shared<TerraceGrid>();return cached;}
bool GroundMelee(Player*,Fight const&){return false;}
std::shared_ptr<std::vector<G3D::Vector3> const> MeleePoints(Player*,Fight const&){return std::make_shared<std::vector<G3D::Vector3>>();}
'''
for marker in ('Movement::PointsArray NavigationPoints(', 'bool SnapDestination('):code+='\n'+extract(s,marker)
shared=(root/'playerbot/strategy/values/HazardsValue.cpp').read_text()
code+='\nnamespace nightbane{bool SoaksCharredEarth(Player* p){return ::SoaksCharredEarth(p);}}\nnamespace hazard{\n'+extract(shared,'bool SafeFromStoredHazards(')+'\n}\n'
code+=r'''
float error(G3D::Vector3 a,G3D::Vector3 b){return std::hypot(a.x-b.x,a.y-b.y);}
int main(){Map map;Group group;Player tank{{-11145.6f,-1885.4f,91},&map,&group},boss{{-11142.7f,-1891.19f,91},&map,&group},heal{{-11135,-1882,91},&map,&group};boss.id=2;heal.id=3;
Fight f{&tank,&boss};f.members={&tank,&heal};GroundLayout initial,moved,stable,recovered;
assert(GroundPlan(&tank,f,initial));
currentFight=&f;G3D::Vector3 snapped;
auto nav=NavigationPoints(&tank);assert(nav.size()==2);
for(auto seat:initial.seats){assert(SnapDestination(&tank,seat,snapped));assert(error(snapped,seat)<.001f);}
assert(NavigationPoints(&heal).empty());
currentFight=nullptr;
// A displacement without fear must immediately select the new wall section.
boss.pos={TerraceX-38,TerraceY,91};assert(GroundPlan(&heal,f,moved));assert(error(moved.center,boss.pos)<.01f);assert(error(moved.center,initial.center)>18);
for(auto const& seat:moved.seats){assert(error(seat,moved.center)>4.99f);assert(error(seat,boss.pos)<36);}
// Player/fear changes and repeated queries do not move seats while boss stands.
heal.pos={0,0,0};tank.pos.y+=8;tank.fear=true;assert(GroundPlan(&tank,f,stable));assert(error(stable.center,moved.center)<.01f);
tank.fear=false;for(int n=0;n<50;++n){assert(GroundPlan(&heal,f,stable));assert(error(stable.center,moved.center)<.01f);}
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
std::puts("PASS production radial seats, switch burning seat, both-fire soak without a third destination, all-role Charred Earth crossing, real displacement and landing reanchor, unsafe new terrain rejected; world APIs are doubles");}
'''
tick=extract(s,'bool Tick(PlayerbotAI* ai,bool& moving,')
assert 'DriveBossToPoint(' not in tick and 'carryCenter' not in s
results={}
for name,body in {
 'production':code,
 'negative_radial':code.replace('if (std::fabs(-(center.x-out.anchorX)', 'if (false && std::fabs(-(center.x-out.anchorX)'),
 'negative_no_endpoint_soak':code.replace('bool const soaking=applyEncounterPolicy', 'bool const soaking=false && applyEncounterPolicy'),
 'negative_no_soak':code.replace('soaking=burning(', 'soaking=false && burning('),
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
