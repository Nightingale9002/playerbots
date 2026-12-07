#!/usr/bin/env python3
"""Exercise the production tick's route-failure feedback; world/movement calls are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir', type=Path)
args = ap.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-iteration-'))
out.mkdir(parents=True, exist_ok=True)
source = (root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
code = r'''
#include "playerbot/MovementPlanningTick.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <tuple>
#include <vector>
using uint32=unsigned;
using uint64=unsigned long long;
using ObjectGuid=unsigned;
namespace movementplanning=ai::movementplanning;
struct Group {unsigned id=0;unsigned GetId(){return id;}} group;
struct Native {unsigned GetScriptData(){return 1;}} native;
namespace G3D {struct Vector3 {float x,y,z;};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
enum class MovementOwner{Mechanic,Escape,Reaction};
struct MotionMaster {
 unsigned holds=0;
 struct MovementScope {MovementScope(MotionMaster&,MovementOwner){}};
 bool ReserveBotMovement(MovementOwner){return true;}
 unsigned GetCurrentMovementGeneratorType(){return 0;}
 bool OwnsBotMovement(MovementOwner){return false;}
 void HoldBotPosition(MovementOwner){++holds;}
};
struct Player {MotionMaster motion;bool casting=false;float x=0;unsigned guid=1;unsigned GetGUIDLow(){return guid;}
 unsigned GetInstanceId(){return 12;}unsigned GetMapId(){return 532;}
 unsigned GetObjectGuid(){return 17225;}Group* GetGroup(){return &group;}
 Native* AI(){return &native;}Player* GetVictim(){return nullptr;}
 float GetCombinedCombatReach(Player*,bool){return 11;}
 bool combat=false,reachable=true;bool IsInCombat(){return combat;}bool CanReachWithMeleeAttack(Player*){return reachable;}
 unsigned stops=0;void AttackStop(){++stops;}
 MotionMaster* GetMotionMaster(){return &motion;}bool IsMoving(){return false;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}void InterruptNonMeleeSpells(bool){casting=false;}
 float GetPositionX(){return x;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}};
struct PlayerbotAI {Player* bot;bool movable=true;Player* GetBot(){return bot;}
 bool CanMove(){return movable;}static bool IsHeal(Player*){return false;}};
bool safe=true,melee=false;
namespace partypos {bool SafeFromHazards(Player*,float,float){return safe;}struct Slot {unsigned guid=1,role=0;float x=0,y=0,z=0;};}
namespace spread {struct Point {float x,y,z;};}
namespace WorldTimer {unsigned now=10000;unsigned getMSTime(){return now;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log {void outError(char const*,...) {}}sLog;
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight {Player* boss=nullptr;Phase phase=Phase::Ground;Player* main=nullptr;
 float groundX=0,groundY=0;uint64 generation=1;} fight;
struct Geometry {static constexpr float MeleeMargin=1,SeatDeadZone=1.25f;};
struct GroundLayout {G3D::Vector3 center,seats[2];unsigned side=0;};
bool GroundPlan(Player*,Fight const&,GroundLayout&){return true;}
using RejectedPoints=std::set<std::pair<float,float>>;
Fight Find(Player*){return fight;}bool FreeToCollect(Player*,Fight const&){return false;}
bool GroundMelee(Player*,Fight const&){return melee;}
void Trace(Player*,Fight const&){}
bool Air(Fight const& f){return f.phase==Phase::Air;}
bool SpreadAfterBones(Player*,Fight const&){return false;}
bool pointAllowed=true;bool PointAllowed(Player*,Fight const&,G3D::Vector3,char const** = nullptr,bool=false,void const* = nullptr,float=0.0f){return pointAllowed;}
bool RouteAllowed(Player*,Movement::PointsArray const&){return true;}
std::vector<float> attempts;float successful=5;bool deferred=false;unsigned selections=0;
bool MakeSlot(Player*,Fight const&,partypos::Slot& slot,RejectedPoints const* rejected){
 assert(++selections<10); // A missing rejection feedback must terminate this regression.
 for(float x:{2.f,5.f,8.f})if(!rejected->count({x,0.f})){slot.x=x;return true;}
 return false;
}
namespace encounterposition {
bool MoveToPoint(Player*,spread::Point goal,std::function<bool(Movement::PointsArray const&)> const&,
 Player*,float,bool,char const** failure){
 attempts.push_back(goal.x);*failure=deferred?"planning-deferred":"hazard-route";
 return !deferred&&goal.x==successful;
}
}
'''+extract(source,'bool RetreatingVictim(')+extract(source,'bool CanHoldGround(')+extract(source, 'bool Tick(PlayerbotAI* ai,bool& moving,')+r'''
int main(){Player bot,boss;bot.x=18;PlayerbotAI ai{&bot};fight.boss=&boss;bool moving=false;
 auto reset=[&](){++group.id;attempts.clear();selections=0;successful=5;deferred=false;ai.movable=true;bot.casting=false;bot.motion.holds=bot.stops=0;safe=true;melee=false;boss.combat=false;pointAllowed=true;bot.reachable=true;fight.main=nullptr;fight.phase=Phase::Ground;};
 assert(Tick(&ai,moving,nullptr)&&moving);assert((attempts==std::vector<float>{2,5}));
 reset();successful=8;assert(Tick(&ai,moving,nullptr)&&moving);assert((attempts==std::vector<float>{2,5,8}));
 reset();successful=-1;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==3&&selections==4);
 reset();deferred=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==1&&selections==1);
 reset();ai.movable=false;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.empty());
 reset();bot.casting=true;assert(Tick(&ai,moving,nullptr)&&moving);assert(!bot.casting&&attempts.size()==2);
 reset();successful=-1;melee=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(bot.motion.holds==1&&bot.stops==1);
 reset();successful=-1;melee=true;safe=false;assert(Tick(&ai,moving,nullptr)&&!moving);assert(bot.motion.holds==0&&bot.stops==0);
 reset();boss.combat=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.empty()&&selections==0&&bot.motion.holds==1);
 reset();boss.combat=true;pointAllowed=false;assert(Tick(&ai,moving,nullptr)&&moving);assert(attempts.size()==2);
 reset();boss.combat=true;safe=false;assert(!CanHoldGround(&bot,fight));
 reset();boss.combat=true;melee=true;bot.reachable=false;assert(!CanHoldGround(&bot,fight));
 reset();boss.combat=true;fight.main=&bot;assert(!CanHoldGround(&bot,fight));
 reset();boss.combat=true;fight.phase=Phase::Landing;assert(!CanHoldGround(&bot,fight));
 // A failed route belongs to this member and expires exactly five seconds later.
 reset();WorldTimer::now=10000;successful=-1;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==3);
 WorldTimer::now=14999;selections=0;successful=2;
 assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==3);
 WorldTimer::now=15000;selections=0;
 assert(Tick(&ai,moving,nullptr)&&moving);assert(attempts.size()==4&&attempts.back()==2);
 // Rejections and the remembered goal must not leak to another member.
 reset();successful=-1;assert(Tick(&ai,moving,nullptr)&&!moving);
 Player other;other.x=18;other.guid=2;PlayerbotAI otherAi{&other};selections=0;successful=2;
 assert(Tick(&otherAi,moving,nullptr)&&moving);assert(attempts.size()==4&&attempts.back()==2);
 reset();safe=false;successful=5;assert(Tick(&ai,moving,nullptr)&&moving);
 boss.combat=true;selections=0;successful=2;
 assert(Tick(&otherAi,moving,nullptr)&&moving);assert(selections==1&&attempts.back()==2);
 std::puts("PASS production tick retries, isolates members, refreshes failed points after 5 seconds and preserves movement gates; world APIs are doubles");
}
'''
results = {}
for name, body in {
    'production': code,
    'negative_no_feedback': code.replace('rejected.emplace(slot.x,slot.y);', 'return true;'),
}.items():
    assert name == 'production' or body != code
    cpp, binary = out/(name+'.cpp'), out/name
    cpp.write_text(body)
    build = subprocess.run(['g++','-std=c++17','-I'+str(root),'-O1','-g','-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert not build.returncode, build.stderr
    run = subprocess.run([str(binary)],capture_output=True,text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
