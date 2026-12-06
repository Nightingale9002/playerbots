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
using uint32=unsigned;using uint64=uint64_t;
constexpr float M_PI_F=3.14159265359f, TerraceX=-11126, TerraceY=-1923.7f,LocalRadius=36;
constexpr unsigned SPELL_AURA_MOD_FEAR=1;
namespace G3D {struct Vector3{float x=0,y=0,z=91;Vector3()=default;Vector3(float x,float y,float z):x(x),y(y),z(z){}Vector3 operator+(Vector3 p)const{return {x+p.x,y+p.y,z+p.z};}};}
struct ObjectGuid{unsigned id=0;bool operator==(ObjectGuid o)const{return id==o.id;}bool operator!=(ObjectGuid o)const{return id!=o.id;}};
struct Map{bool usable=true;bool IsInLineOfSight(float,float,float,float,float,float,bool)const{return usable;}};
struct Group{unsigned GetId()const{return 1;}};
struct Player{G3D::Vector3 pos;Map* map;Group* group;bool fear=false;unsigned id=1,instance=1;float GetPositionX()const{return pos.x;}float GetPositionY()const{return pos.y;}float GetPositionZ()const{return pos.z;}Map* GetMap()const{return map;}Group* GetGroup()const{return group;}unsigned GetInstanceId()const{return instance;}unsigned GetGUIDLow()const{return id;}ObjectGuid GetObjectGuid()const{return {id};}bool IsInCombat()const{return true;}bool HasAuraType(unsigned)const{return fear;}};
namespace WorldTimer{unsigned getMSTime(){return 10000;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log{void outError(char const*,...) {}}sLog;
std::function<bool(float,float)> safeFloor=[](float,float){return true;};
namespace partypos{bool TerrainOK(Map* m,float,float,float,float& z){z=91;return m->usable;}bool PathLooksWalkable(Map* m,float,float,float,float,float,float){return m->usable;}bool SafeFromHazards(Player*,float x,float y){return safeFloor(x,y);}}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight{Player* main;Player*boss;uint64 generation=1;float groundX=-11142.7f,groundY=-1891.19f;Phase phase=Phase::Ground;std::vector<Player*> members;};
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
'''
code+=s[s.index('struct GroundLayout'):s.index('bool GroundPoints(')]
for marker in ('bool GroundPoints(', 'bool GroundPlan('):code+='\n'+extract(s,marker)
code+=r'''
float error(G3D::Vector3 a,G3D::Vector3 b){return std::hypot(a.x-b.x,a.y-b.y);}
int main(){Map map;Group group;Player tank{{-11145.6f,-1885.4f,91},&map,&group},boss{{-11142.7f,-1891.19f,91},&map,&group},heal{{-11135,-1882,91},&map,&group};boss.id=2;heal.id=3;
Fight f{&tank,&boss};f.members={&tank,&heal};GroundLayout initial,moved,stable,recovered;
assert(GroundPlan(&tank,f,initial));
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
f.phase=Phase::Ground;boss.pos.z=91;assert(GroundPlan(&tank,f,recovered));assert(error(recovered.center,boss.pos)<.01f);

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
safeFloor=[&](float x,float y){return std::hypot(x-initial.seats[0].x,y-initial.seats[0].y)>2;};
assert(GroundPlan(&tank,f,stable));assert(stable.side==1&&!stable.carrying);radial(stable);
// Both burning seats plan a temporary carry. They do not install a virtual
// boss position or move the ordinary layout before the native boss follows.
safeFloor=[&](float x,float y){for(auto p:initial.seats)if(std::hypot(x-p.x,y-p.y)<=2)return false;return true;};
assert(GroundPlan(&tank,f,moved));assert(moved.carrying);assert(error(moved.center,initial.center)<.01f);radial(moved);
assert(error(moved.carryCenter,moved.center)>=5.9f);
tank.pos=moved.carrySeat;assert(GroundPlan(&tank,f,stable));assert(stable.carrying);assert(error(stable.center,initial.center)<.01f);radial(stable);
// Only actual boss displacement/arrival admits the new radial section.
boss.pos=moved.carryCenter;assert(GroundPlan(&heal,f,recovered));assert(!recovered.carrying);radial(recovered);
assert(error(recovered.center,initial.center)>5);
safeFloor=[](float,float){return true;};
std::puts("PASS production radial seats, switch burning seat, separate carry intent, tank arrival cannot stand in for boss arrival, real displacement and landing reanchor, unsafe new terrain rejected; world APIs are doubles");}
'''
tick=extract(s,'bool Tick(PlayerbotAI* ai,bool& moving)')
assert tick.index('DriveBossToPoint(')<tick.index('!MakeSlot(')
results={}
for name,body in {
 'production':code,
 'negative_radial':code.replace('if (std::fabs(-(center.x-out.anchorX)', 'if (false && std::fabs(-(center.x-out.anchorX)'),
 'negative_virtual_boss':code.replace('layout.carryCenter=center;layout.carrySeat=', 'layout=next;layout.carryCenter=center;layout.carrySeat='),
}.items():
 assert name=='production' or code!=body
 cpp=b/(name+'.cpp');cpp.write_text(body);binary=b/name
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],check=True)
 run=subprocess.run([str(binary)],capture_output=True,text=True)
 results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
 assert (run.returncode==0)==(name=='production'),results[name]
(b/'REGRESSION.json').write_text(json.dumps(dict(source_sha256=hashlib.sha256(s.encode()).hexdigest(),scope='Production GroundLayout/GroundPoints/GroundPlan. World APIs are doubles. Dedicated carry calls existing public driver.',results=results),indent=2))
print(results['production']['output'],end='')
