#!/usr/bin/env python3
"""Production Nightbane escape/ordinary admission; map, unit and coverage doubles."""
from pathlib import Path
import argparse,json,subprocess,tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir',type=Path)
args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-escape-'))
out.mkdir(parents=True,exist_ok=True)
source=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
// This world double translates the native landing floor to the origin.
constexpr float LocalRadius=36,M_PI_F=3.14159265359f,GroundX=0,GroundY=0;
constexpr unsigned Skeleton=17261;
namespace G3D {struct Vector3 {float x,y,z;};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
enum class MovementOwner{Ordinary,Escape};
struct Motion {MovementOwner owner=MovementOwner::Ordinary;MovementOwner RequestedBotMovementOwner(){return owner;}};
struct Map {bool visible=true;bool IsInLineOfSight(float,float,float,float,float,float,bool){return visible;}};
struct PlayerbotAI;
struct Player {Map* map;Motion motion;G3D::Vector3 p{0,0,91};Player* victim=nullptr;float orientation=0;bool combat=true;
bool IsInCombat(){return combat;}Map* GetMap(){return map;}Motion* GetMotionMaster(){return &motion;}
float GetPositionX(){return p.x;}float GetPositionY(){return p.y;}float GetPositionZ(){return p.z;}
float GetCollisionHeight(){return 2;}float GetOrientation(){return orientation;}Player* GetVictim(){return victim;}
float GetCombinedCombatReach(Player*,bool){return 11;}PlayerbotAI* GetPlayerbotAI(){return nullptr;}};
struct PlayerbotAI {static bool IsHeal(Player*){return false;}bool IsMelee(Player*){return false;}};
using Unit=Player;
enum class Phase{Ground,Air,Takeoff,Intro,Landing};
struct Fight {Player* boss;Player* main;Player* adds;Phase phase=Phase::Ground;float groundX=0,groundY=0;} fight;
struct GroundLayout {G3D::Vector3 center{0,0,91};float head=0;unsigned side=0;};
bool covered=true,layout=true;
using HealingSlots=std::vector<int>;
bool GroundPlan(Player*,Fight const&,GroundLayout&){return layout;}
bool Covered(Player*,Fight const&,G3D::Vector3 const&,bool,HealingSlots const*){return covered;}
Fight Find(Player*){return fight;}
bool Air(Fight const& f){return f.phase==Phase::Air;}
'''
code=code.replace('bool IsInCombat(){return combat;}', 'unsigned GetEntry(){return 17225;}bool IsInCombat(){return combat;}')
code+='\n'+extract(source,'bool RetreatingVictim(')
code+=movement_options_fixture(root)+'\n'+extract(source,'struct Geometry')
code+='\n'+extract(source,'bool PointAllowed(')+'\n'+extract(source,'bool RouteAllowed(')
code+=r'''
int main(){Map map;Player boss{&map},tank{&map},adds{&map},dps{&map};
fight={&boss,&tank,&adds};boss.victim=&tank;
unsigned checks=0;auto check=[&](bool ok){++checks;if(!ok)std::fprintf(stderr,"failed check %u\n",checks);assert(ok);};
Movement::PointsArray safe{{0,0,91},{0,25,91}};
check(RouteAllowed(&dps,safe));
map.visible=false;check(!RouteAllowed(&dps,safe));
dps.motion.owner=MovementOwner::Escape;check(RouteAllowed(&dps,safe));
covered=false;check(RouteAllowed(&dps,safe));
dps.motion.owner=MovementOwner::Ordinary;check(!RouteAllowed(&dps,safe));
map.visible=true;check(!RouteAllowed(&dps,safe));
covered=true;check(RouteAllowed(&dps,safe));
// The head/tail axis is the tank's business: no heading test vetoes a point.
for (float heading:{0.0f,M_PI_F/2,M_PI_F,1.5f*M_PI_F}) {
 boss.orientation=heading;
 for (auto victim:{&tank,&dps,static_cast<Player*>(nullptr)}) {
  boss.victim=victim;check(RouteAllowed(&dps,safe));
  check(!RouteAllowed(&dps,{{0,0,91},{25,0,91}}));
 }
}
boss.orientation=0;boss.victim=&tank;
dps.motion.owner=MovementOwner::Escape;
check(!RouteAllowed(&dps,{{0,0,91},{0,37,91}}));
check(!RouteAllowed(&dps,{{0,0,91},{0,25,95}}));
check(!RouteAllowed(&dps,{{0,0,91},{25,0,91}}));
check(!RouteAllowed(&dps,{}));
layout=false;check(!RouteAllowed(&dps,safe));layout=true;
// A bad intermediate coverage/range point never vetoes a safe final flank.
check(RouteAllowed(&dps,{{0,0,91},{0,50,91},{0,25,91}}));
// The tank remains independent of DPS/coverage and live heading.
tank.motion.owner=MovementOwner::Escape;covered=false;map.visible=false;
check(RouteAllowed(&tank,{{0,0,91},{5,0,91}}));
tank.motion.owner=MovementOwner::Ordinary;check(!RouteAllowed(&tank,{{0,0,91},{5,0,91}}));
// Before every landing, the future floor LOS and planned radial axis apply.
covered=true;map.visible=true;boss.p={0,0,150};dps.motion.owner=MovementOwner::Ordinary;
for (auto phase:{Phase::Intro,Phase::Landing}) {
 fight.phase=phase;dps.combat=false;
 check(RouteAllowed(&dps,safe));
 check(!RouteAllowed(&dps,{{0,0,91},{25,0,91}}));
 map.visible=false;check(!RouteAllowed(&dps,safe));map.visible=true;
}
// Takeoff gathers regardless of ground-facing/coverage; landing has no such bypass.
fight.phase=Phase::Takeoff;map.visible=false;covered=false;boss.p={0,0,150};
check(RouteAllowed(&dps,{{0,0,91},{25,0,91}}));
check(!RouteAllowed(&dps,{{0,0,91},{37,0,91}}));map.visible=true;covered=true;
// Combat persists during native landing. A moving flight origin must not erase
// safe floor slots; the same endpoint range still rejects a distant floor goal.
boss.p={0,100,150};dps.combat=true;
for (auto phase:{Phase::Intro,Phase::Landing}) {
 fight.phase=phase;
 check(RouteAllowed(&dps,safe));
 check(!RouteAllowed(&dps,{{0,0,91},{0,37,91}}));
}
// The exception ends with landing: live air/ground combat retains its range.
fight.phase=Phase::Air;check(!RouteAllowed(&dps,safe));
fight.phase=Phase::Ground;check(!RouteAllowed(&dps,safe));
boss.p={0,0,91};boss.combat=false;fight.phase=Phase::Ground;
check(RouteAllowed(&dps,safe));check(!RouteAllowed(&dps,{{0,0,91},{25,0,91}}));
std::printf("PASS %u production escape/ordinary admission checks; World and LOS are doubles\n",checks);}
'''
cpp=out/'escape.cpp';cpp.write_text(code)
binary=out/'escape'
build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
assert not build.returncode,build.stderr
run=subprocess.run([str(binary)],capture_output=True,text=True)
(out/'REGRESSION.json').write_text(json.dumps(dict(returncode=run.returncode,output=run.stdout+run.stderr,scope=__doc__),indent=2))
assert not run.returncode,run.stdout+run.stderr
print(run.stdout,end='')
