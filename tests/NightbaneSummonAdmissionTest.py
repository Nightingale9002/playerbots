#!/usr/bin/env python3
"""Run production summon ownership and idle-obstacle collection; world APIs are doubles."""
from pathlib import Path
import argparse,json,subprocess,tempfile
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
ap.add_argument('--negative-control',action='store_true')
args=ap.parse_args()
module=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-summons-'))
out.mkdir(parents=True,exist_ok=True)
(out/'Common.h').write_text('#pragma once\nusing uint32=unsigned;using uint64=unsigned long long;\n')
night=(module/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
safety=(module/'playerbot/PullbackSafety.cpp').read_text()
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <list>
#include <set>
#include <vector>
struct ObjectGuid {unsigned value=0;unsigned long long GetRawValue()const{return value;}
bool operator==(ObjectGuid b)const{return value==b.value;}bool operator<(ObjectGuid b)const{return value<b.value;}};
namespace G3D {struct Vector3 {float x=0,y=0,z=0;Vector3 operator-(Vector3 p)const{return {x-p.x,y-p.y,z-p.z};}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct Player;struct Unit;
struct SpawnManager {unsigned GetGroupIdForObject(ObjectGuid){return 0;}};
struct Map {SpawnManager spawns;SpawnManager& GetSpawnManager(){return spawns;}} map;
struct PlayerbotAI{} fixtureAI;
struct Unit {unsigned entry=1,guid=0,spawner=0,instance=1,mapId=532;float x=0,y=0,z=0;
bool alive=true,world=true,combat=false,engaged=false;Map* mapPtr=&map;
unsigned GetEntry(){return entry;}unsigned GetMapId(){return mapId;}
ObjectGuid GetObjectGuid(){return {guid};}ObjectGuid GetSpawnerGuid(){return {spawner};}
float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
bool IsInCombat(){return combat;}bool IsInWorld(){return world;}bool IsAlive(){return alive;}bool IsCreature(){return true;}
bool IsInMap(Unit* u){return mapPtr==u->mapPtr&&instance==u->instance;}
bool IsWithinDist3d(float px,float py,float pz,float r){return std::hypot(std::hypot(x-px,y-py),z-pz)<=r;}
bool IsWithinDistInMap(Unit* u,float r){return IsInMap(u)&&IsWithinDist3d(u->x,u->y,u->z,r);}
float GetAttackDistance(Player*){return 13;}};
using WorldObject=Unit;
struct Player:Unit {PlayerbotAI* GetPlayerbotAI(){return &fixtureAI;}bool CanAttack(Unit*){return true;}Map* GetMap(){return mapPtr;}};
std::list<Unit*> nearby;
unsigned scans=0,finds=0;
namespace MaNGOS {template<class C>struct UnitListSearcher {std::list<Unit*>& result;C& check;
UnitListSearcher(std::list<Unit*>& r,C& c):result(r),check(c){}void Visit(Unit* u){if(check(u))result.push_back(u);}};}
namespace Cell {template<class S>void VisitAllObjects(float,float,Map*,S& s,float){++scans;for(Unit* u:nearby)s.Visit(u);}}
struct {bool combatMoveSafetyEnabled=true;float combatMoveSafetyMargin=5;} sPlayerbotAIConfig;
namespace ai {
namespace partypos {bool EngagedByParty(Player*,Unit* u){return u->engaged;}}
namespace kargath {bool Active(Player*){return false;}}
namespace akilzon {bool GauntletTankAdvance(Player*){return false;}bool GauntletRangedPosition(Player*){return false;}
bool GauntletPermitsPull(Player*,Unit*){return false;}}
namespace nightbane {constexpr unsigned Boss=17225,Skeleton=17261;Unit* boss=nullptr;
struct Fight{Unit* boss;};Fight Find(Player*){++finds;return {boss};}
'''
for marker in ('bool NativeSkeleton(', 'bool IsSummonedSkeleton(', 'bool Handles('):
    code+='\n'+extract(night,marker)
code+='\n}}\n#include "'+(module/'playerbot/PullbackSafety.h').as_posix()+'"\nnamespace ai::pullback {\n'
code+=r'''
Point At(Unit* u){return {u->x,u->y,u->z};}
float Distance(Point a,Point b){return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z);}
bool NeedsAggroClearance(Unit*){return true;}
bool PermittedIdleHostile(Player*,Unit*){return false;}
Unit* AdmittedApproachTarget(Player*){return nullptr;}
'''
obstacles=extract(safety,'std::vector<Obstacle> LiveObstacles(')
if args.negative_control:
    old='if (nightbane::IsSummonedSkeleton(bot, unit)) continue;'
    assert old in obstacles
    obstacles=obstacles.replace(old,'// Negative control: restore idle skeleton exclusion failure.')
code+='\n'+obstacles+r'''
}
int main(){using namespace ai;Player bot;bot.combat=true;Unit boss,skeleton;
boss.entry=17225;boss.guid=100;boss.x=100;boss.combat=true;nightbane::boss=&boss;
skeleton.entry=17261;skeleton.guid=200;skeleton.spawner=boss.guid;nearby={&skeleton};
unsigned checks=0;auto check=[&](bool ok){++checks;assert(ok);};
auto blocked=[&](){return !pullback::Clear({0,0,0},pullback::LiveObstacles(&bot));};
check(nightbane::Handles(&bot,&skeleton));check(!skeleton.combat);check(!blocked());
Movement::PointsArray path{{0,0,0},{20,0,0},{40,0,0}};finds=0;
check(pullback::LiveObstacles(&bot,&path).empty());check(finds==1); // GUID dedup across bounded route scans.
skeleton.spawner=0;check(blocked());check(!nightbane::Handles(&bot,&skeleton));
skeleton.spawner=boss.guid;skeleton.entry=1;check(blocked());
skeleton.entry=17261;boss.combat=false;check(blocked());
boss.x=0;nearby={&boss};check(blocked()); // Never exempt an unopened Boss.
boss.x=100;boss.combat=true;nearby={&skeleton};skeleton.instance=2;
check(!nightbane::IsSummonedSkeleton(&bot,&skeleton));check(!nightbane::Handles(&bot,&skeleton));
skeleton.instance=1;skeleton.mapId=530;check(!nightbane::IsSummonedSkeleton(&bot,&skeleton));
skeleton.mapId=532;nightbane::boss=nullptr;check(blocked());
nightbane::boss=&boss;skeleton.engaged=true;skeleton.spawner=0;skeleton.x=99;
check(nightbane::Handles(&bot,&skeleton)); // Preserve existing engaged fallback.
std::printf("PASS %u native-summon/idle-obstacle checks; world APIs are doubles\n",checks);
}
'''
(out/'summons.cpp').write_text(code)
build=subprocess.run(['g++','-std=c++17','-O1','-g','-no-pie','-fsanitize=address,undefined',
                      '-I'+str(out),str(out/'summons.cpp'),'-o',str(out/'summons')],capture_output=True,text=True)
assert build.returncode==0,build.stderr
run=subprocess.run([str(out/'summons')],capture_output=True,text=True)
(out/'REGRESSION.json').write_text(json.dumps(dict(rc=run.returncode,output=run.stdout+run.stderr,scope=__doc__),indent=2))
assert (run.returncode!=0)==args.negative_control,run.stdout+run.stderr
print('PASS negative control restored the idle-blocking failure' if args.negative_control else run.stdout,end='\n')
