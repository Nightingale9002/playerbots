#!/usr/bin/env python3
"""Exercise production bone-channel transition, ranged return admission and shared slow duty; world APIs are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
ap.add_argument('--negative-control',choices=('reset-on-plan','boss-before-adds','pin-collector','air-regather','reclaim-air-tank','resnap-air-tank','wait-skeleton-threat'))
args=ap.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-air-'))
out.mkdir(parents=True,exist_ok=True)
night=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
fsm=(root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <set>
#include <map>
#include <limits>
#include <mutex>
#include <cstdlib>
#include <cstring>
using uint32=unsigned;using uint64=unsigned long long;
unsigned releaseLogs=0,memberLogs=0;
struct Log {template<class... A>void outError(char const* fmt,A...){if(std::strstr(fmt,"COLLECT-RELEASE"))++releaseLogs;if(std::strstr(fmt,"COLLECT-MEMBER"))++memberLogs;}} sLog;
struct WorldTimer{static unsigned getMSTime(){return 1000;}};
struct ObjectGuid {unsigned value=0;bool operator!=(ObjectGuid b)const{return value!=b.value;}bool operator==(ObjectGuid b)const{return value==b.value;}};
struct Group {unsigned GetId(){return 1;}};
struct Native {unsigned wave=1;unsigned GetScriptData(){return wave<<8;}};
using RejectedPoints=std::set<std::pair<float,float>>;
constexpr unsigned Boss=17225,Skeleton=17261,CURRENT_CHANNELED_SPELL=1,SPELL_AURA_MOD_DECREASE_SPEED=2;
constexpr float M_PI_F=3.14159265359f;
namespace G3D {struct Vector3 {float x=0,y=0,z=91;Vector3()=default;Vector3(float x,float y,float z):x(x),y(y),z(z){}Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct Map{};
struct Player;
struct PlayerbotAI {bool melee=false;bool IsMelee(Player*){return melee;}static bool IsHeal(Player*);static bool IsTank(Player*);};
struct Player {unsigned guid=0,entry=0,mapId=532,spawner=777;bool sameMap=true;G3D::Vector3 pos;bool heal=false;PlayerbotAI ai;Map map;Player* channel=nullptr;Player* victim=nullptr;bool alive=true;bool IsAlive(){return alive;}bool channelSpell=false,rain=false;int slow=0;
Native native;Native* AI(){return &native;}ObjectGuid GetObjectGuid(){return {guid};}ObjectGuid GetSpawnerGuid(){return {spawner};}unsigned GetInstanceId(){return 15;}Group* GetGroup(){static Group g;return &g;}unsigned GetGUIDLow(){return guid;}unsigned GetEntry(){return entry;}unsigned GetMapId(){return mapId;}bool IsInMap(Player*){return sameMap;}
float GetPositionX(){return pos.x;}float GetPositionY(){return pos.y;}float GetPositionZ(){return pos.z;}
float GetDistance(Player* p){return std::hypot(pos.x-p->pos.x,pos.y-p->pos.y);}
PlayerbotAI* GetPlayerbotAI(){return &ai;}Map* GetMap(){return &map;}Player* GetVictim(){return victim;}
Player* GetChannelObject(){return channel;}void* GetCurrentSpell(unsigned){return channelSpell?this:nullptr;}
bool HasAura(unsigned){return rain;}
bool IsInCombat(){return true;}
float GetCombinedCombatReach(Player*,bool){return 3;}
bool CanReachWithMeleeAttack(Player* p){return std::hypot(pos.x-p->pos.x,pos.y-p->pos.y)<11;}
int GetMaxNegativeAuraModifier(unsigned){return slow;}};
using Unit=Player;
bool PlayerbotAI::IsHeal(Player* p){return p->heal;}
bool PlayerbotAI::IsTank(Player* p){return p->guid<=2;}
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight {Player* boss=nullptr;Player* main=nullptr;Player* adds=nullptr;Phase phase=Phase::Air;float groundX=0,groundY=0;std::vector<unsigned> roster;uint64 generation=1;} fight;
bool addsPresent=true,slotAllowed=true,talent=true,nightActive=true;
bool AddsPresent(Player*,Fight const&){return addsPresent;}bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
Fight Find(Player*){return fight;}
unsigned skeletonQueries=0;std::vector<Unit*> wave;std::vector<Unit*> LivingSkeletons(Fight const&){++skeletonQueries;return wave;}
using CreatureList=std::vector<Unit*>;
namespace dpsfsm {struct DamageRange {float minimum=15,maximum=36;};DamageRange RangedDamageRange(Player*,Unit*,bool){return {};}}
struct GroundLayout {G3D::Vector3 center;float head=0;unsigned side=0;G3D::Vector3 seats[2];bool seatValid[2]={false,false};};
bool GroundPlan(Player*,Fight const&,GroundLayout&){return true;}
namespace partypos {enum{ROLE_TANK,ROLE_HEALER,ROLE_MELEE,ROLE_RANGED};struct Slot{unsigned guid=0,role=0;float x=0,y=0,z=0;};
bool SafeFromHazards(Player*,float,float){return true;}
bool TerrainOK(Map*,float,float,float,float&){return true;}
bool PathLooksWalkable(Map*,float,float,float,float,float,float,bool=false){return true;}}
float SeatRadius(Player*,Fight const&){return 25;}float SeatBearing(Player*,Fight const&,float){return 0;}
bool PointAllowed(Player*,Fight const&,G3D::Vector3 const&,char const** = nullptr,bool=false,void const* = nullptr,float=0.0f){return slotAllowed;}
bool GroundGridSlot(Player* p,Fight const&,GroundLayout const&,partypos::Slot& s,RejectedPoints const* = nullptr){s.guid=p->guid;s.x=25;s.y=0;s.z=91;return slotAllowed;}
namespace nightbane {bool Airborne(Player*){return nightActive && Air(fight);}bool Handles(Player*,Player* u){return nightActive && u->entry==Skeleton;}}
struct BotMem {double role=-1;};struct Snapshot{Player* bot;Player* target;};
double TP(BotMem* m,char const*,double){return m->role;}
bool ScanSpellbookByName(Player*,char const*){return talent;}
'''
code+='\nbool TakeoffSlot(Player* p,Fight const&,partypos::Slot& s,RejectedPoints const* = nullptr){s.guid=p->guid;s.x=2;s.y=0;s.z=91;return true;}\nunsigned gridCalls=0;bool GridPointNear(Player*,Fight const&,G3D::Vector3 p,G3D::Vector3& out,bool=false,RejectedPoints const* = nullptr){++gridCalls;out={std::round(p.x),std::round(p.y),p.z};return true;}\n'
code+=movement_options_fixture(root)+'\n'+extract(night,'struct Geometry')
for marker in ('bool NativeSkeleton(', 'bool RetreatingVictim(', 'bool GroundMelee(', 'bool BonesFinished(', 'bool SkeletonsCollected(', 'bool ReleasedAirTank(', 'bool FreeToCollect(', 'bool SpreadAfterBones(', 'struct SkeletonWork', 'SkeletonWork SkeletonWorkingPosition(', 'bool MakeSlot(', 'bool Active(', 'bool SnapDestination(', 'Player* Owner(', 'bool CanHoldPosition(', 'bool AllowsTarget(', 'bool IgnoresThreat('):
    # Skip the MakeSlot forward declaration when extracting its body.
    start=night.index(marker,night.index('bool GroundGridSlot(')) if marker=='bool MakeSlot(' else night.index(marker)
    body=extract(night[start:],marker)
    if marker=='struct SkeletonWork':body+=';'
    if marker=='bool MakeSlot(':body=body.replace('RejectedPoints const* rejected)', 'RejectedPoints const* rejected=nullptr)')
    if args.negative_control=='reset-on-plan' and marker=='bool SkeletonsCollected(':
        for old,new in (
            ('struct Wave {ObjectGuid boss;uint32 wave=0;', 'struct Wave {ObjectGuid boss;uint64 generation=0;uint32 wave=0;'),
            ('state.boss!=f.boss->GetObjectGuid() || state.wave!=wave', 'state.boss!=f.boss->GetObjectGuid() || state.generation!=f.generation || state.wave!=wave'),
            ('state.wave=wave;state.ready=false;', 'state.wave=wave;state.generation=f.generation;state.ready=false;')):
            assert body.count(old)==1
            body=body.replace(old,new)
    if args.negative_control=='boss-before-adds' and marker=='bool AllowsTarget(':
        old='if (!PlayerbotAI::IsHeal(bot) && AddsPresent(bot,f)) return false;'
        assert body.count(old)==1
        body=body.replace(old,'// Negative control: restore the old boss admission.')
    if args.negative_control=='pin-collector' and marker=='bool FreeToCollect(':
        old='if ((f.phase==Phase::Landing || f.phase==Phase::Ground)'
        assert body.count(old)==1
        body=body.replace(old,'if (false && (f.phase==Phase::Landing || f.phase==Phase::Ground)')
    if args.negative_control=='air-regather' and marker=='bool MakeSlot(':
        old='f.phase==Phase::Takeoff || (f.phase==Phase::Air && !SpreadAfterBones(bot,f))'
        assert body.count(old)==1
        body=body.replace(old,'f.phase==Phase::Takeoff')
    if args.negative_control=='reclaim-air-tank' and marker=='bool FreeToCollect(':
        old='if (ReleasedAirTank(bot,f)) return true;'
        assert body.count(old)==1
        body=body.replace(old,'// Negative control: reclaim an empty air gather.')
    if args.negative_control=='resnap-air-tank' and marker=='bool SnapDestination(':
        old='if (ReleasedAirTank(bot,f)) {destination=requested;return true;}'
        assert body.count(old)==1
        body=body.replace(old,'// Negative control: snap a released tank endpoint.')
    if args.negative_control=='wait-skeleton-threat' and marker=='bool IgnoresThreat(':
        old='return NativeSkeleton(f,target) && SkeletonsCollected(bot,f);'
        assert body.count(old)==1
        body=body.replace(old,'return false;')
    code+='\n'+body
code+='\n'+extract(fsm,'bool FrostNeedsAoeSlow(')
code+=r'''
int main(){setenv("BOT_KARA_AUDIT","1",1);Player boss,tank,collector,dps,healer,melee,add;boss.guid=777;boss.entry=Boss;add.entry=Skeleton;
tank.guid=1;collector.guid=2;dps.guid=3;healer.guid=4;healer.heal=true;melee.guid=5;melee.ai.melee=true;
fight={&boss,&tank,&collector,Phase::Air,0,0,{1,2,3,4,5}};
unsigned checks=0;auto check=[&](bool b){++checks;assert(b);};partypos::Slot slot;
wave={&add};add.victim=&collector;
// Bone spawning and collection are separate gates. No target or phase guess
// may grant the post-collection exemption before the native channel finishes.
boss.channel=&tank;
for(auto p:{&tank,&collector}){addsPresent=false;check(!FreeToCollect(p,fight));check(Active(p));check(MakeSlot(p,fight,slot));}
check(!IgnoresThreat(&dps,&add));boss.channel=nullptr;
G3D::Vector3 request{7.25f,-3.125f,91},destination;
for(auto p:{&tank,&collector}){
    check(ReleasedAirTank(p,fight));check(FreeToCollect(p,fight));check(!Active(p));check(!MakeSlot(p,fight,slot));
    auto calls=gridCalls;check(SnapDestination(p,request,destination));check(gridCalls==calls);
    check(destination.x==request.x&&destination.y==request.y&&destination.z==request.z);
}
check(!ReleasedAirTank(&dps,fight));check(SnapDestination(&dps,request,destination));check(destination.x!=request.x);
fight.phase=Phase::Landing;check(!ReleasedAirTank(&tank,fight));check(Active(&tank));check(MakeSlot(&tank,fight,slot));
check(SnapDestination(&tank,request,destination));check(destination.x!=request.x);fight.phase=Phase::Air;
addsPresent=false;check(!SpreadAfterBones(&dps,fight));check(MakeSlot(&dps,fight,slot));check(std::hypot(slot.x,slot.y)<3);
addsPresent=true;boss.channel=&healer;check(!AllowsTarget(&dps,&add));check(!AllowsTarget(&melee,&add));check(!FreeToCollect(&melee,fight));check(AllowsTarget(&collector,&add));check(!SpreadAfterBones(&dps,fight));check(MakeSlot(&dps,fight,slot));check(std::hypot(slot.x,slot.y)<3);
boss.channel=nullptr;boss.channelSpell=true;check(!SpreadAfterBones(&dps,fight));
boss.channelSpell=false;boss.rain=true;check(!SpreadAfterBones(&dps,fight));boss.rain=false;
Player leak;leak.entry=Skeleton;leak.victim=&healer;leak.pos.x=50;wave.push_back(&leak);check(!SkeletonsCollected(&dps,fight));check(!SpreadAfterBones(&dps,fight));check(!AllowsTarget(&dps,&add));leak.pos.x=0;check(!SkeletonsCollected(&dps,fight));leak.victim=&tank;check(!SkeletonsCollected(&dps,fight));leak.victim=&collector;leak.pos.x=12;check(!SkeletonsCollected(&dps,fight));leak.pos.x=10.5;check(SkeletonsCollected(&dps,fight));check(SpreadAfterBones(&dps,fight));check(!AllowsTarget(&dps,&add));leak.victim=nullptr;check(SkeletonsCollected(&dps,fight));leak.victim=&tank;check(SkeletonsCollected(&dps,fight));
check(IgnoresThreat(&dps,&add));check(IgnoresThreat(&dps,&leak));check(!IgnoresThreat(&dps,&boss));
auto queriesAfterCollection=skeletonQueries;
for(unsigned i=0;i<100;++i){assert(IgnoresThreat(&dps,&add));assert(IgnoresThreat(&melee,&leak));}
check(skeletonQueries==queriesAfterCollection); // Public threat probes reuse the ready latch, without another spatial scan.
check(!IgnoresThreat(nullptr,&add));check(!IgnoresThreat(&dps,nullptr));
add.spawner=888;check(!IgnoresThreat(&dps,&add));add.spawner=777;
add.mapId=1;check(!IgnoresThreat(&dps,&add));add.mapId=532;
add.sameMap=false;check(!IgnoresThreat(&dps,&add));add.sameMap=true;
add.alive=false;check(!IgnoresThreat(&dps,&add));add.alive=true;
check(SpreadAfterBones(&dps,fight));check(MakeSlot(&dps,fight,slot));check(slot.x==25);
check(!AllowsTarget(&dps,&add));dps.pos.x=25;check(AllowsTarget(&dps,&add));
add.victim=&dps;check(SkeletonsCollected(&dps,fight));check(IgnoresThreat(&dps,&add));check(AllowsTarget(&dps,&add));add.victim=&collector; // Later OT does not reset the wave release.
check(releaseLogs==1&&memberLogs==2); // One receipt with every living skeleton, no repeated ready receipt.
++fight.generation;add.victim=&healer;check(SkeletonsCollected(&dps,fight));check(AllowsTarget(&dps,&add));add.victim=&collector;
++boss.native.wave;add.victim=&healer;check(!SkeletonsCollected(&dps,fight));check(!IgnoresThreat(&dps,&add));check(!AllowsTarget(&dps,&add));add.victim=&collector;leak.victim=&collector;check(SkeletonsCollected(&dps,fight));check(AllowsTarget(&dps,&add));
slotAllowed=false;check(!AllowsTarget(&dps,&add));slotAllowed=true;
check(!SpreadAfterBones(&collector,fight));check(!SpreadAfterBones(&tank,fight));check(!SpreadAfterBones(&healer,fight));
check(FreeToCollect(&melee,fight));check(AllowsTarget(&melee,&add));check(AllowsTarget(&collector,&add));
check(FreeToCollect(&tank,fight));check(!MakeSlot(&tank,fight,slot));
check(Owner(&tank,&add)==&collector);add.victim=&collector;check(Owner(&tank,&add)==&collector);
add.victim=&healer;check(Owner(&tank,&add)==&collector);check(Owner(&collector,&add)==&collector);
add.victim=&dps;check(Owner(&collector,&add)==&collector);add.victim=&tank;check(Owner(&collector,&add)==&collector);
check(Owner(&tank,&boss)==&tank);check(Owner(&tank,nullptr)==nullptr);
fight.phase=Phase::Landing;++fight.generation;check(Owner(&tank,&add)==&collector);check(!FreeToCollect(&tank,fight));
check(SkeletonsCollected(&dps,fight));check(releaseLogs==2&&memberLogs==4);
// Landing changes movement to future ground seats, without banning skeleton damage.
check(AllowsTarget(&dps,&add));check(AllowsTarget(&melee,&add));check(AllowsTarget(&healer,&add));
check(MakeSlot(&dps,fight,slot)&&slot.x==25);check(MakeSlot(&healer,fight,slot)&&slot.x==25);
check(FreeToCollect(&collector,fight));check(FreeToCollect(&melee,fight));check(!FreeToCollect(&dps,fight));
boss.victim=&melee;check(!FreeToCollect(&melee,fight));boss.victim=&collector;check(!FreeToCollect(&collector,fight));boss.victim=&tank;
// Once released, a later OT during landing must not close the wave again.
add.victim=&healer;check(AllowsTarget(&dps,&add));check(IgnoresThreat(&dps,&add));add.victim=&collector;
fight.phase=Phase::Ground;++fight.generation;check(SkeletonsCollected(&dps,fight));
check(AllowsTarget(&dps,&add));check(IgnoresThreat(&dps,&add));check(AllowsTarget(&melee,&add));check(!AllowsTarget(&dps,&boss));check(!AllowsTarget(&melee,&boss));check(!AllowsTarget(&collector,&boss));check(AllowsTarget(&tank,&boss));
check(FreeToCollect(&collector,fight));check(FreeToCollect(&melee,fight));check(!FreeToCollect(&tank,fight));
addsPresent=false;check(AllowsTarget(&dps,&boss));check(AllowsTarget(&melee,&boss));check(AllowsTarget(&collector,&boss));check(!FreeToCollect(&collector,fight));check(!FreeToCollect(&melee,fight));addsPresent=true;
// A new wave cannot inherit readiness; late collection must still satisfy every member.
fight.phase=Phase::Air;++boss.native.wave;++fight.generation;add.victim=&healer;check(!SkeletonsCollected(&dps,fight));
fight.phase=Phase::Landing;++fight.generation;check(!AllowsTarget(&dps,&add));add.victim=&collector;check(AllowsTarget(&dps,&add));check(releaseLogs==3&&memberLogs==6);
// Native wave zero is observed during prep, without relying on a skeleton target.
fight.phase=Phase::Intro;boss.native.wave=0;check(!FreeToCollect(&dps,fight));fight.phase=Phase::Air;boss.native.wave=1;add.victim=&healer;check(!SkeletonsCollected(&dps,fight));add.victim=&collector;check(SkeletonsCollected(&dps,fight));check(releaseLogs==4&&memberLogs==8);
fight.phase=Phase::Air;
check(MakeSlot(&healer,fight,slot));check(std::hypot(slot.x,slot.y)<3);
fight.phase=Phase::Takeoff;check(!SpreadAfterBones(&dps,fight));
// Both tanks must gather during takeoff, even if an old skeleton is still present.
for(auto p:{&tank,&collector,&dps,&healer,&melee}){check(!FreeToCollect(p,fight));check(MakeSlot(p,fight,slot)&&slot.x==2);}
check(!AllowsTarget(&dps,&add));
fight.phase=Phase::Landing;check(!SpreadAfterBones(&dps,fight));
fight.phase=Phase::Ground;check(!SpreadAfterBones(&dps,fight));fight.phase=Phase::Air;
BotMem mem;Snapshot s{&dps,&add};check(FrostNeedsAoeSlow(&mem,s));
mem.role=0;check(!FrostNeedsAoeSlow(&mem,s));mem.role=-1;talent=false;check(!FrostNeedsAoeSlow(&mem,s));talent=true;
add.slow=-50;check(!FrostNeedsAoeSlow(&mem,s));add.slow=0;
nightActive=false;check(!FrostNeedsAoeSlow(&mem,s));add.victim=&dps;check(FrostNeedsAoeSlow(&mem,s));add.victim=nullptr;
mem.role=1;check(FrostNeedsAoeSlow(&mem,s));
std::printf("PASS %u production air-spread/return/slow-duty checks; world APIs are doubles\n",checks);
}
'''
(out/'air.cpp').write_text(code)
r=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(out/'air.cpp'),'-o',str(out/'air')],capture_output=True,text=True)
assert not r.returncode,r.stderr
r=subprocess.run([str(out/'air')],capture_output=True,text=True)
(out/'REGRESSION.json').write_text(json.dumps(dict(returncode=r.returncode,output=r.stdout+r.stderr,scope=__doc__),indent=2))
if args.negative_control:
    assert r.returncode!=0,'negative control unexpectedly passed'
    print('PASS negative control '+args.negative_control+' reproduced the regression')
else:
    assert not r.returncode,r.stdout+r.stderr
print(r.stdout,end='')
