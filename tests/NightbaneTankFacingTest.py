#!/usr/bin/env python3
"""Run the real Nightbane tick's tank-return action ownership; movement APIs are doubles."""
from pathlib import Path
import argparse,json,subprocess,tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir',type=Path)
args=parser.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-tank-facing-'))
out.mkdir(parents=True,exist_ok=True)
source=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
dispatcher=(root/'playerbot/EncounterPositioning.h').read_text()
assert 'nightbane::Tick(ai, nightbaneMoving, &result.consumesTick)' in dispatcher
code=r'''
#include "playerbot/MovementPlanningTick.h"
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
namespace G3D {struct Vector3 {float x=0,y=0,z=0;};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
enum class MovementOwner {Mechanic,BossMechanic,Escape,Reaction};
struct MotionMaster {
 bool reserve=true;unsigned holds=0;
 struct MovementScope {MovementScope(MotionMaster&,MovementOwner){}};
 bool ReserveBotMovement(MovementOwner){return reserve;}
 unsigned GetCurrentMovementGeneratorType(){return 0;}
 bool OwnsBotMovement(MovementOwner){return false;}
 void HoldBotPosition(MovementOwner){++holds;}
 void StopOwnedBotMovement(MovementOwner){}
};
struct Player {
 struct Spline {bool Finalized(){return false;}} spline;Spline* movespline=&spline;
 MotionMaster motion;float x=0,y=0;bool combat=true,casting=false;
 unsigned guid=24;unsigned GetGUIDLow(){return guid;}MotionMaster* GetMotionMaster(){return &motion;}
 unsigned GetInstanceId(){return 12;}unsigned GetMapId(){return 532;}
 unsigned GetObjectGuid(){return 17225;}Group* GetGroup(){return &group;}
 Player* victim=nullptr;Native* AI(){return &native;}Player* GetVictim(){return victim;}
 bool IsInCombat(){return combat;}bool IsMoving(){return false;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 void InterruptNonMeleeSpells(bool){casting=false;}void AttackStop(){}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return 0;}
};
struct PlayerbotAI {Player* bot;bool movable=true;Player* GetBot(){return bot;}
 bool CanMove(){return movable;}static bool IsHeal(Player*){return false;}};
enum class Phase {Intro,Ground,Takeoff,Air,Landing};
struct Fight {Player* boss=nullptr;Player* main=nullptr;Phase phase=Phase::Ground;
 float groundX=0,groundY=0;uint64 generation=1;} fight;
struct GroundLayout {G3D::Vector3 center,seats[2];unsigned side=0;};
float tankSeat=5;
bool GroundPlan(Player*,Fight const&,GroundLayout& out){out.seats[0].x=tankSeat;return true;}
using RejectedPoints=std::set<std::pair<float,float>>;
bool collecting=false,slotAvailable=true,holding=false,deferred=false,route=true,spreading=false;
unsigned routes=0;float lastGoal=0;
Fight Find(Player*){return fight;}bool FreeToCollect(Player*,Fight const&){return collecting;}
void Trace(Player*,Fight const&){}
struct SkeletonWork {bool Allows(G3D::Vector3 const&)const{return true;}};
SkeletonWork SkeletonWorkingPosition(Player*,Fight const&){return {};}
bool CanHoldPosition(Player*,Fight const&,SkeletonWork const&){return holding;}
bool GroundMelee(Player*,Fight const&){return false;}
bool Air(Fight const& f){return f.phase==Phase::Air||f.phase==Phase::Takeoff;}
bool SpreadAfterBones(Player*,Fight const&){return spreading;}
bool PointAllowed(Player*,Fight const&,G3D::Vector3){return true;}
bool RouteAllowed(Player*,Movement::PointsArray const&){return true;}
namespace partypos {
bool safe=true;
struct Slot {float x=5,y=0,z=0;};bool SafeFromHazards(Player*,float,float){return safe;}
}
bool MakeSlot(Player* p,Fight const& f,partypos::Slot& slot,RejectedPoints const* rejected){slot.x=p==f.main?tankSeat:Air(f)&&!spreading?2:25;return slotAvailable&&rejected->empty();}
namespace spread {struct Point {float x,y,z;};}
namespace encounterposition {
void InterruptSlotCast(PlayerbotAI*,Player* bot){bot->InterruptNonMeleeSpells(false);}
bool MoveToPoint(Player*,spread::Point goal,std::function<bool(Movement::PointsArray const&)> const&,
 Player*,float,bool,char const** failure){++routes;lastGoal=goal.x;if(deferred || !ai::movementplanning::Frame::Allowed()){*failure="planning-deferred";return false;}
 if(!route){*failure="hazard-route";return false;}return true;}
}
namespace WorldTimer {unsigned getMSTime(){return 10000;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log {void outError(char const*,...) {}}sLog;
'''
code+=movement_options_fixture(root)+'\n'+extract(source,'struct Geometry')
code+='\n'+extract(source,'bool RetreatingVictim(')+extract(source,'bool Tick(PlayerbotAI* ai,bool& moving,')
code+='''
namespace nightbane {using ::Tick;}
struct Result {bool ownsPosition=false,allowsSupport=false,movementHandled=false,consumesTick=false;};
Result Dispatch(PlayerbotAI* ai){Result result;bool nightbaneMoving=false;
'''+extract(dispatcher,'if (nightbane::Tick(ai, nightbaneMoving,')+'\nreturn result;}\n'
code+=r'''
int main(){
 Player tank,boss,other;PlayerbotAI ai{&tank};bool moving=false,hold=false;
 unsigned checks=0;auto check=[&](bool ok,char const* name){++checks;if(!ok){std::fprintf(stderr,"failed %u: %s\n",checks,name);std::exit(1);}};
 auto reset=[&](){++group.id;tank=Player{};boss=Player{};other=Player{};other.guid=95;tankSeat=5;lastGoal=0;ai.movable=true;fight={&boss,&tank,Phase::Ground};
  collecting=spreading=false;slotAvailable=true;holding=deferred=false;route=true;routes=0;moving=hold=false;partypos::safe=true;};
 reset();check(Tick(&ai,moving,&hold)&&moving&&hold,"main tank return owns the action frame");
 // Model only the observed dispatcher consequence: later autonomous work calls
 // StopMoving. The complete native Update/Boss-return gate runs in FsmDispatchTest.
 unsigned stops=0;if(!hold)++stops;
 check(stops==0,"autonomous stop is skipped after tank route launch");
 deferred=true;moving=true;check(Tick(&ai,moving,&hold)&&!moving&&hold,"deferred planning still protects the unfinished return");
 check(routes==2,"existing movement executor retains ownership of requests");
 reset();tank.x=5-1.0f;hold=true;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold&&tank.motion.holds==1,"arrival releases action ownership at existing tolerance");
 reset();tank.x=5-1.001f;check(Tick(&ai,moving,&hold)&&moving&&hold,"outside common one-yard arrival tolerance keeps tank return exclusive");
 reset();ai.movable=false;check(Tick(&ai,moving,&hold)&&!moving&&hold&&routes==0,"native movement control is respected");
 reset();slotAvailable=false;check(Tick(&ai,moving,&hold)&&!moving&&hold,"missing slot does not release an unfinished tank return");
 reset();route=false;check(Tick(&ai,moving,&hold)&&!moving&&hold,"route failure does not release tank ownership");
 reset();tank.motion.reserve=false;check(Tick(&ai,moving,&hold)&&!moving&&hold&&routes==0,"shared movement ownership is respected");
 for(auto phase:{Phase::Intro,Phase::Takeoff,Phase::Air,Phase::Landing}) {
  reset();fight.phase=phase;check(Tick(&ai,moving,&hold)&&moving&&(hold==Air(fight)),"air positioning protects movement until arrival");
 }
 reset();fight.phase=Phase::Takeoff;tank.x=5;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold,"arrival releases actions during takeoff");
 reset();fight.main=&other;fight.phase=Phase::Air;
 check(Tick(&ai,moving,&hold)&&moving&&hold,"air gather protects a non-tank from autonomous stops");
 check(lastGoal==2,"air movement selects the gather goal");
 spreading=true;
 check(Tick(&ai,moving,&hold)&&moving&&lastGoal==25,"collection release discards the cached gather goal immediately");
 reset();fight.main=&other;check(Tick(&ai,moving,&hold)&&moving&&!hold,"other players retain support actions during movement");
 reset();boss.combat=false;check(Tick(&ai,moving,&hold)&&moving&&!hold,"prepull remains ordinary positioning");
 reset();holding=true;fight.main=&other;hold=true;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold,"safe holding of other members remains unchanged");
 reset();fight.boss=nullptr;hold=moving=true;check(!Tick(&ai,moving,&hold)&&!moving&&!hold,"absent encounter clears output flags");
 reset();collecting=true;hold=true;check(!Tick(&ai,moving,&hold)&&!hold,"collection remains with its existing executor");
 reset();check(Tick(&ai,moving,nullptr)&&moving,"existing two-output callers retain positioning semantics");
 reset();auto result=Dispatch(&ai);
 check(result.ownsPosition&&result.movementHandled&&result.consumesTick,"public dispatcher preserves the tank action hold");
 deferred=true;result=Dispatch(&ai);check(result.consumesTick,"public dispatcher protects deferred return frames");
 reset();tank.x=5;result=Dispatch(&ai);check(result.ownsPosition&&!result.consumesTick,"public dispatcher releases an arrived tank");
 reset();fight.main=&other;result=Dispatch(&ai);check(result.ownsPosition&&!result.consumesTick,"public dispatcher keeps other members' support opportunity");
 reset();fight.boss=nullptr;result=Dispatch(&ai);check(!result.ownsPosition&&!result.consumesTick,"public dispatcher does not claim an absent encounter");
 reset();PlayerbotAI otherAi{&other};
 check(Tick(&otherAi,moving,&hold)&&moving&&lastGoal==25,"other member selects its own ranged seat");
 check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==5,"main tank never inherits the ranged member's remembered goal");
 check(Tick(&otherAi,moving,&hold)&&moving&&!hold&&lastGoal==25,"ranged member never inherits the main tank's remembered goal");
 reset();fight.main=&other;
 check(Tick(&ai,moving,&hold)&&moving&&lastGoal==25,"future main tank first has an ordinary seat");
 fight.main=&tank;
 check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==5,"taking over main tank duty replaces the old ordinary seat");
 reset();check(Tick(&ai,moving,&hold)&&moving&&lastGoal==5,"main tank initially uses the selected side");
 tank.x=5;tankSeat=-5;
 check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==-5,"changing the selected side moves the tank off its old seat");
 tank.x=-5;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold,"only arrival at the current selected tank seat releases the return");
 // A member standing in fire uses its normal role destination immediately,
 // including between planning frames. No independent local escape is issued.
 reset();fight.main=&other;partypos::safe=false;
 { ai::movementplanning::Frame outer(false);
   check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==25,"fire uses the ordinary ranged return with action ownership");
   check(!ai::movementplanning::Frame::Allowed(),"urgent return restores the outer planning cadence");
 }
 reset();fight.main=&other;partypos::safe=false;slotAvailable=false;
 check(Tick(&ai,moving,&hold)&&!moving&&hold&&routes==0,"no safe role slot keeps the ordinary fire escape from overriding the mechanic");
 reset();fight.main=&other;partypos::safe=false;ai.movable=false;
 check(Tick(&ai,moving,&hold)&&!moving&&hold&&routes==0,"fire return retains native control restrictions");
 reset();fight.main=&other;fight.phase=Phase::Landing;boss.victim=&tank;
 check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==25,"ranged landing return completes its distant role seat before support actions");
 deferred=true;
 check(Tick(&ai,moving,&hold)&&!moving&&hold,"landing return remains exclusive between navigation frames");
 tank.x=25;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold,"ranged landing return releases support after arrival");
 // Native landing can retain its phase after the tank has already picked up
 // the boss. Its return must then own actions just like the ground return.
 reset();fight.phase=Phase::Landing;boss.victim=&tank;
 check(Tick(&ai,moving,&hold)&&moving&&hold&&lastGoal==5,"picked-up landing tank completes the designated return before other actions");
 deferred=true;
 check(Tick(&ai,moving,&hold)&&!moving&&hold,"picked-up landing tank retains return ownership between planning frames");
 tank.x=5;
 check(Tick(&ai,moving,&hold)&&!moving&&!hold,"picked-up landing tank releases actions only after arrival");
 std::printf("PASS %u production tank-return ownership checks; shared movement and world APIs are doubles\n",checks);
}
'''
results={}
for name,body in {
    'production':code,
    'negative_extra_tolerance':code.replace('SeatDeadZone=botmove::MoveOptions{}.tolerance', 'SeatDeadZone=1.25f'),
    'negative_unprotected_return':code.replace('*holdActions=unsafe || landingReturn || Air(f)\n            || (bot==f.main && f.boss->IsInCombat() && (f.phase==Phase::Ground\n                || (f.phase==Phase::Landing && f.boss->GetVictim()==bot)));','*holdActions=false;'),
    'negative_picked_landing_return':code.replace('(f.phase==Phase::Landing && f.boss->GetVictim()==bot)', '(false && f.phase==Phase::Landing && f.boss->GetVictim()==bot)'),
    'negative_deferred_release':code.replace('if (moving || (failure &&', 'if (!moving && holdActions) *holdActions=false;\n            if (moving || (failure &&'),
    'negative_dropped_dispatch_flag':code.replace('nightbaneMoving, &result.consumesTick','nightbaneMoving, nullptr'),
    'negative_shared_goal':code.replace('std::tuple<uint32,uint32,uint32>,SeatRetry','std::pair<uint32,uint32>,SeatRetry').replace('seatRetries[{bot->GetInstanceId(),bot->GetGroup()->GetId(),bot->GetGUIDLow()}]','seatRetries[{bot->GetInstanceId(),bot->GetGroup()->GetId()}]'),
    'negative_stale_tank_goal':code.replace('cacheable=bot!=f.main &&','cacheable='),
    'negative_fire_cadence':code.replace('movementplanning::Frame::Allowed() || unsafe','movementplanning::Frame::Allowed()'),
    'negative_landing_support':code.replace('*holdActions=unsafe || landingReturn ||','*holdActions=unsafe ||'),
}.items():
    assert name=='production' or body!=code
    cpp,binary=out/(name+'.cpp'),out/name
    cpp.write_text(body)
    build=subprocess.run(['g++','-std=c++17','-I'+str(root),'-Wall','-Wextra','-Werror','-Wno-unused-variable','-O1','-g','-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert build.returncode==0,build.stderr
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
    assert (run.returncode==0)==(name=='production'),results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
