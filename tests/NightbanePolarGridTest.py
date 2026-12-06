#!/usr/bin/env python3
"""Run the production polar selector against controlled floor/LOS/hazard/nav cases."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import tempfile
from TankPullOrdersTest import extract

parser = argparse.ArgumentParser()
parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
source = (args.source_root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
code = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <vector>
using uint32=unsigned;
using uint64=unsigned long long;
constexpr float M_PI_F=3.14159265359f,TerraceX=-11126,TerraceY=-1923.7f,LocalRadius=36;
namespace G3D {struct Vector3 {float x,y,z;Vector3(float x=0,float y=0,float z=91):x(x),y(y),z(z){}};}
struct Map {};
struct ObjectGuid {unsigned value=0;bool operator!=(ObjectGuid b)const{return value!=b.value;}};
struct Group {unsigned GetId()const{return 1;}};
struct Player;
struct PlayerbotAI {bool melee=false;bool IsMelee(Player*)const{return melee;}static bool IsHeal(Player*);};
struct Player {unsigned guid;G3D::Vector3 pos;PlayerbotAI* ai;bool heal=false;Map map;
unsigned GetGUIDLow()const{return guid;}float GetPositionX()const{return pos.x;}float GetPositionY()const{return pos.y;}float GetPositionZ()const{return pos.z;}
PlayerbotAI* GetPlayerbotAI()const{return ai;}Map* GetMap(){return &map;}};
bool PlayerbotAI::IsHeal(Player* p){return p->heal;}
enum class Phase{Intro,Ground,Air,Landing};
struct Fight {Player* boss;Player* main;Phase phase=Phase::Ground;std::vector<unsigned> roster;uint64 generation=1;float groundX=-11142.7f,groundY=-1891.19f;};
struct GroundLayout {G3D::Vector3 center;float head=M_PI_F/2;};
namespace WorldTimer {uint32 getMSTime(){return 20000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct Log {void outError(char const*,...) {}}sLog;
std::function<bool(float,float)> floorAllowed,visible,hazardFree,navAllowed;
unsigned navCalls=0,terrainCalls=0,admissionCalls=0;
namespace partypos {
enum {ROLE_HEALER,ROLE_MELEE,ROLE_RANGED};
struct Slot {unsigned guid=0,role=0;float x=0,y=0,z=0;};
bool TerrainOK(Map*,float,float x,float y,float& z){++terrainCalls;z=91;return floorAllowed(x,y);}
bool SafeFromHazards(Player*,float x,float y){return hazardFree(x,y);}
bool PathLooksWalkable(Map*,float,float,float,float x,float y,float){++navCalls;return navAllowed(x,y);}
}
using HealingSlots=std::vector<int>;
HealingSlots PlannedHealingSlots(Fight const&){return {};}
bool PointAllowed(Player*,Fight const& f,G3D::Vector3 p,char const** failure=nullptr,bool=false,HealingSlots const* = nullptr){
// Static failures must never reach the live candidate admission pass.
++admissionCalls;assert(floorAllowed(p.x,p.y)&&navAllowed(p.x,p.y));
if(failure)*failure="test-admission";
bool preparing=f.phase==Phase::Intro || f.phase==Phase::Landing;
float dx=p.x-(preparing?f.groundX:f.boss->pos.x),dy=p.y-(preparing?f.groundY:f.boss->pos.y),d=std::hypot(dx,dy);
return visible(p.x,p.y) && d<=36 && d>1 && std::fabs(dy/d)<.5f;}
'''
code=code.replace('Map* GetMap(){return &map;}', 'Map* GetMap(){return &map;}unsigned GetInstanceId()const{return 15;}Group group;Group* GetGroup(){return &group;}ObjectGuid GetObjectGuid()const{return {guid};}')
for marker in ('size_t SeatIndex(', 'float SeatRadius(', 'float SeatBearing(', 'bool StaticGroundPoint(', 'bool GroundGridSlot('):
    code += '\n' + extract(source, marker)
code += r'''
float distance(partypos::Slot s,Player p){return std::hypot(s.x-p.pos.x,s.y-p.pos.y);}
int main(){
PlayerbotAI ranged,melee;melee.melee=true;
Player boss{99,{TerraceX,TerraceY+38,91},&ranged},tank{1,{TerraceX,TerraceY+43,91},&melee},dps{2,{TerraceX-25,TerraceY+38,91},&ranged},heal{3,{TerraceX,TerraceY+38,91},&ranged};
heal.heal=true;Fight f{&boss,&tank,Phase::Ground,{1,2,3}};GroundLayout layout{boss.pos};
floorAllowed=[](float x,float y){float r=std::hypot(x-TerraceX,y-TerraceY);return r>=33 && r<=43;};
visible=[](float x,float){return x>TerraceX+15;}; // Assigned left flank has no LOS; only the opposite flank works.
hazardFree=navAllowed=[](float,float){return true;};
partypos::Slot slot;assert(GroundGridSlot(&dps,f,layout,slot));assert(slot.x>TerraceX+15);assert(distance(slot,boss)>=23 && distance(slot,boss)<=27);
auto first=slot;auto terrainBefore=terrainCalls,navBefore=navCalls;
assert(GroundGridSlot(&dps,f,layout,slot));assert(slot.x==first.x && slot.y==first.y);
assert(terrainCalls==terrainBefore && navCalls==navBefore); // Cached static pass is shared across repeated selections.
// A chosen grid point burning, hidden or off-nav must select another legal point.
auto excludesFirst=[first](float x,float y){return std::hypot(x-first.x,y-first.y)>3;};
hazardFree=excludesFirst;assert(GroundGridSlot(&dps,f,layout,slot));assert(excludesFirst(slot.x,slot.y));
assert(terrainCalls==terrainBefore && navCalls==navBefore); // Fire changes are not cached.
hazardFree=[](float,float){return true;};navAllowed=excludesFirst;++f.generation;
assert(GroundGridSlot(&dps,f,layout,slot));assert(excludesFirst(slot.x,slot.y));
navAllowed=[](float,float){return true;};++f.generation;
visible=[](float,float){return false;};assert(!GroundGridSlot(&dps,f,layout,slot));
terrainBefore=terrainCalls;navBefore=navCalls;
visible=[](float,float){return true;};assert(GroundGridSlot(&dps,f,layout,slot));
assert(terrainCalls==terrainBefore && navCalls==navBefore); // LOS changes remain live without recooking terrain.
// The player's origin can be in the frontal danger or outside the terrace;
// static connectivity starts at the layout, never at this unsafe origin.
dps.pos={TerraceX,TerraceY,0};assert(GroundGridSlot(&dps,f,layout,slot));
assert(terrainCalls==terrainBefore && navCalls==navBefore);
// A different floor section invalidates connectivity even in the same pull.
layout.center.x+=1;assert(GroundGridSlot(&dps,f,layout,slot));assert(navCalls>navBefore);layout.center.x-=1;
// Healers can also use either arc; melee keeps an attack-range destination.
visible=[](float,float){return true;};assert(GroundGridSlot(&heal,f,layout,slot));assert(distance(slot,boss)<=36);
dps.ai=&melee;assert(GroundGridSlot(&dps,f,layout,slot));assert(distance(slot,boss)>=3 && distance(slot,boss)<=11);
// Intro flight coordinates must not displace the preparation grid from the floor.
dps.ai=&ranged;f.phase=Phase::Intro;f.groundX=layout.center.x;f.groundY=layout.center.y;boss.pos={0,0,150};assert(GroundGridSlot(&dps,f,layout,slot));assert(std::hypot(slot.x-layout.center.x,slot.y-layout.center.y)>=23 && std::hypot(slot.x-layout.center.x,slot.y-layout.center.y)<=27);
auto intro=slot;f.phase=Phase::Landing;assert(GroundGridSlot(&dps,f,layout,slot));assert(slot.x==intro.x && slot.y==intro.y);
f.phase=Phase::Ground;boss.pos=layout.center;assert(GroundGridSlot(&dps,f,layout,slot));assert(slot.x==intro.x && slot.y==intro.y);
floorAllowed=[](float,float){return false;};++f.generation;navCalls=admissionCalls=0;
assert(!GroundGridSlot(&dps,f,layout,slot));assert(navCalls==0&&admissionCalls==0);
floorAllowed=[](float,float){return true;};navAllowed=[](float,float){return false;};++f.generation;
admissionCalls=0;assert(!GroundGridSlot(&dps,f,layout,slot));assert(admissionCalls==0);
std::puts("PASS polar selection, cached static terrain/connectivity exclusion, invalidation, live fire/LOS, unsafe-origin independence, healer/melee ranges and intro anchoring; world APIs are doubles");
}
'''
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-polar-'))
out.mkdir(parents=True,exist_ok=True)
results={}
for name,body in {
    'production':code,
    'negative_cache':code.replace('auto found=cache.points.find(key);','cache.points.clear();auto found=cache.points.find(key);'),
    'negative_connectivity':code.replace('else if (!partypos::PathLooksWalkable(', 'else if (false && !partypos::PathLooksWalkable('),
}.items():
    assert name=='production' or body!=code
    cpp=out/(name+'.cpp')
    binary=out/name
    cpp.write_text(body)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',
                    '-fno-pie','-no-pie',str(cpp),'-o',str(binary)],check=True)
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
    assert (run.returncode==0)==(name=='production'),results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(source_sha256=hashlib.sha256(source.encode()).hexdigest(),scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
