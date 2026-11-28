#!/usr/bin/env python3
"""Exercise production combat edges and catch-up with explicit world/movement doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


STUB = r'''
#include <algorithm>
#include <any>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <vector>
#include "MotionGenerators/MovementOwnership.h"
using uint32=uint32_t; using uint8=uint8_t;
enum class BotState { BOT_STATE_NON_COMBAT, BOT_STATE_COMBAT, BOT_STATE_DEAD };
enum class PlayerbotSecurityLevel { PLAYERBOT_SECURITY_ALLOW_ALL };
enum { FORCED_MOVEMENT_RUN=1, UNIT_STAT_CAN_NOT_MOVE=1, UNIT_STAT_PROPELLED=2,
 EFFECT_MOTION_TYPE=15,FALL_MOTION_TYPE=18,TAXI_MOTION_TYPE=16,
 CONFUSED_MOTION_TYPE=14,FLEEING_MOTION_TYPE=13,TIMED_FLEEING_MOTION_TYPE=10,
 IDLE_MOTION_TYPE=0,POINT_MOTION_TYPE=11,FOLLOW_MOTION_TYPE=7,CHASE_MOTION_TYPE=8 };
struct ObjectGuid { int id=0; ObjectGuid(int n=0):id(n){} void Clear(){id=0;}
 bool IsEmpty()const{return id==0;} explicit operator bool()const{return id!=0;}
 bool operator==(ObjectGuid x)const{return id==x.id;} bool operator!=(ObjectGuid x)const{return id!=x.id;} };
struct WorldLocation { uint32 mapid=uint32(-1);float coord_x=0,coord_y=0,coord_z=0,orientation=0;
 WorldLocation()=default;WorldLocation(uint32 map,float x,float y,float z,float angle=0)
  :mapid(map),coord_x(x),coord_y(y),coord_z(z),orientation(angle){} };
struct Formation { WorldLocation location;
 WorldLocation GetLocation(){return location;}
 static bool IsNullLocation(WorldLocation const& position){return position.mapid==uint32(-1);} };
struct LastMovement { int marker=0; };
template<class T> struct Value { T value{}; int resets=0; T& Get(){return value;}
 void Set(T const& v){value=v;} void Reset(){value={};++resets;} };
struct Context { std::map<std::string,std::any> values;
 template<class T> Value<std::remove_reference_t<T>>* GetValue(std::string key){
  using V=Value<std::remove_reference_t<T>>;if(!values.count(key))values[key]=V{};
  return &std::any_cast<V&>(values.at(key));}
 template<class T,class Q> auto GetValue(std::string key,Q){return GetValue<T>(key);}
};
using AiObjectContext=Context;
template<class T>T AiValueOr(Context* context,std::string const& name){return context->GetValue<T>(name)->Get();}
void AiResetValue(Context* context,std::string const& name){
 auto found=context->values.find(name);if(found==context->values.end())return;
 if(auto value=std::any_cast<Value<ObjectGuid>>(&found->second))value->Reset();
 else if(auto value=std::any_cast<Value<LastMovement>>(&found->second))value->Reset();
 else if(auto value=std::any_cast<Value<time_t>>(&found->second))value->Reset();
 else if(auto value=std::any_cast<Value<bool>>(&found->second))value->Reset();
}
struct Player;struct PlayerbotAI;struct Group;
namespace G3D { struct Vector3 {float x,y,z;Vector3(float x,float y,float z):x(x),y(y),z(z){} }; }
struct Spline { bool finalized=true; uint32 id=1;bool Finalized()const{return finalized;}
 uint32 GetId()const{return id;} };
struct Generator { int kind=IDLE_MOTION_TYPE;int GetMovementGeneratorType(){return kind;} };
using MovementGenerator=Generator;
struct Unit { virtual ~Unit()=default;int guid=1;bool alive=true,world=true,player=false;
 int map=568,instance=1;float x=0,y=0,z=0;
 bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}bool IsPlayer()const{return player;}
 bool IsInMap(Unit* other)const{return map==other->map&&instance==other->instance;}
 ObjectGuid GetObjectGuid()const{return guid;}uint32 GetGUIDLow()const{return guid;}
 uint32 GetMapId()const{return map;}uint32 GetInstanceId()const{return instance;}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
 float GetDistance(Unit* other)const{return std::hypot(x-other->x,y-other->y);}
 float GetDistance(float dx,float dy,float dz)const{return std::sqrt((x-dx)*(x-dx)+(y-dy)*(y-dy)+(z-dz)*(z-dz));}
};
struct MotionMaster { Player* m_owner=nullptr;bool m_botMovementEnabled=true,locked=false,hasGenerator=true;
 MovementOwner m_requestedOwner=MovementOwner::Ordinary;MovementOwnership m_movementOwnership;
 Generator generator,replacement;Generator* current=&generator;MovementGenerator* m_ownedGenerator=nullptr;
 uint32 m_ownedSpline=0;std::vector<float> m_botRequest;
 int stops=0,clears=0,launches=0,resets=0;bool launchAccepted=true,launchFinalized=false;
 std::vector<G3D::Vector3> issued;std::vector<MovementOwner> stopRequests;
 struct MovementScope { MotionMaster& motion;MovementOwner old;
  MovementScope(MotionMaster& m,MovementOwner o,bool only=false):motion(m),old(m.m_requestedOwner){
   if(!only||old==MovementOwner::Native||old==MovementOwner::Ordinary)m.m_requestedOwner=o;}
  ~MovementScope(){motion.m_requestedOwner=old;} };
 bool IsBotMovementLocked(){return locked;}void RefreshBotMotion();
 bool empty(){return !hasGenerator;}Generator* top(){return current;}Generator const* GetCurrent(){return current;}
 int GetCurrentMovementGeneratorType(){return current->kind;}
 bool OwnsBotMovement(MovementOwner);bool HoldBotPosition(MovementOwner);
 void ForgetBotMotion();
 bool CanChangeMovement();void StopOwnedBotMovement(MovementOwner);void ResetBotMovement();
 void Clear(bool,bool){++clears;current=&generator;generator.kind=IDLE_MOTION_TYPE;ForgetBotMotion();}
 void MoveIdle(){current=&generator;generator.kind=IDLE_MOTION_TYPE;}
 void MovePath(std::vector<G3D::Vector3> const&,int,bool,bool);
};
struct GroupReference { Player* member=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return member;}GroupReference* next(){return following;} };
struct Group { GroupReference* first=nullptr;int count=3;GroupReference* GetFirstMember(){return first;}
 int GetMembersCount(){return count;} };
struct Player:Unit { bool real=false,combat=false,charmer=false,taxi=false,teleport=false,bg=false,tank=false,sit=false;
 uint32 states=0;Group* group=nullptr;PlayerbotAI* ai=nullptr;Unit* victim=nullptr;bool los=true;
 MotionMaster motion;Spline spline;Spline* movespline=&spline;int interrupts=0;
 Player(){player=true;motion.m_owner=this;}bool IsInCombat(){return combat;}bool HasCharmer(){return charmer;}
 bool IsBeingTeleported(){return teleport;}bool IsTaxiFlying(){return taxi;}
 bool hasUnitState(uint32 mask){return (states&mask)!=0;}bool InBattleGround(){return bg;}
 bool IsSitState(){return sit;}bool IsStopped(){return spline.finalized;}
 bool IsWithinLOSInMap(Unit*,bool){return los;}Group* GetGroup(){return group;}
 Unit* GetVictim(){return victim;}PlayerbotAI* GetPlayerbotAI(){return ai;}uint32 GetGUIDLow(){return guid;}
 MotionMaster* GetMotionMaster(){return &motion;}void InterruptMoving(bool){++interrupts;++motion.stops;spline.finalized=true;}
};
void MotionMaster::MovePath(std::vector<G3D::Vector3> const& path,int,bool,bool){
 if(!CanChangeMovement()||!launchAccepted)return;
 ++launches;issued=path;current->kind=POINT_MOTION_TYPE;
 ++m_owner->spline.id;m_owner->spline.finalized=launchFinalized;
 m_ownedGenerator=current;m_ownedSpline=m_owner->spline.GetId();m_movementOwnership.Commit(m_requestedOwner);
}
struct Reaction {int resets=0;void Reset(){++resets;}};
struct PositionEntry {PositionEntry()=default;PositionEntry(float,float,float,int){} };
struct Event {explicit Event(const char*){} };
namespace ai {struct PullStrategy;}
struct PlayerbotAI {Player* bot;Context store;Context* aiObjectContext=&store;
 Reaction reaction;Reaction* reactionEngine=&reaction;ai::PullStrategy* pull=nullptr;
 bool inCombat=false,partyInCombat=false,isWaiting=false,followingPull=false,canMove=true,castMove=true,leader=false;
 BotState state=BotState::BOT_STATE_NON_COMBAT;BotState& currentState=state;ObjectGuid combatFollowTarget;
 WorldLocation combatFollowPosition;uint32 combatFollowInstance=0;
 uint32 m_manualInnervateUntil=0,m_manualPowerInfusionUntil=0,m_manualPartyHasteUntil=0;
 int meleeEscapeMovement=7,tracked=7,cancels=0,delayResets=0,engineChanges=0;
 MovementGenerator const* endedCombatMovement=nullptr;uint32 endedCombatSpline=0;
 int normalSelectionCalls=0,normalHealCalls=0,normalPrepCalls=0;
 int tankWaitForGroupStart=10,tankWaitForGroupResumeAt=20;
 Unit* follow=nullptr;Player* groupMaster=nullptr;Player* master=nullptr;
 std::set<std::pair<std::string,BotState>> strategies;
 explicit PlayerbotAI(Player* p):bot(p){p->ai=this;}
 bool IsStateActive(BotState s){return state==s;}bool IsRealPlayer(){return bot->real;}
 bool IsGroupLeader(){return leader;}bool IsFollowingPlayerPull(){return followingPull;}
 bool CanMove(){return canMove&&!bot->states&&!bot->taxi&&!bot->teleport;}
 bool CanMoveDuringFsmCast(){return castMove;}Unit* GetFollowTarget(){return follow;}
 Player* GetGroupMaster(){return groupMaster;}Player* GetMaster(){return master;}
 static bool IsTank(Player* p){return p->tank;}
 bool HasStrategy(std::string key,BotState s){return strategies.count({key,s});}
 void ChangeStrategy(std::string text,BotState s){size_t pos=0;while(pos<text.size()){
  size_t end=text.find(',',pos);if(end==std::string::npos)end=text.size();
  std::string key=text.substr(pos+1,end-pos-1);if(text[pos]=='+')strategies.insert({key,s});else strategies.erase({key,s});pos=end+1;}}
 void StopMoving(){if(bot->motion.CanChangeMovement()){bot->InterruptMoving(true);
  if(bot->motion.GetCurrentMovementGeneratorType()!=IDLE_MOTION_TYPE){bot->motion.Clear(false,true);bot->motion.MoveIdle();}}}
 void ResetAIInternalUpdateDelay(){++delayResets;}void ResetTrackedMovement(){tracked=0;}
 void CancelPlayerPullFollow(){followingPull=false;++cancels;}
 void ChangeEngine(BotState s){state=s;++engineChanges;}
 void TellPlayerNoFacing(Player*,std::string const&){}
 void TellPlayerNoFacing(Player*,std::string const&,PlayerbotSecurityLevel,bool){}
 bool CanEndCombat();void OnCombatStarted();void OnCombatEnded();void OnResurrected();void UpdateCombatState();
 void ReleaseEndedCombatMovement();void RunFollowWindow();void RunResetArrivalWindow();
 bool UpdateCombatFollow();bool ShouldTankWaitForGroup();
};
struct CombatEndTrigger {PlayerbotAI* ai;Context* context;
 explicit CombatEndTrigger(PlayerbotAI* a):ai(a),context(a->aiObjectContext){}bool IsActive();};
struct SetNonCombatStateAction {PlayerbotAI* ai;Player* bot;int duration=0,durationCalls=0;
 explicit SetNonCombatStateAction(PlayerbotAI* a):ai(a),bot(a->bot){}
 void SetDuration(int value){duration=value;++durationCalls;}bool isUseful();bool Execute(Event&);};
namespace ai {struct PullStrategy { bool pending=false,started=false,target=false;int ended=0;
 static PullStrategy* Get(PlayerbotAI* ai){return ai?ai->pull:nullptr;}
 bool IsPullPendingToStart(){return pending;}bool HasPullStarted(){return started;}bool HasTarget(){return target;}
};struct PullEndAction {PlayerbotAI* ai;explicit PullEndAction(PlayerbotAI* a):ai(a){}
 bool Execute(Event&){++ai->pull->ended;ai->pull->started=false;ai->pull->target=false;return true;}};}
using namespace ai;
namespace ai::dpsfsm {struct BotMem{};BotMem* Mem(uint32){static BotMem m;return &m;}
 bool RouteAdmissionGate(Player*,BotMem*){return true;}bool PartyInCombat(Player*,bool=false);}
namespace dpsfsm=ai::dpsfsm;
namespace partypos {bool mechanic=false,wall=false,spread=false,seat=false,positionAllowed=true;
 int positionCalls=0;bool MechanicOwnsPosition(Player*){return mechanic;}bool TankWallAssigned(Player*){return wall;}
 bool TacticalSpreadAssigned(Player*){return spread;}bool Seat(Player*){return seat;}
 auto SeatActiveProvider(){return &Seat;}
 bool FindNearestCombatPosition(Player*,Unit*,float,float,float&x,float&y,float&z){
  ++positionCalls;x=5;y=6;z=7;return positionAllowed;}}
namespace ai::pullback {struct Point {float x,y,z;};bool safe=true;int points=3,calls=0;
 float lastX=0,lastY=0,lastZ=0;
 bool MoveAllowed(Player*,float x,float y,float z,std::vector<Point>*path){++calls;lastX=x;lastY=y;lastZ=z;
   if(safe)for(int i=0;i<points;++i){float const ratio=points>1?float(i)/float(points-1):1.0f;
    path->push_back({x*ratio,y*ratio,z*ratio});}return safe;}}
struct Log {template<class... Args>void outError(char const*,Args...){} }sLog;
struct Facade {bool IsInCombat(Player*p){return p->combat;}bool IsAlive(Player*p){return p->alive;}
 float GetDistance2d(Unit*a,Unit*b){return a->GetDistance(b);} }sServerFacade;
struct Config {bool tankWaitForGroupEnabled=true;float tankWaitForGroupDistance=30;int tankWaitForGroupTimeout=60,reactDelay=100;}sPlayerbotAIConfig;
#define BOT_TEXT(x) std::string(x)
// INSERT_CONTEXT_MACROS
int checks=0,failures=0;
void check(bool ok,const char* why){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<why<<'\n';}}
struct Fixture {Player bot,leader,mate;Group group;GroupReference refs[3];PlayerbotAI ai;Formation formation;
 Fixture():ai(&bot){bot.guid=1;leader.guid=2;mate.guid=3;
  refs[0]={&bot,&refs[1]};refs[1]={&leader,&refs[2]};refs[2]={&mate,nullptr};group.first=refs;
  bot.group=leader.group=mate.group=&group;leader.real=true;leader.x=40;mate.x=-80;
  ai.follow=&leader;ai.master=ai.groupMaster=&leader;
  formation.location=WorldLocation(bot.GetMapId(),leader.x,leader.y,leader.z);
  ai.store.GetValue<Formation*>("formation")->Set(&formation);
  ai.strategies.insert({"follow",BotState::BOT_STATE_COMBAT});
  partypos::mechanic=partypos::wall=partypos::spread=partypos::seat=false;partypos::positionAllowed=true;
  partypos::positionCalls=0;pullback::safe=true;pullback::points=3;pullback::calls=0;
 }
 void beginCombat(){leader.combat=true;ai.UpdateCombatState();}
 void owned(MovementOwner owner){bot.motion.m_movementOwnership.Commit(owner);bot.spline.finalized=false;
  bot.motion.current->kind=POINT_MOTION_TYPE;bot.motion.m_ownedGenerator=bot.motion.current;
  bot.motion.m_ownedSpline=bot.spline.GetId();}
};
'''

DRIVER = r'''
int main(){
 {Fixture f;f.owned(MovementOwner::Escape);f.bot.states=UNIT_STAT_CAN_NOT_MOVE;f.ai.partyInCombat=true;
  f.ai.UpdateCombatState();check(f.ai.endedCombatMovement==f.bot.motion.GetCurrent()
   &&f.bot.motion.OwnsBotMovement(MovementOwner::Escape)&&!f.bot.spline.finalized,
   "root refusal retains old generator/spline identity and ownership");
  f.bot.states=0;f.bot.motion.m_movementOwnership.BeginUpdate();f.ai.UpdateCombatState();
  check(!f.ai.endedCombatMovement&&f.bot.spline.finalized&&!f.bot.motion.OwnsBotMovement(MovementOwner::Escape),
   "safe frame retries and releases stale higher-priority movement");
  check(f.bot.motion.HoldBotPosition(MovementOwner::Stay),"explicit stay can reserve after root recovery");
  {MotionMaster::MovementScope ordinary(f.bot.motion,MovementOwner::Ordinary);
   check(!f.bot.motion.CanChangeMovement(),"renewed stay blocks lower-priority travel after cleanup");}}
 {Fixture f;f.owned(MovementOwner::Escape);f.bot.states=UNIT_STAT_CAN_NOT_MOVE;f.ai.partyInCombat=true;f.ai.UpdateCombatState();
  f.bot.motion.current=&f.bot.motion.replacement;f.bot.states=0;++f.bot.spline.id;f.owned(MovementOwner::Mechanic);
  f.ai.UpdateCombatState();check(!f.ai.endedCombatMovement&&!f.bot.spline.finalized&&f.bot.interrupts==0
   &&f.bot.motion.OwnsBotMovement(MovementOwner::Mechanic),"new generator is never stopped by deferred old cleanup");}
 {Fixture f;f.owned(MovementOwner::Escape);f.bot.states=UNIT_STAT_CAN_NOT_MOVE;f.ai.partyInCombat=true;f.ai.UpdateCombatState();
  f.bot.states=0;{MotionMaster::MovementScope owner(f.bot.motion,MovementOwner::Escape);
   f.bot.motion.MovePath({{1,2,3},{4,5,6}},FORCED_MOVEMENT_RUN,false,false);}
  f.ai.UpdateCombatState();check(!f.ai.endedCombatMovement&&!f.bot.spline.finalized&&f.bot.interrupts==0
   &&f.bot.motion.OwnsBotMovement(MovementOwner::Escape),"new owned spline at reused generator address is preserved");}
 {Fixture f;f.owned(MovementOwner::Escape);f.bot.states=UNIT_STAT_CAN_NOT_MOVE;f.ai.partyInCombat=true;f.ai.UpdateCombatState();
  ++f.bot.spline.id;f.bot.motion.RefreshBotMotion();
  check(!f.bot.motion.OwnsBotMovement(MovementOwner::Escape),"actual refresh drops ownership after native spline resumption");
  f.ai.UpdateCombatState();check(f.ai.endedCombatMovement&&!f.bot.spline.finalized&&f.bot.interrupts==0,
   "native-resumed old generator remains protected until physical control permits stopping");
  f.bot.states=0;f.ai.UpdateCombatState();check(!f.ai.endedCombatMovement&&f.bot.spline.finalized
   &&f.bot.motion.GetCurrentMovementGeneratorType()==IDLE_MOTION_TYPE,
   "same old generator without ownership is safely stopped after root clears");}
 for(int kind=0;kind<2;++kind){Fixture f;f.owned(MovementOwner::Escape);f.bot.states=UNIT_STAT_CAN_NOT_MOVE;
  f.ai.partyInCombat=true;f.ai.UpdateCombatState();PullStrategy opening;
  if(kind==0)f.leader.combat=true;else{opening.pending=true;opening.target=true;f.ai.pull=&opening;}
  f.ai.UpdateCombatState();check(!f.ai.endedCombatMovement&&f.bot.interrupts==0&&!f.bot.spline.finalized,
   "new real combat or pending opening cancels deferred old cleanup");}
 {Fixture f;f.beginCombat();f.ai.RunFollowWindow();
  check(f.bot.motion.launches==1&&f.ai.normalSelectionCalls==1&&f.ai.normalHealCalls==1&&f.ai.normalPrepCalls==1,
   "actual outer follow branch reaches ordinary selection healing and preparation callbacks");
  check(f.bot.spline.finalized,"ordinary combat-priority heal callback can stop follow motion");}
 {Fixture f;f.ai.state=BotState::BOT_STATE_COMBAT;f.leader.combat=true;
  f.ai.store.GetValue<bool>("has attackers")->Set(false);CombatEndTrigger trigger(&f.ai);SetNonCombatStateAction action(&f.ai);Event event("combat end");
  check(!f.ai.CanEndCombat()&&!trigger.IsActive(),"party combat blocks end trigger even without personal attackers");
  check(!action.isUseful()&&!action.Execute(event)&&action.durationCalls==0&&f.ai.state==BotState::BOT_STATE_COMBAT,
   "refused party-combat transition cannot report successful reaction or consume duration");}
 for(int kind=0;kind<2;++kind){Fixture f;f.ai.state=BotState::BOT_STATE_COMBAT;
  CombatEndTrigger trigger(&f.ai);SetNonCombatStateAction action(&f.ai);Event event("queued combat end");
  check(trigger.IsActive()&&action.isUseful(),"safe combat exit can initially queue");
  PullStrategy pending;if(kind==0)f.leader.combat=true;else{pending.pending=true;f.ai.pull=&pending;}
  for(int repeat=0;repeat<3;++repeat)check(!action.Execute(event)&&action.durationCalls==0&&f.ai.state==BotState::BOT_STATE_COMBAT,
   "queued old exit rejects re-entry/new pending on every execution");}
 {Fixture f;f.ai.state=BotState::BOT_STATE_COMBAT;f.ai.store.GetValue<bool>("has attackers")->Set(true);
  CombatEndTrigger trigger(&f.ai);check(!trigger.IsActive(),"existing attackers still suppress end trigger");
  f.ai.store.GetValue<bool>("has attackers")->Set(false);SetNonCombatStateAction action(&f.ai);Event event("combat end");
  check(trigger.IsActive()&&action.Execute(event)&&action.durationCalls==1&&f.ai.state==BotState::BOT_STATE_NON_COMBAT,
   "genuine combat exit succeeds and reports actual noncombat state");
  check(!trigger.IsActive()&&!action.isUseful()&&!action.Execute(event)&&action.durationCalls==1,
   "already noncombat cannot repeatedly report a successful transition");}
 {Fixture f;f.ai.state=BotState::BOT_STATE_DEAD;f.bot.alive=false;
  SetNonCombatStateAction action(&f.ai);Event event("resurrect");
  check(!action.isUseful()&&!action.Execute(event)&&action.durationCalls==0,"dead bot cannot fake resurrection");
  f.bot.alive=true;f.leader.combat=true;
  check(action.isUseful()&&action.Execute(event)&&f.ai.state==BotState::BOT_STATE_NON_COMBAT,
   "real resurrection preserves the dead-to-noncombat transition during party combat");}
 for(auto owner:{MovementOwner::Ordinary,MovementOwner::Follow,MovementOwner::Combat,MovementOwner::Stay,
  MovementOwner::Opening,MovementOwner::Pullback,MovementOwner::ManualPullback,MovementOwner::Arena,
  MovementOwner::Formation,MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::Reaction,
  MovementOwner::TrackedCone,MovementOwner::CastAvoidance,MovementOwner::AuraSeparation,MovementOwner::Escape,
  MovementOwner::MeleeEscape,MovementOwner::ManualPull}){
  Fixture f;f.owned(owner);f.ai.partyInCombat=true;f.ai.state=BotState::BOT_STATE_NON_COMBAT;
  f.ai.isWaiting=true;f.ai.combatFollowTarget=9;f.ai.followingPull=true;
  for(auto key:{"old target","current target","attack target","dps target","pull target","follow target"})
   f.ai.store.GetValue<ObjectGuid>(key)->Set(9);
  f.ai.store.GetValue<LastMovement&>("last movement")->Set({9});
  f.ai.UpdateCombatState();
  check(f.bot.spline.finalized&&!f.bot.motion.OwnsBotMovement(owner),"every stale bot owner released even with noncombat engine");
  check(!f.ai.partyInCombat&&!f.ai.isWaiting&&f.ai.reaction.resets==1&&!f.ai.tracked&&!f.ai.meleeEscapeMovement,
   "combat exit clears reaction and path bookkeeping");
  check(!f.ai.followingPull&&!f.ai.combatFollowTarget&&f.ai.cancels==1,"exit clears combat and opening follow identities");
  for(auto key:{"old target","current target","attack target","dps target","pull target","follow target"})
   check(!f.ai.store.GetValue<ObjectGuid>(key)->Get(),"exit clears cached target");
  check(!f.ai.store.GetValue<LastMovement&>("last movement")->Get().marker,"exit clears last movement");
  f.ai.UpdateCombatState();check(f.ai.reaction.resets==1,"safe subsequent frame does not repeat cleanup");
 }
 {Fixture f;f.ai.partyInCombat=true;f.ai.state=BotState::BOT_STATE_COMBAT;f.owned(MovementOwner::ManualPull);
  PullStrategy pull;pull.pending=true;pull.target=true;f.ai.pull=&pull;f.ai.UpdateCombatState();
  check(f.ai.partyInCombat&&pull.pending&&pull.target&&!f.bot.spline.finalized&&f.ai.reaction.resets==0,
   "new pending pull defers old combat exit without touching target/path");
  pull.pending=false;pull.started=true;f.ai.UpdateCombatState();
  check(!f.ai.partyInCombat&&pull.ended==1&&!pull.target&&f.bot.spline.finalized,"deferred exit completes after pending releases");}
 for(int type:{EFFECT_MOTION_TYPE,FALL_MOTION_TYPE,TAXI_MOTION_TYPE,CONFUSED_MOTION_TYPE,FLEEING_MOTION_TYPE,TIMED_FLEEING_MOTION_TYPE}){
  Fixture f;f.ai.partyInCombat=true;f.bot.motion.generator.kind=type;f.bot.spline.finalized=false;
  f.ai.UpdateCombatState();check(f.bot.interrupts==0&&!f.bot.spline.finalized&&f.bot.motion.generator.kind==type,
   "core effect/fall/taxi/fear/confusion motion survives combat cleanup");}
 for(uint32 state:{uint32(UNIT_STAT_CAN_NOT_MOVE),uint32(UNIT_STAT_PROPELLED)}){
  Fixture f;f.ai.partyInCombat=true;f.owned(MovementOwner::Combat);f.bot.states=state;
  f.ai.UpdateCombatState();check(f.bot.states==state&&f.bot.interrupts==0,"root/stun/propelled state is never removed");}
 {Fixture f;f.leader.combat=true;f.ai.partyInCombat=true;f.owned(MovementOwner::Mechanic);
  f.ai.OnCombatEnded();check(!f.bot.spline.finalized&&f.ai.reaction.resets==0,"personal exit cannot clear ongoing party mechanic");}
 {Fixture f;f.leader.combat=true;f.ai.isWaiting=true;f.ai.strategies.insert({"stay",BotState::BOT_STATE_NON_COMBAT});
  f.ai.strategies.insert({"stay",BotState::BOT_STATE_COMBAT});f.ai.UpdateCombatState();
  check(f.ai.partyInCombat&&!f.ai.inCombat&&f.ai.state==BotState::BOT_STATE_COMBAT,"teammate combat wakes bot before personal combat");
  check(!f.ai.isWaiting&&!f.ai.tankWaitForGroupStart&&!f.ai.tankWaitForGroupResumeAt,"direct combat clears waiting timers/reaction sleep");
  check(!f.ai.HasStrategy("follow",BotState::BOT_STATE_COMBAT)&&!f.ai.HasStrategy("stay",BotState::BOT_STATE_COMBAT)
   &&f.ai.HasStrategy("stay",BotState::BOT_STATE_NON_COMBAT),"direct combat removes persistent combat follow and preserves noncombat stay");
  check(f.ai.combatFollowTarget==f.leader.GetObjectGuid()&&f.ai.combatFollowPosition.coord_x==40,
   "real combat edge snapshots the current formation location once");}
 {Fixture f;f.leader.combat=true;PullStrategy p;p.pending=true;p.target=true;f.ai.pull=&p;
  f.ai.strategies.insert({"stay",BotState::BOT_STATE_COMBAT});f.ai.UpdateCombatState();
  check(f.ai.HasStrategy("stay",BotState::BOT_STATE_COMBAT)&&p.pending&&p.target,"combat admission preserves pending opening strategy");}
 {Fixture f;f.leader.combat=true;f.ai.partyInCombat=true;f.ai.state=BotState::BOT_STATE_NON_COMBAT;
  f.ai.UpdateCombatState();check(f.ai.state==BotState::BOT_STATE_COMBAT&&f.ai.engineChanges==1,
   "reset engine rejoins existing real party combat without requiring a new edge");
  f.ai.UpdateCombatState();check(f.ai.engineChanges==1&&f.ai.reaction.resets==1,"combat re-entry happens once");}
 {Fixture f;f.bot.tank=true;f.ai.tankWaitForGroupStart=f.ai.tankWaitForGroupResumeAt=0;
  check(f.ai.ShouldTankWaitForGroup(),"idle tank still waits for actual lagging member");
  Unit selected;f.leader.victim=&selected;check(f.ai.ShouldTankWaitForGroup(),"selected victim alone cannot bypass tank wait");
  f.leader.combat=true;check(!f.ai.ShouldTankWaitForGroup()&&!f.ai.tankWaitForGroupStart&&!f.ai.tankWaitForGroupResumeAt,
   "real same-instance party combat bypasses and resets tank wait");
  f.leader.instance=99;check(f.ai.ShouldTankWaitForGroup(),"combat in another instance cannot bypass wait");
  f.leader.instance=1;f.leader.alive=false;check(f.ai.ShouldTankWaitForGroup(),"dead teammate cannot bypass wait");
  f.leader.alive=true;f.leader.world=false;check(f.ai.ShouldTankWaitForGroup(),"unloaded teammate cannot bypass wait");}
 {Fixture f;f.beginCombat();
  check(f.ai.UpdateCombatFollow(),"real combat edge moves toward the fixed formation snapshot without a pull command");
  check(f.bot.motion.launches==1&&f.bot.motion.issued.size()==3&&f.bot.motion.issued[1].x==20
   &&f.bot.motion.issued.back().x==40,"combat arrival uses the complete checked path to the captured endpoint");
  check(f.bot.motion.OwnsBotMovement(MovementOwner::Follow)&&f.ai.combatFollowTarget==f.leader.GetObjectGuid(),
   "pending combat arrival uses ordinary follow ownership");
  f.leader.x=100;f.formation.location.coord_x=100;
  f.ai.UpdateCombatFollow();
  check(f.bot.motion.launches==1&&pullback::calls==1&&f.bot.motion.issued.back().x==40
   &&f.ai.combatFollowPosition.coord_x==40,"moving leader cannot update the captured endpoint or restart its active spline");
  check(partypos::positionCalls==0,"fixed combat arrival does not choose a new position around the moving leader");
  f.bot.x=38.5f;
  check(!f.ai.UpdateCombatFollow()&&f.bot.spline.finalized&&!f.ai.combatFollowTarget,
   "reaching the captured point within 1.5 yards consumes the arrival intent");
  f.leader.x=200;f.bot.x=0;f.bot.motion.m_movementOwnership.BeginUpdate();
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,"leader moving away after arrival never re-arms this combat's follow");}
 {Fixture f;f.beginCombat();f.ai.UpdateCombatFollow();
  f.bot.spline.finalized=true;f.leader.x=100;f.formation.location.coord_x=100;
  check(f.ai.UpdateCombatFollow()&&f.bot.motion.launches==2&&pullback::lastX==40
   &&pullback::lastY==0&&pullback::lastZ==0&&f.bot.motion.issued.back().x==40,
   "a finished short spline may retry only toward the original captured point");}
 {Fixture f;f.leader.x=24;f.formation.location.coord_x=24;f.beginCombat();f.bot.los=false;
  check(f.ai.UpdateCombatFollow()&&f.bot.motion.issued.back().x==24,
   "a captured nearby formation point still moves along its checked path without the old 25-yard leader rule");}
 for(auto command:{"stay","guard"}){Fixture f;f.beginCombat();
  check(f.ai.UpdateCombatFollow(),"combat arrival starts before a later explicit command");
  f.ai.strategies.insert({command,BotState::BOT_STATE_COMBAT});
  check(!f.ai.UpdateCombatFollow()&&f.bot.spline.finalized&&!f.ai.combatFollowTarget,
   "later explicit stay/guard consumes and stops active combat arrival");
  f.ai.strategies.erase({command,BotState::BOT_STATE_COMBAT});
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,"removing a later command cannot restart arrival during the same combat");}
 {Fixture f;f.beginCombat();
  check(!f.ai.HasStrategy("follow",BotState::BOT_STATE_COMBAT)&&f.ai.UpdateCombatFollow(),
   "one-time combat arrival does not need the persistent combat follow strategy");}
 {Fixture f;f.ai.partyInCombat=true;
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==0,"party combat without an admitted edge cannot create a new arrival intent");}
 for(int tank=0;tank<2;++tank){Fixture f;f.bot.tank=tank;f.beginCombat();Unit enemy;
  check(f.ai.UpdateCombatFollow(),"any targetless role can perform its initial combat arrival");
  f.bot.victim=&enemy;
  check(!f.ai.UpdateCombatFollow()&&f.bot.spline.finalized&&!f.ai.combatFollowTarget,
   "acquiring a live enemy consumes arrival and yields to ordinary combat positioning");
  f.bot.victim=nullptr;f.bot.motion.m_movementOwnership.BeginUpdate();
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,"losing that enemy cannot restart the same combat's arrival");}
 for(int kind=0;kind<2;++kind){Fixture f;f.beginCombat();Unit stale;
  if(kind==0)stale.alive=false;else stale.instance=2;f.bot.victim=&stale;
  check(f.ai.UpdateCombatFollow(),"dead or off-instance stale victim cannot suppress initial combat arrival");}
 for(int kind=0;kind<4;++kind){Fixture f;f.beginCombat();
  check(f.ai.UpdateCombatFollow(),"arrival starts before a later encounter position assignment");
  if(kind==0)partypos::mechanic=true;if(kind==1)partypos::wall=true;if(kind==2)partypos::spread=true;if(kind==3)partypos::seat=true;
  check(!f.ai.UpdateCombatFollow()&&!f.ai.combatFollowTarget,"encounter position assignment consumes the pending arrival");
  partypos::mechanic=partypos::wall=partypos::spread=partypos::seat=false;
  f.bot.motion.m_movementOwnership.BeginUpdate();
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,"removing the encounter assignment does not re-arm arrival");}
 {Fixture f;f.beginCombat();f.ai.UpdateCombatFollow();f.owned(MovementOwner::Escape);
  check(!f.ai.UpdateCombatFollow()&&!f.ai.combatFollowTarget
   &&f.bot.motion.OwnsBotMovement(MovementOwner::Escape),"higher-priority movement consumes arrival and retains its own movement");
  f.bot.spline.finalized=true;f.bot.motion.m_movementOwnership.BeginUpdate();
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,"ending higher-priority movement cannot restart arrival");}
 for(int kind=0;kind<9;++kind){Fixture f;f.beginCombat();PullStrategy pull;
  if(kind==0){pull.target=true;f.ai.pull=&pull;}if(kind==1)f.ai.followingPull=true;
  if(kind==2)f.ai.castMove=false;if(kind==3)f.bot.states=UNIT_STAT_CAN_NOT_MOVE;
  if(kind==4)f.bot.charmer=true;if(kind==5)f.bot.taxi=true;if(kind==6)f.bot.motion.locked=true;
  if(kind==7)f.owned(MovementOwner::Escape);if(kind==8)f.ai.partyInCombat=false;
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==0,"openings/casts/control/higher owner prevent combat arrival");}
 for(int kind=0;kind<4;++kind){Fixture f;f.beginCombat();
  if(kind==0)pullback::safe=false;if(kind==1)pullback::points=1;
  if(kind==2)f.bot.motion.launchAccepted=false;if(kind==3)f.bot.motion.launchFinalized=true;
  check(!f.ai.UpdateCombatFollow(),"unsafe/incomplete/rejected/finalized path cannot report combat arrival movement");}
 for(int kind=0;kind<8;++kind){Fixture f;f.beginCombat();Group other;
  if(kind==0)f.leader.group=&other;if(kind==1)f.leader.instance=2;if(kind==2)f.leader.alive=false;
  if(kind==3)f.leader.world=false;if(kind==4)f.ai.follow=&f.bot;if(kind==5)f.bot.instance=f.leader.instance=2;
  if(kind==6)f.leader.guid=4;if(kind==7)f.bot.map=f.leader.map=1;
  check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==0,"changed target identity/group/map/instance cannot run the old arrival intent");}
 for(int kind=0;kind<7;++kind){Fixture f;Group other;
  if(kind==0)f.leader.group=&other;if(kind==1)f.leader.instance=2;if(kind==2)f.leader.alive=false;
  if(kind==3)f.leader.world=false;if(kind==4)f.ai.follow=&f.bot;
  if(kind==5)f.formation.location=WorldLocation();if(kind==6)f.formation.location.mapid=999;
  f.beginCombat();
  check(!f.ai.combatFollowTarget&&!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==0,
   "combat edge never admits an invalid identity or invalid formation snapshot");}
 for(int completed=0;completed<2;++completed){Fixture f;f.beginCombat();
  if(completed){f.bot.x=40;f.ai.UpdateCombatFollow();}
  ObjectGuid const pending=f.ai.combatFollowTarget;
  f.ai.state=BotState::BOT_STATE_NON_COMBAT;f.leader.x=90;f.formation.location.coord_x=90;
  f.ai.UpdateCombatState();
  check(f.ai.state==BotState::BOT_STATE_COMBAT&&f.ai.combatFollowTarget==pending
   &&f.ai.combatFollowPosition.coord_x==40,"noncombat engine recovery during the same party fight never captures a second point");
  if(completed)check(!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==0,"engine recovery cannot re-arm an already completed arrival");}
 {Fixture f;f.beginCombat();check(f.ai.UpdateCombatFollow(),"arrival is pending before reset");
  f.ai.RunResetArrivalWindow();f.leader.x=90;f.formation.location.coord_x=90;
  check(!f.ai.combatFollowTarget&&f.ai.partyInCombat,"reset consumes arrival without inventing a new party combat edge");
  f.ai.UpdateCombatState();
  check(f.ai.state==BotState::BOT_STATE_COMBAT&&!f.ai.combatFollowTarget
   &&f.ai.combatFollowPosition.coord_x==40&&!f.ai.UpdateCombatFollow()&&f.bot.motion.launches==1,
   "reset recovery in the same fight cannot resurrect or recapture the arrival");}
 {Fixture f;f.beginCombat();f.bot.x=40;f.ai.UpdateCombatFollow();
  f.leader.combat=false;f.ai.UpdateCombatState();
  f.leader.x=90;f.formation.location.coord_x=90;f.beginCombat();
  check(f.ai.combatFollowTarget==f.leader.GetObjectGuid()&&f.ai.combatFollowPosition.coord_x==90,
   "a genuinely new party combat edge captures a fresh formation location");}
 {Fixture f;f.ai.leader=true;f.beginCombat();
  check(!f.ai.combatFollowTarget&&f.bot.motion.launches==0,"group leader never admits a follower arrival intent");}
 for(int started=0;started<2;++started){Fixture f;PullStrategy pull;
  pull.pending=!started;pull.started=started;pull.target=true;f.ai.pull=&pull;f.beginCombat();
  check(!f.ai.combatFollowTarget&&f.bot.motion.launches==0,"pending or started pull keeps its opening separate from combat arrival");}
 std::cout<<"Combat recovery: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_root.resolve()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='combat-state-recovery-'))
    out.mkdir(parents=True, exist_ok=True)
    source = (root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    fsm = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    context_source = (root / 'playerbot/strategy/AiObjectContext.h').read_text(encoding='utf-8-sig')
    triggers = (root / 'playerbot/strategy/triggers/BotStateTriggers.cpp').read_text(encoding='utf-8-sig')
    actions = (root / 'playerbot/strategy/actions/BotStateActions.cpp').read_text(encoding='utf-8-sig')
    motion = (root.parents[1] / 'game/MotionGenerators/MotionMaster.cpp').read_text(encoding='utf-8-sig')
    names = ['void PlayerbotAI::OnCombatStarted()', 'bool PlayerbotAI::CanEndCombat()',
             'void PlayerbotAI::OnCombatEnded()', 'void PlayerbotAI::ReleaseEndedCombatMovement()',
             'void PlayerbotAI::OnResurrected()',
             'void PlayerbotAI::UpdateCombatState()', 'bool PlayerbotAI::UpdateCombatFollow()',
             'bool PlayerbotAI::ShouldTankWaitForGroup()']
    functions = '\n'.join(extract(source, name) for name in names)
    transitions = '\n'.join([extract(triggers, 'bool CombatEndTrigger::IsActive()'),
                             extract(actions, 'bool SetNonCombatStateAction::isUseful()'),
                             extract(actions, 'bool SetNonCombatStateAction::Execute(')])
    forbidden = ['Reset(true)', 'CombatStop(', 'CombatStopWithPets(', 'RemoveSomeCooldown(',
                 'RemoveAllCooldowns(', 'RequestPull(', 'PrepareForPull(', 'TeleportTo(',
                 'ResurrectUsingRequestDataInit(', 'ResurrectPlayer(']
    for marker in forbidden:
        assert marker not in functions, marker
    reset = extract(source, 'void PlayerbotAI::Reset(bool full)')
    death = extract(source, 'void PlayerbotAI::OnDeath()')
    teleport = extract(source, 'void PlayerbotAI::HandleTeleportAck()')
    group_init = extract(source, 'void PlayerbotAI::InitializeGroupBehavior(Player* inviter)')
    # Exercise the actual reset prefix without stubbing the unrelated full reset.
    reset_prefix = reset[reset.index('{') + 1:reset.index('    AiObjectContext* context = aiObjectContext;')]
    assert reset_prefix.lstrip().startswith('combatFollowTarget.Clear();')
    assert death[death.index('{') + 1:].lstrip().startswith('combatFollowTarget.Clear();')
    assert teleport.rsplit('Reset();', 1)[-1].strip() == '}'
    assert 'Reset();' in group_init
    reset_state = next(line for line in reset.splitlines() if 'currentState = BotState::BOT_STATE_NON_COMBAT;' in line)
    reset_arrival = '\nvoid PlayerbotAI::RunResetArrivalWindow(){\n' + reset_prefix + reset_state + '\n}\n'
    update = extract(source, 'void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)')
    edge = update.index('UpdateCombatState();')
    assert update.index('HandleCommands();') < edge < update.index('ai::TickCombatPlayerPullback(this)')
    follow = update.index('UpdateCombatFollow()')
    for marker in ['dpsfsm::TickSurvival(', 'ai::encounterposition::TryEmergencyProtection(', 'partypos::MechanicOwnsPosition(bot)']:
        assert update.index(marker) < follow, marker
    assert follow < update.index('UpdateAIReaction(')
    follow_branch = next(line for line in update.splitlines() if 'if (UpdateCombatFollow())' in line)
    assert 'return' not in follow_branch and follow_branch.strip().endswith(';')
    follow_window = '\nvoid PlayerbotAI::RunFollowWindow(){\n' + follow_branch + '''
        ++normalSelectionCalls;
        {MotionMaster::MovementScope combat(*bot->GetMotionMaster(),MovementOwner::Combat);StopMoving();++normalHealCalls;}
        ++normalPrepCalls;
    }\n'''
    internal = extract(source, 'void PlayerbotAI::UpdateAIInternal(uint32 elapsed, bool minimal)')
    assert 'dpsfsm::Tick(this)' in internal
    # Preparation stays in the shared FSM, including direct real party combat.
    tick = extract(fsm, '    static bool TickInner(')
    assert 'PartyInCombat(bot, false)' in tick and 'ClearCombatPrep(m);' in tick
    assert 'TickPrep(' in tick and 'TickUpkeep(' in tick
    party = extract(fsm, '    bool PartyInCombat(Player* bot, bool includeVictim)\n')
    production = '\n'.join(extract(motion, marker) for marker in [
        'void MotionMaster::ForgetBotMotion()', 'void MotionMaster::RefreshBotMotion()',
        'bool MotionMaster::OwnsBotMovement(', 'bool MotionMaster::HoldBotPosition(',
        'bool MotionMaster::CanChangeMovement()', 'void MotionMaster::StopOwnedBotMovement(',
        'void MotionMaster::ResetBotMovement()'])
    macros = '\n'.join(line for line in context_source.splitlines()
                       if line.startswith('#define RESET_AI_VALUE(') or line.startswith('#define AI_VALUE('))
    assert '::AiResetValue(context, name)' in macros
    fixture = STUB.replace('// INSERT_CONTEXT_MACROS', macros)
    fixture += production + '\nnamespace ai::dpsfsm {\n' + party + '\n}\n' + functions + transitions + follow_window + reset_arrival + DRIVER
    cpp, exe = out / 'generated.cpp', out / 'test'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-Wall', '-Wextra', '-Werror',
                            '-Wno-misleading-indentation', '-Wno-unused-parameter',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                            '-I', str(root.parents[1] / 'game'), str(cpp), '-o', str(exe)],
                           capture_output=True, text=True)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stdout + build.stderr, end='')
        return build.returncode
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
    (out / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    (out / 'result.json').write_text(json.dumps({'returncode': run.returncode}, indent=2), encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
