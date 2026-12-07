#!/usr/bin/env python3
"""Production slot/coverage integration; floor, LOS and unit APIs are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import frozen_fixture

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir',type=Path)
args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
source=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-stability-'))
out.mkdir(parents=True,exist_ok=True)
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <vector>
#include <set>
using uint32=unsigned;using uint64=unsigned long long;
constexpr float M_PI_F=3.14159265359f,TerraceX=-11126,TerraceY=-1923.7f,LocalRadius=36;
constexpr unsigned Skeleton=17261;
namespace G3D {struct Vector3 {float x,y,z;Vector3(float x=0,float y=0,float z=91):x(x),y(y),z(z){}
Vector3 operator-(Vector3 v)const{return {x-v.x,y-v.y,z-v.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct Map {bool visible=true;bool IsInLineOfSight(float,float,float,float,float,float,bool){return visible;}} map;
struct ObjectGuid {unsigned value;bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}};
struct Group {unsigned GetId(){return 1;}} group;
struct Player;
struct PlayerbotAI {bool melee=false;bool IsMelee(Player*){return melee;}static bool IsHeal(Player*);};
struct Player {unsigned guid;G3D::Vector3 pos;PlayerbotAI* ai;bool heal=false,combat=true;float orientation=0;Player* victim=nullptr;
float GetCombinedCombatReach(Player*,bool){return 11;}
unsigned GetGUIDLow(){return guid;}ObjectGuid GetObjectGuid(){return {guid};}Group* GetGroup(){return &group;}
unsigned GetMapId(){return 532;}unsigned GetInstanceId(){return 15;}unsigned GetEntry(){return 17225;}
float GetPositionX(){return pos.x;}float GetPositionY(){return pos.y;}float GetPositionZ(){return pos.z;}
float GetOrientation(){return orientation;}float GetCollisionHeight(){return 2;}bool IsInCombat(){return combat;}
Player* GetVictim(){return victim;}Player* GetChannelObject(){return nullptr;}Map* GetMap(){return &map;}
PlayerbotAI* GetPlayerbotAI(){return ai;}bool IsWithinLOS(float,float,float,bool){return map.visible;}};
using Unit=Player;bool PlayerbotAI::IsHeal(Player* p){return p->heal;}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight {Player* boss;Player* main;Player* adds;Phase phase=Phase::Landing;float groundX,groundY;
uint64 generation=1;std::vector<Player*> members;std::vector<unsigned> roster;};
struct GroundLayout {G3D::Vector3 center,seats[2];float head=0;unsigned side=0;} layout;
bool GroundPlan(Player*,Fight const&,GroundLayout& value){value=layout;return true;}
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
bool FreeToCollect(Player*,Fight const&){return false;}
bool SpreadAfterBones(Player*,Fight const&){return false;}
namespace WorldTimer {uint32 getMSTime(){return 20000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct Log {void outError(char const*,...) {}}sLog;
std::function<bool(float,float)> hazardFree=[](float,float){return true;};
namespace partypos {
enum{ROLE_TANK,ROLE_HEALER,ROLE_MELEE,ROLE_RANGED};struct Slot{unsigned guid=0,role=0;float x=0,y=0,z=91;};
bool TerrainOK(Map*,float,float x,float y,float& z){z=91;float r=std::hypot(x-TerraceX,y-TerraceY);return r>=14.8f&&r<=51.1f;}
bool SafeFromHazards(Player*,float x,float y){return hazardFree(x,y);}
bool PathLooksWalkable(Map*,float,float,float,float,float,float,bool=false){return true;}}
bool MakeSlot(Player*,Fight const&,partypos::Slot&,std::set<std::pair<float,float>> const* = nullptr);
using HealingSlots=std::vector<std::pair<Player*,partypos::Slot>>;
bool Covered(Player*,Fight const&,G3D::Vector3 const&,bool planning=false,HealingSlots const* healingSlots=nullptr);
'''
code += frozen_fixture(source)
code += '\nbool TakeoffSlot(Player*,Fight const&,partypos::Slot&,RejectedPoints const* = nullptr){return false;}\n'
code+='\n'+extract(source,'struct Geometry')
for marker in ('size_t SeatIndex(', 'float SeatRadius(', 'float SeatBearing(', 'bool Los(',
               'HealingSlots PlannedHealingSlots(', 'bool Covered(', 'bool PointAllowed(',
               'bool GroundGridSlot(', 'bool MakeSlot('):
    # Declarations precede these two production definitions.
    start=source.index('HealingSlots PlannedHealingSlots(') if marker=='bool Covered(' else \
        source.index('bool GroundGridSlot(') if marker=='bool MakeSlot(' else 0
    code+='\n'+extract(source[start:],marker)
code+=r'''
int main(){PlayerbotAI ranged,melee;melee.melee=true;
G3D::Vector3 center{TerraceX+38*std::cos(2.05f),TerraceY+38*std::sin(2.05f),91};
Player boss{99,center,&ranged},tank{1,center,&melee},adds{2,center,&melee},h1{3,center,&ranged},h2{4,center,&ranged},dps{5,center,&ranged};
h1.heal=h2.heal=true;boss.victim=&tank;
layout.center=center;layout.head=2.05f;layout.seats[0]={center.x+5*std::cos(2.05f),center.y+5*std::sin(2.05f),91};layout.seats[1]={center.x-5*std::cos(2.05f),center.y-5*std::sin(2.05f),91};
Fight f{&boss,&tank,&adds,Phase::Ground,center.x,center.y,1,{&tank,&adds,&h1,&h2,&dps},{1,2,3,4,5}};
unsigned checks=0;auto checkAt=[&](int line,bool b){++checks;if(!b)std::fprintf(stderr,"check %u failed at generated line %d\n",checks,line);assert(b);};
#define check(value) checkAt(__LINE__,(value))
auto same=[](partypos::Slot a,partypos::Slot b){return std::hypot(a.x-b.x,a.y-b.y)<0.01f;};
partypos::Slot hs1,hs2,ds,slot;
check(MakeSlot(&h1,f,hs1));check(MakeSlot(&h2,f,hs2));check(MakeSlot(&dps,f,ds));
// Everyone in transit, including the DPS itself, must leave the plan fixed.
for (unsigned i=0;i<16;++i) {
 float a=i*M_PI_F/8;
 tank.pos={center.x+50*std::cos(a),center.y+50*std::sin(a),91};
 h1.pos={center.x+80*std::cos(a),center.y+80*std::sin(a),91};
 h2.pos={center.x-80*std::cos(a),center.y-80*std::sin(a),91};
 dps.pos={center.x-40*std::cos(a),center.y-40*std::sin(a),91};
 boss.orientation=a;boss.victim=i%2?&tank:nullptr;
 check(MakeSlot(&h1,f,slot)&&same(slot,hs1));
 check(MakeSlot(&h2,f,slot)&&same(slot,hs2));
 check(MakeSlot(&dps,f,slot)&&same(slot,ds));
}
// Future floor plans survive airborne origins and the touch-down phase change.
for (auto phase:{Phase::Intro,Phase::Landing,Phase::Ground}) {
 f.phase=phase;boss.pos=phase==Phase::Ground?center:G3D::Vector3(center.x,center.y+100,150);
 check(MakeSlot(&h1,f,slot)&&same(slot,hs1));check(MakeSlot(&dps,f,slot)&&same(slot,ds));
}
// Every return lands in the already planned radial tank / healer / DPS seats.
for (unsigned wave=0;wave<3;++wave) {
 f.phase=Phase::Landing;boss.pos={center.x,center.y+100,150};
 check(MakeSlot(&tank,f,slot)&&std::hypot(slot.x-layout.seats[layout.side].x,slot.y-layout.seats[layout.side].y)<.01f);
 check(MakeSlot(&h1,f,slot)&&same(slot,hs1));check(MakeSlot(&dps,f,slot)&&same(slot,ds));
 f.phase=Phase::Ground;boss.pos=center;
 check(MakeSlot(&tank,f,slot)&&std::hypot(slot.x-layout.seats[layout.side].x,slot.y-layout.seats[layout.side].y)<.01f);
}
// Keep actual coverage diagnostics honest while planned coverage remains valid.
tank.pos={center.x+100,center.y+100,91};
h1.pos=h2.pos=tank.pos;
G3D::Vector3 hp{hs1.x,hs1.y,hs1.z},dp{ds.x,ds.y,ds.z};
check(!Covered(&h1,f,hp));check(Covered(&h1,f,hp,true));
check(!Covered(&dps,f,dp));check(Covered(&dps,f,dp,true));
map.visible=false;check(!Covered(&h1,f,hp,true));check(!MakeSlot(&dps,f,slot));map.visible=true;
// Real destination hazards still cause a new safe plan; no fixed-slot override.
hazardFree=[ds](float x,float y){return std::hypot(x-ds.x,y-ds.y)>3;};
check(MakeSlot(&dps,f,slot));check(hazardFree(slot.x,slot.y));
// An unsafe origin still selects an ordinary distant role endpoint. It must
// not relax range/LOS/coverage admission into a short local escape.
dps.pos=center;
hazardFree=[center](float x,float y){return std::hypot(x-center.x,y-center.y)>5;};
check(MakeSlot(&dps,f,slot));
check(std::hypot(slot.x-center.x,slot.y-center.y)>=dps.GetCombinedCombatReach(&boss,true)+Geometry::MeleeMargin);
auto healingSlots=PlannedHealingSlots(f);
check(PointAllowed(&dps,f,{slot.x,slot.y,slot.z},nullptr,false,&healingSlots));
hazardFree=[](float,float){return true;};
// The retained flight victim takes a distant safe seat, including a melee
// player. A previous ordinary goal must not pin the retreat close to the boss.
f.phase=Phase::Landing;boss.victim=&h1;h1.pos=center;
auto& oldRoute=combatmovement::StateOf(&h1);
oldRoute.pointRouteSpline=1;oldRoute.pointRouteMap=h1.GetMapId();oldRoute.pointRouteInstance=h1.GetInstanceId();
oldRoute.pointRouteFace=boss.GetObjectGuid();oldRoute.pointRouteX=hs1.x;oldRoute.pointRouteY=hs1.y;
check(MakeSlot(&h1,f,slot));
check(std::hypot(slot.x-center.x,slot.y-center.y)>h1.GetCombinedCombatReach(&boss,true)+Geometry::MeleeMargin);
boss.victim=&dps;dps.ai=&melee;
check(MakeSlot(&dps,f,slot));
check(std::hypot(slot.x-center.x,slot.y-center.y)>dps.GetCombinedCombatReach(&boss,true));
dps.ai=&ranged;boss.victim=&tank;
// Air healing retains the collector's actual position, not a ground plan.
f.phase=Phase::Air;adds.pos=tank.pos;check(!Covered(&h1,f,hp,true));
adds.pos=hp;check(Covered(&h1,f,hp,true));
std::printf("PASS %u production ground slot/coverage stability checks; world APIs are doubles\n",checks);
}
'''
results={}
for name,body in {
    'production':code,
    'negative_landing_gather':code.replace('if (f.phase==Phase::Takeoff) return TakeoffSlot(',
        'if (f.phase==Phase::Landing) return TakeoffSlot('),
    'negative_live_heading':code.replace('float const head=layout.head+float(layout.side)*M_PI_F;',
        'float const head=f.boss->GetOrientation();'),
    'negative_live_coverage':code.replace('return planning || Los(f.main,point,bot);','return Los(f.main,point,bot);'),
    'negative_retreat_melee':code.replace('bool const melee=!retreat &&','bool const melee='),
}.items():
    assert name=='production' or body!=code
    cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(body)
    build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',
        '-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert build.returncode==0,build.stderr
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
    assert (run.returncode==0)==(name=='production'),results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
