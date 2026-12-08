#!/usr/bin/env python3
"""Exercise production Nightbane dispatch/route feedback with real ownership policy; world/motion APIs are doubles."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir', type=Path)
args = ap.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-iteration-'))
out.mkdir(parents=True, exist_ok=True)
source = (root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
positioning = (root/'playerbot/EncounterPositioning.h').read_text()
tick = extract(source, 'bool Tick(PlayerbotAI* ai,bool& moving,')
code = r'''
#include "playerbot/MovementPlanningTick.h"
#include "MovementOwnership.h"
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
struct MotionMaster {
 unsigned holds=0;bool controlled=false;MovementOwnership ownership;MovementOwner requested=MovementOwner::Combat;
 struct MovementScope {MotionMaster& motion;MovementOwner previous;
  MovementScope(MotionMaster& m,MovementOwner owner):motion(m),previous(m.requested){m.requested=owner;}
  ~MovementScope(){motion.requested=previous;}};
 bool CanChangeMovement(){return !controlled&&ownership.MaySubmit(requested);}
 bool ReserveBotMovement(MovementOwner owner){MovementScope scope(*this,owner);return CanChangeMovement()&&ownership.Reserve(owner);}
 unsigned GetCurrentMovementGeneratorType(){return 0;}
 bool OwnsBotMovement(MovementOwner owner){return ownership.Owns(owner);}
 void HoldBotPosition(MovementOwner owner){if(ReserveBotMovement(owner))++holds;}
 void StopOwnedBotMovement(MovementOwner owner){ownership.Release(owner);}
};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
struct Spell {struct {unsigned Id=27012;} info;decltype(info)* m_spellInfo=&info;bool CanBeInterrupted(){return true;}} cast;
struct Spline {bool finished=true;bool Finalized(){return finished;}};
struct Player {MotionMaster motion;Spline spline;Spline* movespline=&spline;bool casting=false;float x=0;unsigned guid=1;unsigned GetGUIDLow(){return guid;}
 unsigned GetInstanceId(){return 12;}unsigned GetMapId(){return 532;}
 Player* GetMap(){return this;}
 unsigned GetObjectGuid(){return 17225;}Group* GetGroup(){return &group;}
 Native* AI(){return &native;}Player* GetVictim(){return nullptr;}
 float GetCombinedCombatReach(Player*,bool){return 11;}
 bool combat=false,reachable=true;bool IsInCombat(){return combat;}bool CanReachWithMeleeAttack(Player*){return reachable;}
 unsigned stops=0;void AttackStop(){++stops;}
 MotionMaster* GetMotionMaster(){return &motion;}bool IsMoving(){return false;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}void InterruptNonMeleeSpells(bool){casting=false;}
 Spell* GetCurrentSpell(CurrentSpellTypes type){return casting&&type==CURRENT_CHANNELED_SPELL?&cast:nullptr;}
 void InterruptSpell(CurrentSpellTypes){casting=false;}
 float GetPositionX(){return x;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}};
struct PlayerbotAI {Player* bot;bool movable=true;Player* GetBot(){return bot;}
 unsigned interruptions=0;void SpellInterrupted(unsigned){++interruptions;}
 bool CanMove(){return movable;}static bool IsHeal(Player*){return false;}};
bool safe=true,melee=false;
namespace partypos {bool SafeFromHazards(Player*,float,float){return safe;}struct Slot {unsigned guid=1,role=0;float x=0,y=0,z=0;};}
namespace spread {struct Point {float x,y,z;};}
namespace WorldTimer {unsigned now=10000;unsigned getMSTime(){return now;}unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;}}
struct Log {void outError(char const*,...) {}}sLog;
enum class Phase{Intro,Ground,Air,Takeoff,Landing};
struct Fight {Player* boss=nullptr;Phase phase=Phase::Ground;Player* main=nullptr;
 float groundX=0,groundY=0;uint64 generation=1;} fight;
struct GroundLayout {G3D::Vector3 center,seats[2];unsigned side=0;};
bool GroundPlan(Player*,Fight const&,GroundLayout&){return true;}
using RejectedPoints=std::set<std::pair<float,float>>;
bool collect=false;Fight Find(Player*){return fight;}bool FreeToCollect(Player*,Fight const&){return collect;}
bool GroundMelee(Player*,Fight const&){return melee;}
void Trace(Player*,Fight const&){}
bool Air(Fight const& f){return f.phase==Phase::Air;}
bool spreading=false;bool SpreadAfterBones(Player*,Fight const&){return spreading;}
float workMinimum=-100;
struct SkeletonWork {float minimum=-100;std::vector<Player*> skeletons;bool Allows(G3D::Vector3 const& p,float* =nullptr,float=1)const{return p.x>=minimum;}};
SkeletonWork SkeletonWorkingPosition(Player* bot,Fight const&){return {workMinimum,spreading?std::vector<Player*>{bot}:std::vector<Player*>{}};}
bool pointAllowed=true;bool PointAllowed(Player*,Fight const&,G3D::Vector3,char const** = nullptr,bool=false,void const* = nullptr,float=0.0f){return pointAllowed;}
bool RouteAllowed(Player*,Movement::PointsArray const&){return true;}
std::vector<float> attempts;float successful=5;bool deferred=false;unsigned selections=0;
bool MakeSlot(Player*,Fight const&,partypos::Slot& slot,RejectedPoints const* rejected){
 assert(++selections<10); // A missing rejection feedback must terminate this regression.
 for(float x:{2.f,5.f,8.f})if(x>=workMinimum&&!rejected->count({x,0.f})){slot.x=x;return true;}
 return false;
}
namespace encounterposition {
bool MoveToPoint(Player* bot,spread::Point goal,std::function<bool(Movement::PointsArray const&)> const&,
 Player*,float,bool,char const** failure){
 attempts.push_back(goal.x);*failure=deferred?"planning-deferred":"hazard-route";
  bool const moved=!deferred&&goal.x==successful;
  if(moved){bot->motion.ownership.Commit(bot->motion.requested);bot->spline.finished=false;}
  return moved;
}
}
'''+movement_options_fixture(root)+extract(source,'struct Geometry')+extract(source,'bool RetreatingVictim(')+extract(source,'bool CanHoldPosition(').replace('SkeletonWork const& work)', 'SkeletonWork const& work={})')+'\nnamespace encounterposition {\n'+extract(positioning,'inline void InterruptSlotCast(')+'\n}\n'+tick+r'''
// Unrelated encounter providers are inert; exercise the real dispatcher entry.
namespace nightbane {bool Tick(PlayerbotAI* ai,bool& moving,bool* hold){return ::Tick(ai,moving,hold);}}
namespace spread {
 enum class PositionMechanic{MaidenWake,MurmurBand,SpawnAnchor};
 struct PositionRule{unsigned mapId;PositionMechanic mechanic;};
 PositionRule const* PositionRules(size_t& count){count=0;return nullptr;}
}
namespace ai {
 namespace spread=::spread;
 namespace shareddamage {struct Choice{};bool Maintain(Player*,Choice&){return false;}}
}
struct FixedBossPoint{};bool TankCrowdControlPoint(Player*,FixedBossPoint&){return false;}
namespace mechanics {
 void EnsureProviders(){} void TickExplosionBand(PlayerbotAI*){}
 bool TickMaidenWake(PlayerbotAI*,spread::PositionRule const&){return false;}
 bool TickMurmurBand(PlayerbotAI*,spread::PositionRule const&){return false;}
 bool TickSpawnAnchor(PlayerbotAI*,spread::PositionRule const&){return false;}
 bool DoorBacklineSlot(Player*,partypos::Slot&){return false;}
}
namespace partypos {bool MechanicOwnsPosition(Player*){return false;}}
MovementOwner MechanicMovementOwner(Player*){return MovementOwner::BossMechanic;}
struct Result{bool ownsPosition=false,allowsSupport=false,consumesTick=false,movementHandled=false;};
'''+extract(positioning,'inline Result TickMechanic(')+r'''
int main(){Player bot,boss;bot.x=18;PlayerbotAI ai{&bot};fight.boss=&boss;bool moving=false;
 auto reset=[&](){++group.id;attempts.clear();selections=0;successful=5;deferred=false;ai.movable=true;ai.interruptions=0;bot.x=18;bot.casting=false;bot.spline.finished=true;bot.motion.holds=bot.stops=0;bot.motion.ownership.Reset();bot.motion.controlled=false;collect=false;safe=true;melee=false;boss.combat=false;pointAllowed=true;bot.reachable=true;fight.main=nullptr;fight.phase=Phase::Ground;workMinimum=-100;spreading=false;};
 assert(Tick(&ai,moving,nullptr)&&moving);assert((attempts==std::vector<float>{2,5}));
 reset();successful=8;assert(Tick(&ai,moving,nullptr)&&moving);assert((attempts==std::vector<float>{2,5,8}));
 reset();successful=-1;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==3&&selections==4);
 reset();deferred=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.size()==1&&selections==1);
 reset();ai.movable=false;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.empty());
 reset();bot.casting=true;assert(Tick(&ai,moving,nullptr)&&moving);assert(!bot.casting&&attempts.size()==2);
 assert(ai.interruptions==1);
 reset();bot.casting=true;deferred=true;
 assert(Tick(&ai,moving,nullptr)&&!moving&&bot.casting&&ai.interruptions==0);
 reset();bot.casting=true;successful=-1;
 assert(Tick(&ai,moving,nullptr)&&!moving&&bot.casting&&ai.interruptions==0);
 reset();bot.casting=true;bot.motion.controlled=true;
 assert(Tick(&ai,moving,nullptr)&&!moving&&bot.casting&&ai.interruptions==0);
 // After collection, a valid current Air working point owns position without
 // replacing its active channel just to optimize another seat.
 reset();boss.combat=true;fight.phase=Phase::Air;spreading=true;bot.casting=true;bool hold=true;
 assert(Tick(&ai,moving,&hold)&&!moving&&!hold&&bot.casting&&attempts.empty());
 assert(!bot.motion.ownership.MaySubmit(MovementOwner::Combat)&&ai.interruptions==0);
 // Hazard, working range, or phase transitions still require the Boss move.
 safe=false;assert(Tick(&ai,moving,&hold)&&moving&&hold&&!bot.casting&&ai.interruptions==1);
 reset();boss.combat=true;fight.phase=Phase::Air;spreading=true;bot.casting=true;pointAllowed=false;
 assert(Tick(&ai,moving,&hold)&&moving&&hold&&!bot.casting);
 reset();boss.combat=true;fight.phase=Phase::Air;bot.casting=true;
 assert(Tick(&ai,moving,&hold)&&moving&&hold&&!bot.casting);
 reset();boss.combat=true;fight.phase=Phase::Landing;bot.casting=true;
 assert(Tick(&ai,moving,&hold)&&moving&&!bot.casting);
 reset();successful=-1;melee=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(bot.motion.holds==1&&bot.stops==1);
 reset();successful=-1;melee=true;safe=false;assert(Tick(&ai,moving,nullptr)&&!moving);assert(bot.motion.holds==0&&bot.stops==0);
 reset();boss.combat=true;assert(Tick(&ai,moving,nullptr)&&!moving);assert(attempts.empty()&&selections==0&&bot.motion.holds==1);
 reset();boss.combat=true;pointAllowed=false;assert(Tick(&ai,moving,nullptr)&&moving);assert(attempts.size()==2);
 reset();boss.combat=true;safe=false;assert(!CanHoldPosition(&bot,fight));
 reset();boss.combat=true;melee=true;bot.reachable=false;assert(!CanHoldPosition(&bot,fight));
 reset();boss.combat=true;fight.main=&bot;assert(!CanHoldPosition(&bot,fight));
 reset();boss.combat=true;fight.phase=Phase::Landing;assert(!CanHoldPosition(&bot,fight));
 // Isolate the current-position damage gate: this point passes the boss's
 // 12-yard melee exclusion, ground phase, hazard and ordinary admission gates.
 // No remembered goal exists in this fresh group, and no offered seat fits.
 reset();boss.combat=true;workMinimum=20;
 assert(bot.x>bot.GetCombinedCombatReach(&boss,true)+Geometry::MeleeMargin);
 assert(safe&&pointAllowed&&!melee&&fight.main!=&bot&&fight.phase==Phase::Ground);
 assert(!CanHoldPosition(&bot,fight,SkeletonWorkingPosition(&bot,fight)));
 assert(Tick(&ai,moving,nullptr)&&!moving);
 assert(bot.motion.holds==0&&selections==1&&attempts.empty());
 // With the same world facts, restoring only the damage interval admits hold.
 workMinimum=17;
 assert(CanHoldPosition(&bot,fight,SkeletonWorkingPosition(&bot,fight)));
 assert(Tick(&ai,moving,nullptr)&&!moving);
 assert(bot.motion.holds==1&&selections==1&&attempts.empty());
  // A moved skeleton invalidates both the current hold and the remembered goal.
  reset();boss.combat=true;safe=false;assert(Tick(&ai,moving,nullptr)&&moving);
  safe=true;bot.x=5;workMinimum=6;successful=8;attempts.clear();selections=0;
  assert(Tick(&ai,moving,nullptr)&&moving);assert((attempts==std::vector<float>{8}));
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
 // A prior high-priority move must yield at the public Boss dispatch entry.
 for(auto prior:{MovementOwner::Reaction,MovementOwner::TrackedCone,MovementOwner::CastAvoidance,
     MovementOwner::AuraSeparation,MovementOwner::Escape,MovementOwner::ManualPull}){
  reset();bot.motion.ownership.Commit(prior);bot.motion.ownership.BeginUpdate();
  assert(!bot.motion.ownership.MaySubmit(MovementOwner::Mechanic));
  Result r=TickMechanic(&ai);
  assert(r.ownsPosition&&r.movementHandled&&attempts.size()==2);
  assert(bot.motion.ownership.Owns(MovementOwner::BossMechanic));
  assert(!bot.motion.ownership.MaySubmit(MovementOwner::Combat));
 }
 // A same-frame reservation also cannot starve Boss positioning.
 reset();assert(bot.motion.ownership.Reserve(MovementOwner::Escape));
 assert(TickMechanic(&ai).movementHandled&&attempts.size()==2);
 // Free-to-collect hands both active and stationary reservations back.
 reset();bot.motion.ownership.Commit(MovementOwner::BossMechanic);collect=true;
 assert(!Tick(&ai,moving,nullptr)&&attempts.empty());
 assert(!bot.motion.ownership.Owns(MovementOwner::BossMechanic));
 assert(bot.motion.ownership.MaySubmit(MovementOwner::Combat));
 reset();assert(bot.motion.ownership.Reserve(MovementOwner::BossMechanic));collect=true;
 assert(!Tick(&ai,moving,nullptr)&&bot.motion.ownership.MaySubmit(MovementOwner::Combat));
 // A failed physical/control gate must leave the previous move untouched.
 reset();bot.motion.ownership.Commit(MovementOwner::Reaction);bot.motion.controlled=true;
 assert(TickMechanic(&ai).movementHandled&&attempts.empty());
 assert(bot.motion.ownership.Owns(MovementOwner::Reaction));
 std::puts("PASS production dispatch/tick preempts lower owners, releases collection, respects control gates, retries routes and refreshes failures after 5 seconds; real ownership policy, world/motion APIs are doubles");
}
'''
results = {}
for name, body in {
    'production': code,
    'negative_no_feedback': code.replace('rejected.emplace(slot.x,slot.y);', 'return true;'),
    'negative_lower_owner': code.replace(tick, tick.replace('MovementOwner::BossMechanic','MovementOwner::Mechanic')),
    'negative_outer_gate': code.replace('bool nightbaneMoving = false;', 'MotionMaster::MovementScope oldGate(*bot->GetMotionMaster(),MovementOwner::Mechanic); if(!bot->GetMotionMaster()->CanChangeMovement())return result; bool nightbaneMoving = false;'),
    'negative_no_collection_release': code.replace('bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);','(void)0;'),
    'negative_stale_damage_goal': code.replace('&& working.Allows({retry->goal.x,retry->goal.y,retry->goal.z})',''),
    'negative_stale_damage_hold': code.replace('if (!work.Allows(point,nullptr,0.0f)) return false;',''),
    'negative_cancel_before_planning': code.replace('char const* failure="";', 'bot->InterruptNonMeleeSpells(false);char const* failure="";'),
    'negative_no_air_hold': code.replace('f.phase!=Phase::Ground && !airWork','f.phase!=Phase::Ground'),
}.items():
    assert name == 'production' or body != code
    cpp, binary = out/(name+'.cpp'), out/name
    cpp.write_text(body)
    build = subprocess.run(['g++','-std=c++17','-I'+str(root),'-I'+str(root.parents[2]/'src/game/MotionGenerators'),'-O1','-g','-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert not build.returncode, build.stderr
    run = subprocess.run([str(binary)],capture_output=True,text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,results=results),indent=2))
print(results['production']['output'],end='')
