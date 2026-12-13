#!/usr/bin/env python3
"""Execute production manual opener, persistent orders and reach recovery.

Local WSL fixture only. Native area safety, perception, pathfinding and movement
execution are explicit interface stubs, not a real dungeon or navmesh replay.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--check-fsm', action='store_true')
    parser.add_argument('--before-pull-triggers', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='manual-pull-progress-'))
    output.mkdir(parents=True, exist_ok=True)
    strategy = (root / 'playerbot/strategy/generic/PullStrategy.cpp').read_text(encoding='utf-8-sig')
    actions = (root / 'playerbot/strategy/actions/PullActions.cpp').read_text(encoding='utf-8-sig')
    triggers = (args.before_pull_triggers or root / 'playerbot/strategy/triggers/PullTriggers.cpp').read_text(encoding='utf-8-sig')
    request = block(strategy, 'void PullStrategy::RequestPull(')
    # The raid-opening countdown is an external clock; this fixture covers the manual opener.
    request = request.replace('combatmovement::StateOf(ai->GetBot()).openingCountdownAt = 0;', '')
    assert 'manualPullAt =' not in request
    assert 'openingSpell =' not in block(strategy, 'bool PullStrategy::RefreshManualPullOpener()')
    assert 'CanStartDamageArea' not in block(strategy, 'bool PullStrategy::RefreshManualPullOpener()')
    for marker in ['bool PullStartAction::Execute(', 'bool PullAction::Execute(', 'bool ReachPullAction::Execute(']:
        assert 'RefreshManualPullOpener()' in block(actions, marker)
    reach = block(actions, 'bool ReachPullAction::Execute(')
    assert 'MovePoint(' not in reach and 'noPath' not in reach
    assert 'FindNearbyCastPosition' in reach and '&& !bot->movespline->Finalized()' in reach
    if args.check_fsm:
        fsm = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
        pump = (root / 'playerbot/strategy/FsmPullActions.cpp').read_text(encoding='utf-8-sig')
        assert 'TickPull(ai)' in fsm and 'opening->RefreshManualPullOpener()' in pump

    fixture = r'''
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>
#include "playerbot/PullbackTrail.h"
using uint32=uint32_t;using uint8=uint8_t;using uint64=uint64_t;
// INSERT_SPELL_CAST_RESULT
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,CREATURE_TYPE_UNDEAD=6,
 CREATURE_TYPE_DEMON=3,CREATURE_TYPE_HUMANOID=7,POWER_MANA=0,FORM_BATTLESTANCE=1,
 FORM_BEAR=5,FORM_DIREBEAR=8,TYPEID_UNIT=1,DIST_CALC_NONE=0,MAX_EFFECT_INDEX=3,
 TARGET_UNIT_ENEMY=6,CHASE_MOTION_TYPE=1,UNIT_STAT_MELEE_ATTACKING=1};
constexpr int UNIT_FIELD_FLAGS=0;
constexpr float ATTACK_DISTANCE=5,BASE_MELEERANGE_OFFSET=1;
constexpr float kPullRangeShorten=2;
using ShapeshiftForm=int;
struct ObjectGuid {uint32 value=0;ObjectGuid()=default;ObjectGuid(uint32 v):value(v){}
 explicit operator bool()const{return value!=0;}bool IsEmpty()const{return !value;}
 void Clear(){value=0;}bool operator==(ObjectGuid g)const{return value==g.value;}
 bool operator!=(ObjectGuid g)const{return !(*this==g);}};
time_t clockNow=100;time_t PullTime(time_t*){return clockNow;}
#define time PullTime
struct SpellEntry {uint32 Id=0,Category=0,StartRecoveryCategory=133;uint32 EffectChainTarget[3]{},EffectImplicitTargetA[3]{};int cost=100;};
std::map<uint32,SpellEntry> spells;
namespace ai::pullback {struct Point {float x=0,y=0,z=0;};}
struct Spline {bool finalized=true,initialized=true,cyclic=false;uint32 id=1;int reached=1;
 std::vector<ai::pullback::Point> points{{0,0,0},{10,0,0},{10,10,0},{20,10,0}};
 bool Initialized()const{return initialized;}bool isCyclic()const{return cyclic;}
 Spline const& _Spline()const{return *this;}int first()const{return 0;}int last()const{return int(points.size())-1;}
 ai::pullback::Point const& getPoint(int i)const{return points.at(i);}int GetRawPathIndex()const{return reached;}
 bool Finalized()const{return finalized;}uint32 GetId()const{return id;}};
struct Unit {ObjectGuid guid{2};int type=CREATURE_TYPE_HUMANOID,map=585;
 bool alive=true,world=true,attackable=true,damageAllowed=true,evade=false,los=true;
 float distance=29,reach=2;Unit* selectedTarget=nullptr;
 ObjectGuid GetObjectGuid(){return guid;}uint32 GetGUIDLow(){return guid.value;}uint32 GetEntry(){return 24685;}
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map;}
 int GetTypeId(){return TYPEID_UNIT;}int GetCreatureType(){return type;}float GetCombatReach(){return reach;}
 uint32 GetUInt32Value(int){return 0;}
 struct Combat {Unit* unit;bool IsInEvadeMode(){return unit->evade;}};
 Combat GetCombatManager(){return {this};}
 float GetDistance(Unit*){return distance;}bool IsNonMeleeSpellCasted(bool){return false;}
 bool IsInCombat(){return false;}Unit* GetTarget(){return selectedTarget;}Unit* GetVictim(){return nullptr;}
 bool hasUnitState(int){return false;}bool CanReachWithMeleeAttack(Unit* u){return u->distance<=5;}
};
enum class MovementOwner {ManualPull,Opening};
struct Player;struct PlayerbotAI;struct PullStrategy;
struct GroupReference {Player* getSource(){return nullptr;}GroupReference* next(){return nullptr;}};
struct Group {GroupReference* GetFirstMember(){return nullptr;}};
struct ChaseMovementGenerator {bool combat=true;float offset=0,angle=0;bool IsCombat()const{return combat;}float GetOffset()const{return offset;}float GetAngle()const{return angle;}};
struct MotionMaster {Player* bot=nullptr;Unit* target=nullptr;bool allowed=true,manualOwner=true,chaseAllowed=true;int type=0,chases=0,stops=0;float gap=0;ChaseMovementGenerator chase;
 struct MovementScope {MovementScope(MotionMaster&,MovementOwner){}};
 bool CanChangeMovement(){return allowed;}int GetCurrentMovementGeneratorType(){return type;}
 bool OwnsBotMovement(MovementOwner){return manualOwner;}
 ChaseMovementGenerator const* GetCurrent()const{return &chase;}
 void Clear(bool){type=0;target=nullptr;}
 void StopOwnedBotMovement(MovementOwner);void MoveChase(Unit*,float,float,bool=false,bool=false,bool=true);
};
struct Player:Unit {PlayerbotAI* ai=nullptr;int cls=CLASS_PALADIN,form=FORM_BATTLESTANCE,power=1000;
 bool combat=false,ready=true,tank=true;Spline spline;Spline* movespline=&spline;MotionMaster motion;
 uint32 ownCD=0,categoryCD=0,gcdCD=0;bool permanentCD=false;
 void GetCooldownRemainingMs(SpellEntry const&,uint32& own,uint32& category,uint32& gcd,bool& permanent){
  own=ownCD;category=categoryCD;gcd=gcdCD;permanent=permanentCD;}
 Player(){guid=ObjectGuid{203};motion.bot=this;}
 int getClass(){return cls;}int GetShapeshiftForm(){return form;}bool IsInCombat(){return combat;}
 bool HasAura(int){return false;}bool IsSpellReady(uint32){return ready;}int GetPower(int){return power;}
 int GetMaxPower(int){return 1000;}bool CanAttackSpell(Unit* u){return u->attackable;}
 float GetDistance(Unit* u){return u->distance;}float GetDistance(Unit* u,bool,int){return u->distance*u->distance;}
 float GetDistance(float,float,float){return 0;}Group* GetGroup(){return nullptr;}
 std::vector<Unit*> getAttackers(){return {};}
 bool IsWithinLOSInMap(Unit* u,bool){return u->los;}MotionMaster* GetMotionMaster(){return &motion;}
 float GetAngle(Unit*){return 0;}char const* GetName(){return "tank";}
 uint32 GetMapId(){return map;}uint32 GetInstanceId(){return 6;}bool IsBeingTeleported(){return false;}void* GetTransport(){return nullptr;}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return false;}
};
void MotionMaster::StopOwnedBotMovement(MovementOwner){++stops;type=0;bot->spline.finalized=true;}
void MotionMaster::MoveChase(Unit* u,float g,float a,bool,bool,bool combat){++chases;if(!chaseAllowed)return;target=u;type=CHASE_MOTION_TYPE;gap=g;chase.offset=g;chase.angle=a;chase.combat=combat;bot->spline.finalized=false;++bot->spline.id;}
struct PositionEntry {float x=0,y=0,z=0;bool isSet(){return false;}};
using PositionMap=std::map<std::string,PositionEntry>;
struct Context {PositionMap positions;template<class T>struct Value {T value{};T Get(){return value;}};
 Value<ObjectGuid> target;std::map<std::string,Value<uint32>> ids;
 template<class T>Value<T>* GetValue(std::string,std::string qualifier=""){
  if constexpr(std::is_same_v<T,uint32>)return &ids[qualifier];else return &target;}
};using AiObjectContext=Context;
struct PlayerbotAI {Player* bot;Unit* target=nullptr;PullStrategy* pull=nullptr;Context ctx;
 bool seal=false,knowsSingle=true,knowsSeal=true,knowsExorcism=false,areaSafe=true,move=true,prepared=true,canCast=true;
 std::vector<std::string> notices;
 int areaChecks=0,castCalls=0;bool startsCharge=false;float minimumRange=0;Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &ctx;}
 bool IsTank(Player* p){return p->tank;}bool HasSpell(std::string const& s){
  if(s=="judgement"||s=="judgement of light")return knowsSingle;
  if(s=="seal of righteousness")return knowsSeal;
  return s=="exorcism"&&knowsExorcism;}
 bool IsRanged(Player*){return false;}float GetRange(char const*){return 30;}
 template<class... T>bool HasAnyAuraOf(T...){return seal;}
 bool CanCastSpell(char const*,Unit*,int,void*,bool){return true;}
 bool CanCastSpell(std::string const&,Unit*,int){return canCast;}
 bool CastSpell(std::string const&,Unit*){
  ++castCalls;
  if(canCast&&startsCharge){bot->spline.finalized=false;++bot->spline.id;}
  return canCast;
 }
 bool CanCastSpell(uint32,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult* result){*result=canCast?SPELL_CAST_OK:SPELL_FAILED_NOT_READY;return canCast;}
 template<class... T>void TellPlayerNoFacing(Player*,std::string const& text,T...){notices.push_back(text);}
 bool HasStrategy(char const*,int){return false;}Unit* GetUnit(ObjectGuid){return target;}
 bool CanMove(){return move;}int GetState(){return 0;}void StopMoving(){bot->spline.finalized=true;}
 bool GetSpellRange(std::string const& s,float* maximum,float* minimum=nullptr,Unit* =nullptr){
  *maximum=(s=="judgement"||s=="judgement of light")?10.f:30.f;if(minimum)*minimum=minimumRange;return true;}
 static bool PullAdmissionTraceEnabled(){return false;}
};
namespace BotState {constexpr int BOT_STATE_COMBAT=1;}
struct Spell {using Gate=bool(*)(Player*,SpellEntry const*,void*,Unit*,uint32);static Gate& BotCastGateProvider(){static Gate gate=nullptr;return gate;}
 static int CalculatePowerCost(SpellEntry const* s,Player*){return s->cost;}};
struct Facade {SpellEntry const* LookupSpellInfo(uint32 id){auto i=spells.find(id);return i==spells.end()?nullptr:&i->second;}
 Unit* GetChaseTarget(Player* p){return p->motion.target;}}sServerFacade;
struct Logger {int lines=0;template<class... T>void outError(T...){++lines;}}sLog;
namespace PlayerbotSecurityLevel {constexpr int PLAYERBOT_SECURITY_ALLOW_ALL=0;}
struct ObjectMgr {Player* requester=nullptr;Player* GetPlayer(ObjectGuid){return requester;}}sObjectMgr;
namespace WorldTimer {uint32 getMSTime(){return uint32(clockNow*1000);}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
namespace ai {namespace dpsfsm {bool CanStartDamageArea(Player*,SpellEntry const*,Unit*);
 bool CanExecutePreparedPull(PlayerbotAI* a,Unit*){return a->prepared;}}
 namespace partypos {constexpr float IDLE_MOB_MARGIN=3;}}
namespace ai::pullback {bool Returning(Player*){return false;}}
namespace dpsfsm=ai::dpsfsm;namespace partypos=ai::partypos;namespace pullback=ai::pullback;
namespace ai::spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit*){return true;}}
namespace spelladmission=ai::spelladmission;
struct PossibleAttackTargetsValue {static bool AllowsDamageTarget(Unit* u,Player*){return u->damageAllowed;}
 static bool AllowsTarget(Unit*,Player*){return true;}};
struct PullStrategy {enum class OpeningMode {Automatic,Ranged,Push};PlayerbotAI* ai;
 OpeningMode openingMode=OpeningMode::Ranged;std::string pullActionName="avenger's shield",preActionName,openingSpell,status;
 ObjectGuid manualPullTarget{2},manualPullRequester{17},openingSpellTarget,feedbackTarget;
 time_t manualPullAt=100,pullStartTime=100;bool pendingToStart=true,acceptedPlayerPull=false;
 uint64 playerPullCommandId=0;
 bool playerPullback=false,playerPullbackReturning=false;uint32 playerPullbackMap=585,playerPullbackInstance=6;
 ai::PullbackTrail<ai::pullback::Point> playerPullbackTrail;
 uint32 manualPullSpline=0,manualPullDiagnosticAt=0,manualPullNoticeAt=0;
 static PullStrategy* Get(PlayerbotAI* a){return a->pull;}bool HasPendingManualPull()const{return pendingToStart&&!manualPullRequester.IsEmpty();}
 bool HasPendingPlayerOpening()const{return HasPendingManualPull()&&openingMode!=OpeningMode::Automatic;}
 bool IsCloseBossPull(Unit* =nullptr)const{return false;}OpeningMode GetOpeningMode()const{return openingMode;}
 bool IsPullPendingToStart()const{return pendingToStart;}static int GetMaxPullTime(){return 15;}
 bool HasPullStarted()const{return pullStartTime>0;}time_t GetPullStartTime()const{return pullStartTime;}
 bool IsPlayerPullback()const{return playerPullback;}
 Unit* GetTarget()const{return ai->target;}void SetTarget(Unit* u){ai->target=u;ai->ctx.target.value=u?u->guid:ObjectGuid{};}
 void ClearManualPull(){manualPullTarget.Clear();manualPullRequester.Clear();manualPullAt=0;openingSpell.clear();openingSpellTarget.Clear();}
 void ClearFeedback(){}void RecordPlayerPullbackPath();void ReportStatus(std::string const& s){status=s;}
 void SetManualPullMovement(uint32 id){manualPullSpline=id;}bool IsManualPullMoving()const;
 std::string GetPullActionName()const;std::string GetSpellName()const{return GetPullActionName();}
 std::string GetPreActionName()const;bool UsesMeleeFallback(Unit* target)const;float GetRange(){return GetPullActionName()=="judgement"?10.f:30.f;}
 char const* GetManualPullFailure()const;bool RefreshManualPullOpener();bool IsManualPullTarget(Unit*)const;
 void ReportManualPullSpellFailure(std::string const&,Unit*,SpellCastResult,int,char const* =nullptr);void ReportManualPullFailure(char const*)const;
 void RequestPull(Unit*,bool=true);enum{TRACE_REQUEST};template<class... T>void TracePull(T...){}
 void AllowManualPull(Unit*,Player*,OpeningMode=OpeningMode::Automatic);
};
bool ai::dpsfsm::CanStartDamageArea(Player* p,SpellEntry const*,Unit*){++p->ai->areaChecks;return p->ai->areaSafe;}
template<class... T>void TraceAdmissionPullState(T...){}
#define AI_VALUE(T,N) context->GetValue<T>(N)->Get()
'''
    request_markers = {'void PullStrategy::RequestPull('}
    for marker in ['std::string PullStrategy::GetPullActionName() const',
                   'bool PullStrategy::UsesMeleeFallback(',
                   'std::string PullStrategy::GetPreActionName() const',
                   'char const* PullStrategy::GetManualPullFailure() const',
                   'bool PullStrategy::RefreshManualPullOpener()',
                   'void PullStrategy::ReportManualPullSpellFailure(',
                   'void PullStrategy::ReportManualPullFailure(',
                   'bool PullStrategy::IsManualPullTarget(Unit* target) const',
                   'bool PullStrategy::IsManualPullMoving() const',
                   'void PullStrategy::RecordPlayerPullbackPath()',
                   'void PullStrategy::AllowManualPull(',
                   'void PullStrategy::RequestPull(']:
        fixture += (request if marker in request_markers else block(strategy, marker)) + '\n'
    fixture += r'''
namespace ai::partypos {bool candidate=true;int searches=0;float lastMaximum=0;
 bool FindNearbyCastPosition(Player*,Unit*,float,float maximum,float& x,float& y,float& z,char const** failure){
  ++searches;lastMaximum=maximum;x=3;y=0;z=0;if(failure)*failure=candidate?nullptr:"route";return candidate;}}
struct Event{};
bool ExecutePullLeaf(PlayerbotAI* ai,std::string const& name,Event&){
 if(name!="dire bear form")return false;
 ai->bot->form=FORM_DIREBEAR;
 return true;
}
struct ReachPullAction {PlayerbotAI* ai;Player* bot;bool useful=true,pathAllowed=true;int moves=0;
 explicit ReachPullAction(PlayerbotAI* a):ai(a),bot(a->bot){}
 bool isUseful(){return useful;}bool Execute(Event&);
 bool MoveTo(uint32,float,float,float,bool=false,bool=false,bool noPath=false,bool=false){
  if(noPath){std::exit(3);}++moves;if(!pathAllowed)return false;bot->spline.finalized=false;++bot->spline.id;return true;}
};
'''
    fixture += block(actions, 'float PullMaxDistance(') + '\n' + reach + '\n'
    fixture += r'''
#undef AI_VALUE
#define AI_VALUE(T,N) ai->GetAiObjectContext()->positions
struct PullEndTrigger {PlayerbotAI* ai;Player* bot;explicit PullEndTrigger(PlayerbotAI* a):ai(a),bot(a->bot){}
 bool IsActive();};
'''
    fixture += block(triggers, 'bool PullEndTrigger::IsActive()') + '\n'
    fixture += r'''
int main(){
 int checks=0,failures=0;auto check=[&](bool ok,char const* label){++checks;if(!ok){++failures;std::cout<<"FAIL "<<label<<"\n";}};
 SpellEntry shield;shield.Id=31935;shield.EffectChainTarget[0]=3;shield.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;spells[31935]=shield;
 SpellEntry exorcism;exorcism.Id=27138;spells[27138]=exorcism;
 Player bot;Unit target;PlayerbotAI ai{&bot};bot.ai=&ai;ai.target=&target;PullStrategy pull{&ai};ai.pull=&pull;
 ai.ctx.ids["avenger's shield"].value=31935;ai.ctx.ids["exorcism"].value=27138;sObjectMgr.requester=&bot;
 bot.combat=true;pull.RequestPull(&target);
 check(bot.combat&&pull.IsPullPendingToStart(),"queued pull preserves core combat state while accepting an opening");
 bot.combat=false;
 check(pull.RefreshManualPullOpener()&&pull.GetSpellName()=="avenger's shield","safe chain unchanged");
 ai.areaSafe=false;check(pull.RefreshManualPullOpener()&&!pull.GetManualPullFailure(),"manual unsafe chain keeps command pending");
 check(pull.GetSpellName()=="avenger's shield"&&pull.GetPreActionName().empty(),"unsafe chain never changes opener or seal");
 check(pull.manualPullAt==100&&bot.motion.stops==0,"continued command preserves absolute start and native movement ownership");
 ai.areaSafe=true;
 for(clockNow=102;clockNow<145;clockNow+=2){pull.RequestPull(&target,true);check(pull.manualPullAt==100,"retry retains accepted command timestamp");}
 clockNow=145;check(pull.RefreshManualPullOpener()&&!pull.GetManualPullFailure()&&pull.IsManualPullTarget(&target),"valid pending order remains live after 45 seconds");
 clockNow=200;bot.categoryCD=123000;check(pull.RefreshManualPullOpener()&&pull.IsManualPullTarget(&target),"long native cooldown preserves selected manual order");
 auto reset=[&](){clockNow=100;pull=PullStrategy{&ai};ai.pull=&pull;ai.target=&target;target=Unit{};
  ai.areaSafe=true;ai.knowsSingle=true;ai.knowsSeal=true;ai.knowsExorcism=false;ai.seal=false;ai.prepared=true;ai.move=true;ai.canCast=true;ai.minimumRange=0;ai.notices.clear();
  bot.ownCD=bot.categoryCD=bot.gcdCD=0;bot.permanentCD=false;
  bot.alive=true;bot.motion.allowed=true;bot.motion.chaseAllowed=true;bot.motion.type=0;bot.spline.finalized=true;bot.motion.chases=0;bot.motion.stops=0;
  partypos::candidate=true;partypos::searches=0;};
 reset();Player requester;requester.guid=ObjectGuid{17};pull.AllowManualPull(&target,&requester);pull.RequestPull(&target);
 PullEndTrigger end(&ai);clockNow=116;
 check(pull.GetOpeningMode()==PullStrategy::OpeningMode::Automatic&&pull.HasPendingManualPull(),"requester-bearing do command retains actual Automatic pending state");
 check(!end.IsActive(),"pending manual Automatic command survives ordinary 15 second timeout");
 clockNow=400;check(!end.IsActive(),"pending manual Automatic command survives long cooldown without repeated RequestPull");
 target.evade=true;check(end.IsActive(),"pending manual Automatic evade still ends immediately");target.evade=false;
 target.alive=false;check(end.IsActive(),"pending manual Automatic dead target still ends immediately");target.alive=true;
 bot.alive=false;check(end.IsActive(),"pending manual Automatic dead bot still ends immediately");bot.alive=true;
 reset();pull.openingMode=PullStrategy::OpeningMode::Automatic;pull.manualPullRequester.Clear();target.selectedTarget=&bot;clockNow=114;
 check(!end.IsActive(),"autonomous Automatic pull remains pending before 15 seconds");
 clockNow=115;check(end.IsActive(),"autonomous Automatic pull retains 15 second timeout");
 reset();pull.openingMode=PullStrategy::OpeningMode::Automatic;pull.pendingToStart=false;pull.manualPullRequester.Clear();clockNow=115;
 check(end.IsActive(),"started manual Automatic pull retains ordinary post-start timeout");
 reset();ai.areaSafe=false;bot.categoryCD=3210;check(pull.RefreshManualPullOpener()&&pull.GetSpellName()=="avenger's shield"&&ai.notices.back().find("还差4秒")!=std::string::npos,"cooldown is rounded up to readable seconds without replacing shield");
 check(pull.status.find("区域检查")==std::string::npos&&pull.status.find("核心结果")==std::string::npos,"cooldown message omits internal diagnostic gates");
 auto notices=ai.notices.size();check(pull.RefreshManualPullOpener()&&ai.notices.size()==notices,"cooldown notice throttles per command");
 reset();bot.ownCD=2100;bot.gcdCD=990;check(pull.RefreshManualPullOpener()&&pull.status.find("还差3秒")!=std::string::npos&&pull.status.find("毫秒")==std::string::npos,"report longest actual cooldown in seconds without internal counters");
 reset();ai.areaSafe=false;ai.prepared=false;check(pull.RefreshManualPullOpener(),"preparation is allowed before checking chain footprint");
 reset();ai.areaSafe=false;ai.canCast=false;check(pull.RefreshManualPullOpener(),"native range or LOS admission can recover before chain footprint");
 reset();pull.ReportManualPullSpellFailure("avenger's shield",&target,SPELL_FAILED_LINE_OF_SIGHT,1);
 check(pull.status.find("被墙挡住了")!=std::string::npos&&pull.status.find("avenger")==std::string::npos,"wall failure explains the cause without an English skill name");
 reset();pull.ReportManualPullSpellFailure("avenger's shield",&target,SPELL_FAILED_OUT_OF_RANGE,1);
 check(pull.status.find("目标太远")!=std::string::npos,"range failure uses player language");
 reset();pull.ReportManualPullSpellFailure("avenger's shield",&target,SPELL_FAILED_NO_POWER,1);
 check(pull.status.find("不够")!=std::string::npos,"resource failure is understandable");
 reset();pull.ReportManualPullFailure("目标或自身状态已失效");
 check(ai.notices.back()=="已取消开怪：目标或自身状态已失效。","cancellation has no numeric diagnostics or internal prefix");
 reset();target.type=CREATURE_TYPE_DEMON;ai.knowsExorcism=true;pull.RequestPull(&target);
 ai.areaSafe=false;check(pull.RefreshManualPullOpener()&&pull.GetSpellName()=="exorcism","native demon exorcism is kept and not treated as chain");
 reset();target.alive=false;check(!pull.RefreshManualPullOpener()&&pull.GetManualPullFailure(),"dead target fails immediately");
 reset();target.damageAllowed=false;check(pull.RefreshManualPullOpener()&&!pull.GetManualPullFailure(),"temporary damage immunity preserves manual order");
 reset();target.evade=true;check(!pull.RefreshManualPullOpener()&&pull.GetManualPullFailure(),"evading target fails immediately");
 reset();pull.manualPullRequester.Clear();check(pull.RefreshManualPullOpener()&&pull.GetSpellName()=="avenger's shield","automatic chain admission untouched");
 reset();ai.minimumRange=8;target.distance=6;pull.preActionName="battle stance";bot.ownCD=30000;
 check(pull.UsesMeleeFallback(&target)&&pull.GetPreActionName().empty(),"actual ranged minimum bypasses only ranged prerequisite");
 check(pull.RefreshManualPullOpener()&&pull.status.empty()&&ai.notices.empty(),"melee fallback does not wait for ranged cooldown");
 check(pull.GetOpeningMode()==PullStrategy::OpeningMode::Ranged&&pull.IsManualPullTarget(&target)&&pull.HasPendingManualPull(),"fallback predicate preserves ranged target and pending reservation");
 ReachPullAction close(&ai);Event closeEvent;
 check(close.Execute(closeEvent)&&bot.motion.gap==0&&bot.motion.chases==1&&!partypos::searches&&!close.moves,"inside minimum but outside melee uses zero gap chase without retreat search");
 ai.minimumRange=0;
 check(!pull.UsesMeleeFallback(&target)&&pull.GetPreActionName()=="battle stance","zero minimum restores normal ranged prerequisite");
 reset();ReachPullAction reach(&ai);Event event;
 check(reach.Execute(event)&&pull.GetSpellName()=="avenger's shield"&&bot.motion.chases==1&&bot.motion.gap==26,"shield retains native opening range");
 int const chases=bot.motion.chases;check(reach.Execute(event)&&bot.motion.chases==chases,"running same chase is reused");
 bot.spline.finalized=true;check(reach.Execute(event)&&bot.motion.chases==chases+1,"finalized chase is restarted instead of fake progress");
 reset();ai.areaSafe=true;target.los=false;bot.motion.type=CHASE_MOTION_TYPE;bot.motion.target=&target;
 ReachPullAction los(&ai);check(los.Execute(event)&&partypos::searches==1&&los.moves==1&&bot.motion.chases==0,"nearby LOS position uses POINT without native chase");
 check(pull.manualPullSpline==bot.spline.id&&partypos::lastMaximum==28,"LOS move retains manual movement and actual range");
 reset();ai.areaSafe=true;target.los=false;target.distance=60;partypos::candidate=false;ReachPullAction noPoint(&ai);
 check(noPoint.Execute(event)&&partypos::searches==1&&noPoint.moves==0&&bot.motion.chases==1,"distant occluded target with no local cast point proceeds through native chase");
 check(pull.HasPendingManualPull()&&pull.IsManualPullTarget(&target)&&pull.GetSpellName()=="avenger's shield"&&pull.manualPullSpline==bot.spline.id,"native approach preserves pending command original opener and movement tracking");
 check(noPoint.Execute(event)&&bot.motion.chases==1&&partypos::searches==1,"running native approach is retained without another local search or chase");
 reset();target.los=false;target.distance=60;partypos::candidate=false;bot.motion.chaseAllowed=false;ReachPullAction noNativeRoute(&ai);
 check(!noNativeRoute.Execute(event)&&noNativeRoute.moves==0&&bot.motion.chases==1&&bot.spline.finalized&&pull.HasPendingManualPull(),"native path rejection keeps command pending and never forces a route");
 reset();ai.areaSafe=true;target.los=false;ReachPullAction noRoute(&ai);noRoute.pathAllowed=false;
 check(!noRoute.Execute(event)&&noRoute.moves==1&&bot.motion.chases==0,"execution path rejection remains a failure");
 reset();ai.areaSafe=true;target.los=false;bot.motion.allowed=false;ReachPullAction owner(&ai);
 check(!owner.Execute(event)&&partypos::searches==0&&owner.moves==0,"movement owner rejection does not move");
 check(!ai.notices.empty()&&ai.notices.back().find("正在找路")!=std::string::npos&&ai.notices.back().find("核心结果")==std::string::npos,"movement wait uses plain language without internal result codes");
 reset();ai.prepared=false;ReachPullAction prep(&ai);check(!prep.Execute(event)&&bot.motion.chases==0,"preparation gate retained");
 reset();clockNow=145;ReachPullAction delayed(&ai);check(delayed.Execute(event)&&bot.motion.chases==1,"delayed valid manual command can still reach");
 reset();bot.cls=CLASS_DRUID;bot.form=0;pull.preActionName="dire bear form";
 pull.openingMode=PullStrategy::OpeningMode::Push;
 ReachPullAction bear(&ai);
 check(bear.Execute(event)&&bot.form==FORM_DIREBEAR&&ai.castCalls==0&&bot.motion.chases==0,"push prepares bear form before approaching");
 check(bear.Execute(event)&&ai.castCalls==1&&bot.motion.chases==1,"charge without new movement continues with native chase");
 reset();bot.form=FORM_BEAR;pull.preActionName="dire bear form";
 pull.openingMode=PullStrategy::OpeningMode::Push;ai.startsCharge=true;
 check(bear.Execute(event)&&ai.castCalls==2&&bot.motion.chases==0&&pull.IsManualPullMoving(),"bear push keeps a launched charge spline");
 reset();pull.pendingToStart=false;clockNow=116;check(!pull.IsManualPullTarget(&target),"existing post-start time window remains bounded");
 auto pointTrail=[&](){reset();pull.playerPullback=true;pull.playerPullbackTrail.Begin({0,0,0});
  bot.motion.type=0;bot.motion.manualOwner=true;bot.spline.finalized=false;bot.spline.reached=1;pull.manualPullSpline=bot.spline.id;};
 std::vector<ai::pullback::Point> route;
 pointTrail();pull.RecordPlayerPullbackPath();pull.playerPullbackTrail.Finish({10,5,0});
 check(pull.playerPullbackTrail.ReturnPath({10,5,0},route)&&route.size()==3&&route[1].x==10&&route[1].y==0&&route.back().x==0,"owned POINT records passed corner and actual position");
 check(std::none_of(route.begin(),route.end(),[](auto const& p){return p.x==20||p.y==10;}),"unwalked POINT endpoint and future corner are excluded");
 pointTrail();pull.manualPullSpline=bot.spline.id+1;pull.RecordPlayerPullbackPath();pull.playerPullbackTrail.Finish({10,5,0});
 check(!pull.playerPullbackTrail.ReturnPath({10,5,0},route),"unrecognized POINT spline is not accepted as walked evidence");
 pointTrail();bot.motion.manualOwner=false;pull.RecordPlayerPullbackPath();pull.playerPullbackTrail.Finish({10,5,0});
 check(!pull.playerPullbackTrail.ReturnPath({10,5,0},route),"POINT owned by another movement action is excluded");
 pointTrail();pull.RecordPlayerPullbackPath();bot.spline.finalized=true;bot.motion.manualOwner=false;
 pull.RecordPlayerPullbackPath();pull.playerPullbackTrail.Finish({20,10,0});
 check(pull.playerPullbackTrail.ReturnPath({20,10,0},route)&&route.size()==4,"recorded live POINT recovers walked corners after native ownership ends");
 std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
'''
    spell_defines = (root.parents[1] / 'game/Spells/SpellDefines.h').read_text(encoding='utf-8-sig')
    fixture = fixture.replace('// INSERT_SPELL_CAST_RESULT', block(spell_defines, 'enum SpellCastResult') + ';')
    cpp = output / 'generated.cpp'
    cpp.write_text(fixture, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                            '-Wno-missing-field-initializers', '-Wno-unused-parameter', '-fsanitize=undefined',
                            '-fno-sanitize-recover=all', '-I', str(root), str(cpp), '-o', str(output / 'test')],
                           capture_output=True, text=True)
    (output / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    if built.returncode:
        print(built.stdout + built.stderr)
        return built.returncode
    ran = subprocess.run([str(output / 'test')], capture_output=True, text=True, timeout=20)
    (output / 'results.txt').write_text(ran.stdout + ran.stderr, encoding='utf-8')
    print(ran.stdout + ran.stderr, end='')
    print('wiring=passed' + (' including FSM refresh' if args.check_fsm else ' (FSM integration not checked)'))
    return ran.returncode


if __name__ == '__main__':
    raise SystemExit(main())
