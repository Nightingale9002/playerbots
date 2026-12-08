#!/usr/bin/env python3
"""Production slot/coverage integration; floor, LOS and unit APIs are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import frozen_fixture, movement_options_fixture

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
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <vector>
#include <set>
using uint32=unsigned;using uint64=unsigned long long;
constexpr float M_PI_F=3.14159265359f,TerraceX=-11126,TerraceY=-1923.7f,LocalRadius=36;
constexpr unsigned Skeleton=17261,Boss=17225;
namespace G3D {struct Vector3 {float x,y,z;Vector3(float x=0,float y=0,float z=91):x(x),y(y),z(z){}
Vector3 operator-(Vector3 v)const{return {x-v.x,y-v.y,z-v.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct Map {bool visible=true;bool IsInLineOfSight(float,float,float,float,float,float,bool){return visible;}} map;
struct ObjectGuid {unsigned value;bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}};
struct Group {unsigned GetId(){return 1;}} group;
struct Player;
struct PlayerbotAI {bool melee=false;bool IsMelee(Player*){return melee;}static bool IsHeal(Player*);static bool IsTank(Player*){return false;}};
struct Player {unsigned guid;G3D::Vector3 pos;PlayerbotAI* ai;bool heal=false,combat=true;float orientation=0;Player* victim=nullptr;
unsigned entry=17225;
float GetCombinedCombatReach(Player* other,bool){return other->entry==Skeleton?3:11;}
unsigned GetGUIDLow(){return guid;}ObjectGuid GetObjectGuid(){return {guid};}Group* GetGroup(){return &group;}
unsigned GetMapId(){return 532;}unsigned GetInstanceId(){return 15;}unsigned GetEntry(){return entry;}
float GetPositionX(){return pos.x;}float GetPositionY(){return pos.y;}float GetPositionZ(){return pos.z;}
float GetOrientation(){return orientation;}float GetCollisionHeight(){return 2;}bool IsInCombat(){return combat;}
Player* GetVictim(){return victim;}Player* GetChannelObject(){return nullptr;}Map* GetMap(){return &map;}
bool CanReachWithMeleeAttack(Player*){return true;}
PlayerbotAI* GetPlayerbotAI(){return ai;}bool IsWithinLOS(float,float,float,bool){return map.visible;}};
using Unit=Player;bool PlayerbotAI::IsHeal(Player* p){return p->heal;}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight {Player* boss;Player* main;Player* adds;Phase phase=Phase::Landing;float groundX,groundY;
uint64 generation=1;std::vector<Player*> members;std::vector<unsigned> roster;};
using CreatureList=std::list<Player*>;
Fight* currentFight=nullptr;Fight Find(Player*){return *currentFight;}
CreatureList skeletons;bool collected=false;
bool SkeletonsCollected(Player*,Fight const&){return collected;}
bool BonesFinished(Fight const&){return collected;}
CreatureList LivingSkeletons(Fight const&){return skeletons;}
namespace dpsfsm {struct DamageRange {float minimum=16,maximum=30;};DamageRange RangedDamageRange(Player*,Player*,bool){return {};}}
struct GroundLayout {G3D::Vector3 center,seats[2];float head=0;unsigned side=0;bool seatValid[2]={true,true};} layout;
bool GroundPlan(Player*,Fight const&,GroundLayout& value){value=layout;return true;}
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
bool FreeToCollect(Player*,Fight const&){return false;}
bool spreading=false;bool SpreadAfterBones(Player*,Fight const&){return spreading;}
bool AddsPresent(Player*,Fight const&){return !skeletons.empty();}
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
code += frozen_fixture(source, skeleton_work_fixture=False)
code += movement_options_fixture(root)
code+='\n'+extract(source,'struct Geometry')
code+='\n'+extract(source,'struct SkeletonWork')+';\n'+extract(source,'SkeletonWork SkeletonWorkingPosition(')
for marker in ('size_t SeatIndex(', 'float SeatRadius(', 'float SeatBearing(', 'bool Los(',
               'HealingSlots PlannedHealingSlots(', 'bool Covered(', 'bool PointAllowed(',
               'bool TakeoffSlot(', 'bool GroundGridSlot(', 'bool MakeSlot('):
    # Declarations precede these two production definitions.
    start=source.index('HealingSlots PlannedHealingSlots(') if marker=='bool Covered(' else \
        source.index('bool GroundGridSlot(') if marker=='bool MakeSlot(' else 0
    code+='\n'+extract(source[start:],marker)
code+='\n'+extract(source,'bool CanHoldPosition(')
code+='\n'+extract(source,'bool AllowsTarget(')
code+=r'''
int main(){PlayerbotAI ranged,melee;melee.melee=true;
G3D::Vector3 center{TerraceX+38*std::cos(2.05f),TerraceY+38*std::sin(2.05f),91};
Player boss{99,center,&ranged},tank{1,center,&melee},adds{2,center,&melee},h1{3,center,&ranged},h2{4,center,&ranged},dps{5,center,&ranged};
h1.heal=h2.heal=true;boss.victim=&tank;
layout.center=center;layout.head=2.05f;layout.seats[0]={center.x+5*std::cos(2.05f),center.y+5*std::sin(2.05f),91};layout.seats[1]={center.x-5*std::cos(2.05f),center.y-5*std::sin(2.05f),91};
Fight f{&boss,&tank,&adds,Phase::Ground,center.x,center.y,1,{&tank,&adds,&h1,&h2,&dps},{1,2,3,4,5}};
currentFight=&f;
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
// Recorded flight coordinates from the 2ac401b7 / 488fb392 local trial.
// The frozen floor endpoint must survive the entire native takeoff, then Air.
layout.center={-11143.363f,-1889.899f,91};
f.phase=Phase::Takeoff;boss.pos={-11142.700f,-1891.190f,92.250f};
partypos::Slot gather;check(TakeoffSlot(&dps,f,gather));
check(std::hypot(gather.x-GroundX,gather.y-GroundY)<.001f);
for(auto p:{G3D::Vector3{-11144.634f,-1884.760f,93.998f},
 G3D::Vector3{-11146.446f,-1878.739f,95.635f},G3D::Vector3{-11150.227f,-1866.171f,99.052f},
 G3D::Vector3{-11152.149f,-1859.776f,100.790f},G3D::Vector3{-11153.597f,-1854.963f,102.099f},
 G3D::Vector3{-11154.756f,-1851.112f,103.146f},G3D::Vector3{-11156.411f,-1856.485f,101.660f},
 G3D::Vector3{-11158.058f,-1862.774f,99.923f},G3D::Vector3{-11159.423f,-1867.984f,98.484f}}) {
 boss.pos=p;check(PointAllowed(&dps,f,{gather.x,gather.y,gather.z}));
 check(TakeoffSlot(&dps,f,slot)&&same(slot,gather));
 check(TakeoffSlot(&h1,f,slot)&&same(slot,gather));
}
f.phase=Phase::Air;boss.pos={-11160.130f,-1870.683f,97.739f};
tank.pos=adds.pos=h1.pos=h2.pos={gather.x,gather.y,gather.z};
check(TakeoffSlot(&dps,f,slot)&&same(slot,gather));
hazardFree=[gather](float x,float y){return std::hypot(x-gather.x,y-gather.y)>3;};
check(TakeoffSlot(&dps,f,slot)&&!same(slot,gather)&&hazardFree(slot.x,slot.y));
// cc3c1fc0 trial: both waves gather on the native endpoint, then clear on foot.
// Reuse the actual flight/collection coordinates; native map APIs remain doubles.
hazardFree=[](float,float){return true;};collected=true;dps.pos={gather.x,gather.y,gather.z};
Player bones[5]={{90,{-11160.381f,-1901.214f,91},&melee},
 {91,{-11160.979f,-1901.223f,91},&melee},{92,{-11163.871f,-1902.173f,91},&melee},
 {93,{-11163.114f,-1903.339f,91},&melee},{94,{-11162.010f,-1902.070f,91},&melee}};
for(auto& bone:bones){bone.entry=Skeleton;skeletons.push_back(&bone);}
adds.pos={-11160.641f,-1903.700f,91};
auto work=SkeletonWorkingPosition(&dps,f);
check(GroundGridSlot(&dps,f,layout,slot));
float separation=0;check(work.Allows({slot.x,slot.y,slot.z},&separation));check(separation>=17);
auto grid=FrozenGrid(&dps,f);partypos::Slot outside,shorter;bool foundOutside=false,foundShort=false;
for(auto const& cell:grid->points){auto p=cell.second;float distance=0;
 if(!work.Allows(p,&distance)||!PointAllowed(&dps,f,p))continue;
 if(std::hypot(p.x-boss.pos.x,p.y-boss.pos.y)>36 && distance>=17 && !foundOutside){outside={dps.guid,partypos::ROLE_RANGED,p.x,p.y,p.z};foundOutside=true;}
 if(distance>8 && distance<12 && !foundShort){shorter={dps.guid,partypos::ROLE_RANGED,p.x,p.y,p.z};foundShort=true;}
}
check(foundOutside&&foundShort);
hazardFree=[outside](float x,float y){return std::hypot(x-outside.x,y-outside.y)<.01f;};
check(GroundGridSlot(&dps,f,layout,slot)&&same(slot,outside));
hazardFree=[shorter](float x,float y){return std::hypot(x-shorter.x,y-shorter.y)<.01f;};
check(GroundGridSlot(&dps,f,layout,slot)&&same(slot,shorter));
// The original fixed separation ring would leave this narrow but safe case idle.
check(work.Allows({shorter.x,shorter.y,shorter.z}));
auto farBoss=boss.pos;boss.pos.y+=100;char const* failure="";
check(!PointAllowed(&dps,f,{shorter.x,shorter.y,shorter.z},&failure)&&!std::strcmp(failure,"range"));boss.pos=farBoss;
// Air does not inherit the dragon's ground melee exclusion. The add still does.
auto closeBoss=boss.pos;boss.pos={shorter.x+1,shorter.y,140};
auto previousCenter=layout.center;layout.center={shorter.x,shorter.y,shorter.z};
check(GroundGridSlot(&dps,f,layout,slot)&&same(slot,shorter));boss.pos=closeBoss;layout.center=previousCenter;
RejectedPoints rejected{{shorter.x,shorter.y}};check(!GroundGridSlot(&dps,f,layout,slot,&rejected));
// A completed seat uses actual spell range; candidate seats still reserve one
// yard for movement arrival. Reproduce the measured 34.787 -> 35.104 drift.
hazardFree=[](float,float){return true;};spreading=true;
dps.pos={shorter.x,shorter.y,shorter.z};layout.center=dps.pos;
skeletons.clear();bones[0].pos={dps.pos.x+34.787f,dps.pos.y,dps.pos.z};skeletons.push_back(&bones[0]);
work=SkeletonWorkingPosition(&dps,f);work.range.maximum=36;
check(work.Allows(dps.pos));check(work.Allows(dps.pos,nullptr,0));
bones[0].pos.x=dps.pos.x+35.104f;
check(!work.Allows(dps.pos));check(work.Allows(dps.pos,nullptr,0));
// The production hold obtains its actual range from the existing FSM adapter.
work.range.maximum=30;bones[0].pos.x=dps.pos.x+29.104f;
check(!work.Allows(dps.pos));check(CanHoldPosition(&dps,f,work));check(AllowsTarget(&dps,&bones[0]));
bones[0].pos.x=dps.pos.x+30.104f;check(!CanHoldPosition(&dps,f,work));check(!AllowsTarget(&dps,&bones[0]));
bones[0].pos.x=dps.pos.x+3;check(!CanHoldPosition(&dps,f,work));
bones[0].pos.x=dps.pos.x+20;
hazardFree=[](float,float){return false;};check(!CanHoldPosition(&dps,f,work));
hazardFree=[](float,float){return true;};spreading=false;check(!CanHoldPosition(&dps,f,work));
spreading=true;f.phase=Phase::Landing;check(!CanHoldPosition(&dps,f,work));
std::printf("PASS %u production ground slot/coverage stability checks; world APIs are doubles\n",checks);
}
'''
results={}
for name,body in {
    'production':code,
    'negative_landing_gather':code.replace('if (f.phase==Phase::Takeoff ||',
        'if (f.phase==Phase::Landing ||'),
    'negative_live_heading':code.replace('float const head=layout.head+float(layout.side)*M_PI_F;',
        'float const head=f.boss->GetOrientation();'),
    'negative_live_coverage':code.replace('return planning || Los(f.main,point,bot);','return Los(f.main,point,bot);'),
    'negative_retreat_melee':code.replace('bool const melee=!retreat &&','bool const melee='),
    'negative_moving_takeoff_range':code.replace(
        'std::hypot(point.x-GroundX,point.y-GroundY)<=LocalRadius',
        'std::hypot(point.x-f.boss->GetPositionX(),point.y-f.boss->GetPositionY())<=LocalRadius'),
    'negative_air_ground_radius':code.replace('Geometry::AirBarrageRange+bot->GetCombinedCombatReach(f.boss,false)-Geometry::SeatDeadZone','float(LocalRadius)'),
    'negative_air_ground_melee':code.replace('!Air(f) && (melee?distance<3.0f:', '(melee?distance<3.0f:'),
    'negative_fixed_separation':code.replace('float const minimum=clearance+margin;', 'float const minimum=range.minimum+margin;'),
    'negative_candidate_margin_for_hold':code.replace('work.Allows(point,nullptr,0.0f)','work.Allows(point)'),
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
