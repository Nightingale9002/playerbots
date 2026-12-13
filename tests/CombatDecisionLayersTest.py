import re
#!/usr/bin/env python3
"""Run complete production decision layers against explicit engine facts in WSL.

World scans, snapshot measurements, CC selection and native cast answers are
fixtures. Dispatch, AOE iteration, single-target ranking, casting/cache helpers
and single-target multidot guards are production C++, not a Python model.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth, mode = 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed production block: ' + marker)
        char, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if char == '\\':
                pos += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


FIXTURE = r'''
#include <algorithm>
#include <any>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
namespace targetpolicy=ai::targetpolicy;
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;using uint64=uint64_t;using ObjectGuid=unsigned;
constexpr uint8 EFFECT_MASK_ALL=(1<<0)|(1<<1)|(1<<2);
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_HUNTER=3,CLASS_ROGUE=4,CLASS_PRIEST=5,
 CLASS_SHAMAN=7,CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_DRUID=11,FORM_CAT=1,
 CURRENT_AUTOREPEAT_SPELL=2,TRIGGERED_NONE=0,UNIT_STAT_CHASE=1,UNIT_STAT_FOLLOW=2,
 UNIT_STAT_MELEE_ATTACKING=16,UNIT_STAT_CHASE_MOVE=4,UNIT_STAT_FOLLOW_MOVE=8,UNIT_STAND_STATE_STAND=0,DIST_CALC_COMBAT_REACH=0,DIST_CALC_NONE=1};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_DONT_REPORT,SPELL_FAILED_TARGET_FRIENDLY,
 SPELL_FAILED_TARGET_ENEMY,SPELL_FAILED_NO_POWER,SPELL_FAILED_OUT_OF_RANGE,
 SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_NOT_READY,SPELL_FAILED_IMMUNE,SPELL_FAILED_BAD_TARGETS,
 SPELL_FAILED_CASTER_AURASTATE};
enum class Spec {Other,Fire,Frost,Affliction,Demonology,Destruction,Shadow,Feral,Balance};
enum class TickResult {Decline,Acted,Hold};
namespace BotState {constexpr int BOT_STATE_COMBAT=1;}
struct Unit;struct Player;struct PlayerbotAI;struct BotMem;struct Snapshot;
struct Event {std::string kind;ObjectGuid target;uint32 spell;};
std::vector<Event> events;
void event(std::string kind,Unit* target=nullptr,uint32 spell=0);
constexpr int MAX_EFFECT_INDEX=3;
constexpr int SPELL_AURA_PERIODIC_DAMAGE=3;
constexpr int SPELL_AURA_MOD_DECREASE_SPEED=33;
struct SpellEntry {uint32 Id=0;int castTime=0;bool channel=false;
 uint32 EffectApplyAuraName[MAX_EFFECT_INDEX]={0,0,0};
 int32 EffectBasePoints[MAX_EFFECT_INDEX]={0,0,0};
 uint32 EffectDieSides[MAX_EFFECT_INDEX]={1,1,1};
 uint32 EffectAmplitude[MAX_EFFECT_INDEX]={0,0,0};
 uint32 duration=0;bool damage=true;};
using SpellEffectIndex=int;
bool IsSpellEffectDamage(SpellEntry const& spell,SpellEffectIndex index){return spell.damage && index==0;}
std::map<uint32,SpellEntry> spellBook;
std::map<std::string,uint32> spellIds={{"control",100},{"chain lightning",200},{"ground",201},
 {"corruption",300},{"shadow word: pain",301},{"vampiric touch",302},{"immolate",303},{"moonfire",304},{"seed of corruption",600}};
static int32 GetSpellDuration(SpellEntry const* sp){return sp?int32(sp->duration):0;}
static int32 GetSpellCastTime(SpellEntry const* sp,void*){return sp?sp->castTime:0;}
struct GroupReference {Player* member=nullptr;GroupReference* following=nullptr;
 Player* getSource(){return member;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct ThreatManager {float threat=1;float getThreat(Player*){return threat;}};
enum class MovementOwner {Pullback,Combat};
struct Motion {void Clear(bool){}void StopOwnedBotMovement(MovementOwner){event("stop-combat-movement");}};
struct MotionMaster {struct MovementScope {MovementScope(Motion&,MovementOwner){}};};
struct Unit {
 ObjectGuid guid=0;uint32 map=1,entry=1;unsigned ignore=0;
 bool requiresFacing=false,attackRefused=false,alive=true,world=true,attackable=true,engaged=true,idleAllowed=false,orderedFocus=false,damageAllowed=true,
  protectedControl=false,threatHold=false,cc=false,breakable=false,star=false,skull=false,melee=false;
 int rank=0,areaCount=3;float health=100,distance=20,x=0;ThreatManager threat;
 SpellCastResult nativeResult=SPELL_CAST_OK,emissionResult=SPELL_CAST_OK;
 std::map<uint32,SpellCastResult> nativeBySpell;
 std::set<uint32> immuneSpells;
 bool IsImmuneToDamage(uint32){return false;}
 virtual ~Unit()=default;ObjectGuid GetObjectGuid(){return guid;}uint32 GetGUIDLow(){return guid;}
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map;}
 bool IsPlayer(){return false;}uint32 GetMapId(){return map;}uint32 GetEntry(){return entry;}
 float GetHealth(){return health;}float GetDistance(Unit* u,bool=true,int mode=0){return mode==DIST_CALC_NONE?u->distance*u->distance:distance;}
 float GetPositionX(){return x;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
 bool HasAuraType(int){return false;}bool IsCrowdControlled(){return cc;}bool HasBreakableByDamageCrowdControlAura(){return breakable;}
 ThreatManager& getThreatManager(){return threat;}char const* GetName(){return "fixture";}
};
struct Creature:Unit {bool elite=true;bool IsElite(){return elite;}};
void event(std::string kind,Unit* target,uint32 spell){events.push_back({kind,target?target->guid:0,spell});}
struct Map {std::map<ObjectGuid,Unit*> units;Unit* GetUnit(ObjectGuid id){return units.count(id)?units.at(id):nullptr;}}worldMap;
struct Player:Unit {
 Unit* victim=nullptr;ObjectGuid selected=0;bool moving=false,facing=false,combat=true,busy=false,gcd=false,tank=false,heal=false;
 int cls=CLASS_SHAMAN;bool attackOkay=true;Motion motion;Group* group=nullptr;uint64 botDamageDealt=0;
 Group* GetGroup(){return group;}bool IsAlive(){return alive;}bool IsInMap(Unit*){return true;}
 Unit* GetVictim(){return victim;}bool IsInCombat(){return combat;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){return busy;}bool HasGCD(SpellEntry const*){return gcd;}
 bool CanAttack(Unit* u){return u->attackable;}int getClass(){return cls;}int GetShapeshiftForm(){return FORM_CAT;}
 bool CanReachWithMeleeAttack(Unit*){return true;}bool IsWithinLOSInMap(Unit*,bool){return true;}
 void InterruptSpell(int){event("interrupt-repeat");}bool Attack(Unit* u,bool){event("attack",u);if(attackOkay&&!u->attackRefused)victim=u;return attackOkay&&!u->attackRefused;}
 void AttackStop(){victim=nullptr;event("attack-stop");}void SetSelectionGuid(ObjectGuid g){selected=g;event("selection");}
 Map* GetMap(){return &worldMap;}bool HasSpell(uint32 id){return spellBook.count(id);}
 Motion* GetMotionMaster(){return &motion;}void clearUnitState(uint32){}
 bool hasUnitState(uint32){return true;}bool IsStandState(){return true;}void SetStandState(int){}bool IsFalling(){return false;}
 bool hasOffhandWeaponForAttack(){return false;}bool hasRangedWeaponForAttack(){return false;}
 uint32 GetMeleeDamageSchoolMask(bool,bool){return 1;}uint32 GetRangedDamageSchoolMask(bool){return 1;}
};
template<class T>struct Value {T value{};T Get(){return value;}void Reset(){event("reset-threat");}};
struct Context {std::map<std::string,std::any> values;
 template<class T>Value<T>*GetValue(std::string key,std::string qualifier=""){
  key+=':'+qualifier;if(!values.count(key))values[key]=Value<T>{};return &std::any_cast<Value<T>&>(values.at(key));}};
template<class T>void AiSetValue(Context* context,char const* key,T value){context->GetValue<T>(key)->value=value;}
std::vector<Unit*> world;
Unit* groundTarget(float x){for(auto u:world)if(u->x==x)return u;return nullptr;}
namespace ai { namespace dpsfsm { namespace profiles {
enum class AoeCenter:uint8{Self=0,Target=1};
struct AoeProfile{char const* bigSpell;char const* smallSpell;AoeCenter center;int minTargets;char const* rankOneSpell;bool slowCoverage;};
struct DotProfile{char const* dots[3];bool casterExclusive[3];bool curseSlot[3];int count;int maxTargets;int minEngaged;};
inline AoeProfile const* AoeProfileOf(uint8 cls,Spec spec)
{
 static AoeProfile const mage{"blizzard","frost nova",AoeCenter::Target,0,"blizzard",true};
 static AoeProfile const other{"blizzard","frost nova",AoeCenter::Target,0,"blizzard",true};
 return cls==CLASS_MAGE?&mage:&other;
}
// ACTUAL_DOT_PROFILES
}}}
struct PlayerbotAI {
 Player* bot;Context context;bool issued=false,aoe=true;PlayerbotAI(Player* b):bot(b){}
 Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}
 bool SkillIssuedThisTick(){return issued;}bool HasStrategy(char const*,int){return aoe;}
 static bool IsTank(Player* p){return p->tank;}static bool IsHeal(Player* p){return p->heal;}
 Unit* GetUnit(ObjectGuid id){return worldMap.GetUnit(id);}void StopMoving(){bot->moving=false;event("stop");}bool IsJumping(){return false;}
 static void RecordSpellCast(ObjectGuid,uint32){}
 bool CanCastSpell(uint32 id,Unit* target,int,bool,void*,bool,bool,bool,SpellCastResult* result){
  event("native",target,id);*result=target->nativeBySpell.count(id)?target->nativeBySpell.at(id):target->nativeResult;return *result==SPELL_CAST_OK;}
 bool CanCastSpell(uint32 id,float x,float,float,int,bool,void*,bool,bool,bool,SpellCastResult* result){
  return CanCastSpell(id,groundTarget(x),0,false,nullptr,false,false,false,result);}
 bool CastSpell(uint32 id,Unit* target){event("emit",target,id);return target->emissionResult==SPELL_CAST_OK;}
 bool CastSpell(uint32 id,float x,float,float){return CastSpell(id,groundTarget(x));}
};
// ACTUAL_DAMAGE_FAILURES
struct Snapshot {
 Player* bot=nullptr;Unit* target=nullptr;bool aoeLayer=false,singleTargetOnly=false,moving=false,multiReady=false;
 DamageSpellFailures* damageSpellFailures=nullptr;
 float dist=20,power=100;int aoe10=0,aoe30=0,pack30=0,engaged30=0;
 struct NearbyEnemy {ObjectGuid guid;bool threatOpen=true,dotFull=false;};std::vector<NearbyEnemy> nearby;
};
struct BotMem {Spec spec=Spec::Other;bool tankMovingInstants=false,castThisTick=false,scanCacheValid=true,aoeLayerChecked=false;uint32 ccCastAt=0,curatorBurstLogAt=0;ObjectGuid priorityFocus=0;
 std::map<ObjectGuid,uint32> immuneDamageTargets;
 uint32 dmgRateAt=0;uint64 dmgRateTotal=0;float partyDps=0;
 std::set<ObjectGuid> ccTargets;
 int castCount=0,lastCastId=0,tankThreatSequence=0,wlMulti=0;std::map<uint32,time_t>failUntil,lastOk;};
uint32 nowMs=1000;
struct WorldTimer {static uint32 getMSTime(){return nowMs;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Log {template<class...T>void outError(char const*,T...){}}sLog;
struct Facade {SpellEntry const* LookupSpellInfo(uint32 id){return spellBook.count(id)?&spellBook.at(id):nullptr;}}sServerFacade;
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
struct Config {float contactDistance=5;}sPlayerbotAIConfig;
double TP(BotMem*,char const*,double fallback){return fallback;}int AoEPack(BotMem*){return 3;}
bool singleMechanic=false,scenario=false,encounterAoe=false,burnPhase=false;
bool emergencyHeal=false;
bool HasPendingEmergencyHeal(PlayerbotAI*){return emergencyHeal;}
bool KargathSingleTarget(Player*){return singleMechanic;}bool SkipEngine(uint32){return scenario;}
bool IsMeleeSpec(Spec){return false;}bool EncounterBurstHeld(BotMem*,Snapshot&,char const*){return false;}
bool IsHunterSpec(Spec){return false;}bool GcdLocked(Snapshot& s){return s.bot->HasGCD(nullptr);}
void SuspendOffense(Player*){event("suspend-offense");}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool=true){return spellIds.count(name)?spellIds.at(name):0;}
std::set<uint32> cooldowns;
bool Ready(Player*,uint32 id){return id&&spellBook.count(id)&&!cooldowns.count(id);}bool NoGcd(char const*){return false;}
bool nativeAreaSafe=true,nativeTargetAdmission=true;
bool MageAreaSafe(PlayerbotAI*,Player*,uint32,float,float,float){return nativeAreaSafe;}
bool IsPositiveSpell(uint32){return false;}bool IsChanneledSpell(SpellEntry const* s){return s->channel;}
bool IsPositiveSpell(SpellEntry const*,Player*,Unit*){return false;}
bool TankMovingSpellAllowed(Player*,SpellEntry const*){return true;}
bool IsNextMeleeSwingSpell(SpellEntry const*){return false;}int GetSpellCastTime(SpellEntry const* s,Player*){return s->castTime;}
SpellCastResult FsmCast(Player* bot,char const*,Unit* target,uint32 id,uint32){event("emit",target,id);
 if(target->requiresFacing&&!bot->facing)return SPELL_FAILED_BAD_TARGETS;return target->emissionResult;}
namespace healingpause {bool hold=false;bool Active(PlayerbotAI*){return hold;}}
namespace ai {
namespace spelladmission {bool CanAffect(Player*,SpellEntry const* spell,Unit* target){return !target->immuneSpells.count(spell->Id);}}
namespace partycontrol {bool IsLongControl(SpellEntry const* spell){return spell&&spell->Id==100;}}
namespace dpsfsm {using ::TickResult;bool IsForbiddenRankOneHeal(uint32){return false;}void FaceForCombat(Player* bot,Unit*){if(!bot->moving)bot->facing=true;}}
namespace nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*){return true;}}
namespace targetadmission {bool Allows(Player*,SpellEntry const*,Unit*,uint8,bool){return nativeTargetAdmission;}}
}
namespace dpsfsm=ai::dpsfsm;
namespace maulgaropening {bool Reserved(Player*,Player*,SpellEntry const*,Unit*){return false;}}
namespace kaelthas {bool MovingForCast(Player*){return false;}}
namespace janalai {bool active=false;bool ActiveInstance(Player*){return active;}}
namespace curator {Unit* FocusTarget(Player* bot){return bot->GetVictim();}bool BurnPhase(Player*,Unit*){return burnPhase;}}
Unit* CuratorFocusTarget(Player* bot){return bot->victim;}
namespace akilzon {bool active=false;std::vector<Unit*> enemies;bool GauntletActive(Player*){return active;}
 void GauntletGroundPoint(Player*,uint32,float&,float&,float&){}
 std::vector<Unit*> GauntletEnemies(Player*){return enemies;}bool GauntletAoeTargetAllowed(Player*,Unit*){return true;}}
namespace partypos {bool owns=false;bool MechanicOwnsPosition(Player*){return owns;}bool EngagedByParty(Player*,Unit* u){return u->engaged;}}
namespace spread {bool owns=false;bool OwnsPosition(Player*){return owns;}}
namespace nightbane {bool active=false;bool airborne=false;bool Airborne(Player*){return airborne;}bool IsSummonedSkeleton(Player* bot,Unit* target){return active&&bot->map==532&&target->map==532&&target->entry==17261;}}
namespace illhoof {bool IsBoss(Unit* u){return u&&u->map==532&&u->entry==15688;}bool IsChain(Unit* u){return u&&u->map==532&&u->entry==17248;}
 bool IsKilrek(Unit* u){return u&&u->map==532&&u->entry==17229;}bool IsImp(Unit* u){return u&&u->map==532&&u->entry==17267;}
 bool IsEncounterFocus(Unit* u){return IsBoss(u)||IsChain(u);}
 bool IsSeedCandidate(Unit* u){return IsBoss(u)||IsChain(u)||IsKilrek(u)||IsImp(u);}
 bool AllowsAoe(Unit* u){return IsBoss(u)||IsChain(u);}}
// Position limits and movement results are engine facts; the dispatch is production below.
struct DamageRange {float minimum=17,maximum=30;bool Contains(float squared)const{
 return maximum>minimum&&squared>=minimum*minimum&&squared<=maximum*maximum;}};
bool positionSucceeds=true;
DamageRange RangedDamageRange(Player*,Unit* target,bool){event("range-fact",target);return {};}
bool CorrectOffensivePosition(PlayerbotAI*,BotMem*,Player*,Unit* target,bool){event("position",target);return positionSucceeds;}
namespace encountergroup {bool Active(Player*){return false;}Unit* Focus(Player*){return nullptr;}}
struct AttackAction {static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* u){event("threat",u);return u->threatHold;}};
bool starSuccess=false;
struct PossibleAttackTargetsValue {
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return ai::targetpolicy::IgnoreMode(u->ignore);}
 static bool MaintainStar(PlayerbotAI*,bool movement=true){event(movement?"star-move":"star-check");return starSuccess;}
 static bool AllowsDamageTarget(Unit* u,Player*){return u->damageAllowed&&!u->protectedControl&&u->ignore!=3;}
 static bool AllowsIdleTarget(Unit* u,Player*){return u->idleAllowed;}
 static bool IsOrderedFocus(Unit* u,Player*){return u->orderedFocus;}
 static int ThreatTier(Unit* u,Player*){return u->rank;}static bool IsMeleeAttacker(Unit* u){return u->melee;}
 static bool IsSkullMarked(Unit* u,Player*){return u->skull;}
 // Shared focus order is a perception fact here; no encounter-order fixtures are used.
 static int CompareFocusPriority(Unit* a,Unit* b,Player*){
  if(!a)return b?-1:0;if(!b)return 1;
  if(a->skull!=b->skull)return a->skull?1:-1;
  return a->rank==b->rank?0:a->rank>b->rank?1:-1;}
 static bool IsCcMarked(Unit* u,Player*){return u->star;}
 static bool CanStartCrowdControl(Unit* u,Player*){return u->star||u->rank==3||u->rank==4;}
};
struct CcTargetValue {static Unit* target;static std::vector<Unit*> additional;
 static Unit* SelectTarget(PlayerbotAI*,std::vector<uint32>const&,void*,std::vector<Unit*>* candidates){
  event("cc-select",target);
  if(target&&std::find(candidates->begin(),candidates->end(),target)!=candidates->end())return target;
  for(auto u:additional)if(std::find(candidates->begin(),candidates->end(),u)!=candidates->end())return u;
  return nullptr;}};
Unit* CcTargetValue::target=nullptr;std::vector<Unit*> CcTargetValue::additional;
std::vector<char const*> HardCcSpellNames(Player*){return {"control"};}
// World perception is a fact boundary; production layer filtering/ranking is below.
int CountHostilesNear(PlayerbotAI*,Player*,float,std::vector<Unit*>* out,bool engaged=false,bool ordered=false){
 event(engaged?"aoe-scan":"single-scan");*out=world;(void)ordered;return int(world.size());}
// Measured snapshot values are facts. The selected-target wiring is checked in Python.
void BuildSnapshot(PlayerbotAI*,BotMem*,Snapshot& s,Unit* selectedTarget=nullptr);
struct FindNonCcTargetStrategy {
 PlayerbotAI* ai;Unit* result=nullptr;FindNonCcTargetStrategy(PlayerbotAI* a):ai(a){}
 virtual void CheckAttacker(Unit*,ThreatManager*)=0;bool IsCcTarget(Unit* u){return u->protectedControl;}
 Unit* GetResult(){return result;}
};
// ACTUAL_RANKING
void BuildSnapshot(PlayerbotAI* ai,BotMem*,Snapshot& s,Unit* selectedTarget){
 s.bot=ai->bot;s.target=selectedTarget?selectedTarget:ai->bot->victim;
 s.dist=s.target?s.target->distance:0;s.aoe10=s.aoe30=s.pack30=s.target?s.target->areaCount:0;s.engaged30=s.pack30;
 for(Unit* u:world)s.nearby.push_back({u->guid,true,false});event("snapshot",s.target);}
bool TryEncounterAddAoe(PlayerbotAI*,BotMem*,Snapshot& s){event("encounter-aoe",s.target);return encounterAoe;}
std::map<std::pair<ObjectGuid,std::string>,int> ownDotRemain;
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const* name,Unit* target,bool=false){return ownDotRemain[{target->guid,name}];}
// This fixture supplies healthy maintenance deadlines to isolate layer admission.
// ShadowDotTimingTest compiles the real planner and its ownership/deadline logic.
struct ShadowWheel {bool swpDue=false,vtDue=false;};
void ShadowPlanBeat(PlayerbotAI*,BotMem*,Snapshot&,ShadowWheel&){}
// These fixtures execute damage casts, so no healing-channel preparation is needed.
bool PrepareHealingChannel(PlayerbotAI*,BotMem*,Snapshot&,uint32,bool&){return true;}
// ACTUAL_CASTS_AND_GUARDS
TickResult TickFireAoe(PlayerbotAI*,BotMem*,Snapshot&,int,bool){return TickResult::Decline;}int EvalThreat(BotMem*,Snapshot&){return 0;}
bool AoeWantBlizzard(PlayerbotAI*,BotMem*,Snapshot&){return true;}bool FrostNeedsAoeSlow(BotMem*,Snapshot&){return false;}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32){return 0;}uint32 ScanSpellbookByName(Player*,char const*){return 0;}
bool CastWarlockPackSeed(PlayerbotAI*,BotMem*,Snapshot&){return false;}bool CastFirst(PlayerbotAI*,BotMem*,Snapshot&,std::initializer_list<char const*>){return false;}
int RageReal(Snapshot&){return 0;}bool TrySwing(PlayerbotAI*,BotMem*,Snapshot&,char const*){return false;}
bool CastSelfCentered(PlayerbotAI*,BotMem*,Snapshot&,char const*){return false;}bool RetIsUndeadOrDemon(Unit*){return false;}
enum class ThreatLevel {Open,Wait};
void CommandPetAttack(Snapshot&){}
TickResult HoldWait(BotMem*,char const*){return TickResult::Decline;}
TickResult FsmResult(bool acted){return acted?TickResult::Acted:TickResult::Decline;}
// ACTUAL_LAYERS
int checks=0,failures=0;
void check(bool value,char const* label){++checks;if(!value){++failures;std::cerr<<"FAIL "<<label<<'\n';}}
int count(std::string kind,uint32 spell=0){return std::count_if(events.begin(),events.end(),[&](Event const&e){return e.kind==kind&&(!spell||e.spell==spell);});}
int at(std::string kind){for(size_t i=0;i<events.size();++i)if(events[i].kind==kind)return int(i);return -1;}
std::vector<ObjectGuid> nativeTargets(uint32 spell){std::vector<ObjectGuid> ids;for(auto const&e:events)if(e.kind=="native"&&e.spell==spell)ids.push_back(e.target);return ids;}
void trace(char const* label){std::cout<<"TRACE "<<label;for(auto const&e:events)std::cout<<' '<<e.kind<<':'<<e.target<<':'<<e.spell;std::cout<<'\n';}
struct Fixture {
 Player bot;PlayerbotAI ai{&bot};BotMem mem;Creature c,a,b,s;
 Fixture(){bot.guid=1;c.guid=10;a.guid=20;b.guid=21;s.guid=30;
  c.rank=4;a.rank=1;b.rank=2;s.rank=5;c.x=10;a.x=20;b.x=21;s.x=30;
  world={&a,&b,&s};worldMap.units={{10,&c},{20,&a},{21,&b},{30,&s}};bot.victim=&s;
  c.areaCount=0;s.areaCount=0;bot.selected=s.guid;
  AiSetValue<ObjectGuid>(&ai.context,"current target",s.guid);AiSetValue<ObjectGuid>(&ai.context,"attack target",s.guid);
  ai.context.GetValue<std::list<ObjectGuid>>("attackers")->value={c.guid,a.guid,b.guid,s.guid};
  CcTargetValue::target=nullptr;CcTargetValue::additional.clear();starSuccess=false;singleMechanic=scenario=encounterAoe=burnPhase=false;
  emergencyHeal=healingpause::hold=false;
  janalai::active=akilzon::active=nightbane::active=false;partypos::owns=spread::owns=false;positionSucceeds=true;
  akilzon::enemies.clear();nativeAreaSafe=nativeTargetAdmission=true;cooldowns.clear();ownDotRemain.clear();events.clear();nowMs+=2000;}
 DamageLayerResult run(){return TickControlLayer(&ai,&mem)?DamageLayerResult::Acted:TryDamageLayers(&ai,&mem,false);}
 void next(){events.clear();ai.issued=false;mem.castThisTick=false;mem.aoeLayerChecked=false;nowMs+=2000;}
};
int main(){
 spellIds["blizzard"]=701;
 for(auto const& e:spellIds)spellBook[e.second]={e.second};
 // fixture 事实：腐蚀是 3 秒一跳、持续 18 秒的 DoT（价值模型需要 duration/amplitude/每跳伤害）。
 spellBook[300].duration=18000;spellBook[300].EffectApplyAuraName[0]=SPELL_AURA_PERIODIC_DAMAGE;
 spellBook[300].EffectBasePoints[0]=60;spellBook[300].EffectAmplitude[0]=3000;
 spellBook[100].damage=false;
 for (bool hasAlternative : {false,true}) {
  Fixture f;f.s.rank=4;f.mem.priorityFocus=f.s.guid;f.ai.aoe=false;
  if (!hasAlternative) world={&f.s};
  Snapshot s;BuildSnapshot(&f.ai,&f.mem,s);
  DamageSpellFailures failures{s.target};s.damageSpellFailures=&failures;
  f.s.immuneSpells.insert(200);f.s.nativeBySpell[200]=SPELL_FAILED_IMMUNE;
  check(!CastChecked(&f.ai,&f.mem,s,"chain lightning",s.target) && failures.immuneSpell==200,
   "an actual immune damage spell records the current target");
  check(RetargetAfterDamageImmunity(&f.ai,&f.mem,s,failures,TickResult::Hold,false)
    && f.bot.victim==(hasAlternative?&f.b:nullptr),"immunity releases the current target and uses existing priority for the next target");
  check(!f.mem.priorityFocus && SelectSingleDamageTarget(&f.ai,&f.mem,false)==(hasAlternative?&f.b:nullptr),
   "a later selection does not reacquire the still-immune target");
  f.s.immuneSpells.clear();
  check(SelectSingleDamageTarget(&f.ai,&f.mem,false)==&f.s && f.mem.immuneDamageTargets.empty(),
   "the target can be selected again when immunity ends");
 }
 {Fixture f;Snapshot s;BuildSnapshot(&f.ai,&f.mem,s);
  DamageSpellFailures failures{s.target};s.damageSpellFailures=&failures;
  f.s.immuneSpells.insert(200);f.s.nativeBySpell[200]=SPELL_FAILED_IMMUNE;
  f.s.nativeBySpell[300]=SPELL_FAILED_NO_POWER;
  CastChecked(&f.ai,&f.mem,s,"chain lightning",s.target);
  CastChecked(&f.ai,&f.mem,s,"corruption",s.target);
  check(failures.immuneSpell && failures.hasNonImmuneSpell
    && !RetargetAfterDamageImmunity(&f.ai,&f.mem,s,failures,TickResult::Decline,false),
   "a damage spell the target can take prevents a false immunity skip when mana is missing");}
 {Fixture f;Snapshot s;BuildSnapshot(&f.ai,&f.mem,s);
  DamageSpellFailures failures{s.target};s.damageSpellFailures=&failures;
  cooldowns.insert(300);
  f.s.immuneSpells.insert(200);f.s.nativeBySpell[200]=SPELL_FAILED_IMMUNE;
  CastChecked(&f.ai,&f.mem,s,"corruption",s.target);
  CastChecked(&f.ai,&f.mem,s,"chain lightning",s.target);
  check(failures.immuneSpell && failures.hasNonImmuneSpell
    && !RetargetAfterDamageImmunity(&f.ai,&f.mem,s,failures,TickResult::Decline,false),
   "a cooldown on a different damage spell does not make the current target immune");}
 {Fixture f;Snapshot s;BuildSnapshot(&f.ai,&f.mem,s);
  DamageSpellFailures failures{s.target};s.damageSpellFailures=&failures;
  f.s.immuneSpells={100,200};f.s.nativeBySpell[100]=f.s.nativeBySpell[200]=SPELL_FAILED_IMMUNE;
  CastChecked(&f.ai,&f.mem,s,"control",s.target);
  check(!failures.immuneSpell,"control immunity is not a damage failure");
  s.aoeLayer=true;CastChecked(&f.ai,&f.mem,s,"chain lightning",s.target);
  check(!failures.immuneSpell,"an AoE probe does not reject the current single target");
  s.aoeLayer=false;CastChecked(&f.ai,&f.mem,s,"chain lightning",s.target);
  f.s.orderedFocus=true;
  check(failures.immuneSpell && !RetargetAfterDamageImmunity(&f.ai,&f.mem,s,failures,TickResult::Decline,false),
   "a commanded focus retains its separate policy");}
 {Fixture f;f.bot.heal=true;CcTargetValue::target=&f.c;
  check(TickControlLayer(&f.ai,&f.mem)&&count("emit",100)==1,"healer can use learned control");
  f.next();emergencyHeal=true;
  check(!TickControlLayer(&f.ai,&f.mem)&&!count("native",100),"emergency healing keeps priority over ordinary control");
  f.next();emergencyHeal=false;healingpause::hold=true;
  check(!TickControlLayer(&f.ai,&f.mem)&&!count("native",100),"encounter healing pause keeps its action hold");}
 for(int cls:{CLASS_MAGE,CLASS_WARLOCK}){Fixture f;f.bot.cls=cls;
  f.mem.spec=cls==CLASS_MAGE?Spec::Frost:Spec::Affliction;
  f.a.distance=f.b.distance=f.s.distance=5;
  check(f.run()==DamageLayerResult::Acted&&count("position")==1&&!count("native")&&!count("emit"),
   "ordinary close frost and warlock reposition before any AOE spell probe");
  f.next();f.a.distance=f.b.distance=f.s.distance=20;
  // [2026-12-10 站长口径] 三目标 AoE 优先：法师暴风雪 / 痛苦术腐蚀之种（AoE）先于多目标 DoT。
  uint32 const spell=cls==CLASS_MAGE?701:600;
  // next() 会把 fixture 的测量值清 0：术士没有 AoE 量测 ⇒ AoE/多目标都不成立，回落单目标；
  // 法师暴风雪走自己的伤害区间校验（保留原有断言）。
  DamageLayerResult const result=f.run();
  // next() 把 fixture 的量测值清 0：术士没有 AoE 量测 ⇒ AoE/多目标不成立，合理回落单目标。
  if (cls==CLASS_WARLOCK)
   check(result==DamageLayerResult::Single&&!count("position")&&!count("native",spell),
    "warlock zero measured pack falls back to the single-target layer without AOE probes");
  else
   check(result==DamageLayerResult::Acted&&!count("position")&&count("native",spell)==1&&count("emit",spell)==1,
    "mage ranged pack casts blizzard only after entering the working interval");}
 for(int owner=0;owner<2;++owner){Fixture f;f.bot.cls=CLASS_MAGE;f.mem.spec=Spec::Frost;
  f.a.distance=f.b.distance=f.s.distance=5;partypos::owns=owner==0;spread::owns=owner==1;
  check(f.run()==DamageLayerResult::Acted&&!count("position")&&count("native",701)==1,
   "mechanic and ordinary spread ownership preserve casting without a new distance veto");}
 {Fixture f;f.bot.cls=CLASS_MAGE;f.mem.spec=Spec::Frost;
  f.a.areaCount=f.b.areaCount=f.s.areaCount=3;
  f.a.nativeResult=f.b.nativeResult=f.s.nativeResult=SPELL_FAILED_IMMUNE;
  check(f.run()==DamageLayerResult::Single&&f.mem.aoeLayerChecked&&count("native",701)==3,
   "shared AOE layer marks the frame after checking every refused center");
  Snapshot snap;BuildSnapshot(&f.ai,&f.mem,snap);events.clear();
  check(TickFrostAoeCase(&f.ai,&f.mem,snap,ThreatLevel::Open)==TickResult::Decline
   &&!count("range-fact")&&!count("native",701),"frost class fallback cannot select AOE again in the same frame");
  f.next();BuildSnapshot(&f.ai,&f.mem,snap);events.clear();
  check(TickFrostAoeCase(&f.ai,&f.mem,snap,ThreatLevel::Open)==TickResult::Decline
   &&f.mem.aoeLayerChecked&&count("native",701)==1,
   "next frame may retry once and class fallback restores its incoming area flag");
  check(!snap.aoeLayer,"frost shared selector restores single-layer snapshot ownership");}
 {Fixture f;starSuccess=true;check(f.run()==DamageLayerResult::Acted,"star success wins first layer");
  check(f.mem.castThisTick&&!f.mem.scanCacheValid&&count("star-check")==1,"star cast is accounted and free opportunity invalidates scan cache");
  check(!count("cc-select")&&!count("aoe-scan")&&!count("single-scan")&&!count("star-move"),"successful star stops lower layers without movement");}
 {Fixture f;CcTargetValue::target=&f.c;check(f.run()==DamageLayerResult::Acted,"generic control wins before AOE");
  check(nativeTargets(100)==std::vector<ObjectGuid>{10}&&!count("aoe-scan")&&!count("single-scan"),"control casts its own candidate then stops");trace("control-first");}
 {Fixture f;check(f.run()==DamageLayerResult::Acted,"no control candidate falls through to AOE");
  check(at("star-check")<at("cc-select")&&at("cc-select")<at("aoe-scan"),"real dispatch probes control before AOE");
  check(nativeTargets(200)==std::vector<ObjectGuid>{20}&&!count("single-scan"),"AOE owns its center and ends after success");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.nativeResult=SPELL_FAILED_IMMUNE;
  check(f.run()==DamageLayerResult::Acted,"native control refusal falls through to AOE");
  check(nativeTargets(100)==std::vector<ObjectGuid>{10}&&nativeTargets(200)==std::vector<ObjectGuid>{20},"CC failure cannot pin AOE to CC target");
  check(f.bot.victim==&f.s&&f.ai.context.GetValue<ObjectGuid>("current target")->Get()==30,"AOE probes preserve victim and current context");trace("control-refused");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.rank=5;
  check(f.run()==DamageLayerResult::Acted&&!count("native",100)&&count("native",200)==1,"ordinary prio-five CC refusal does not suppress independent AOE");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.rank=5;f.c.star=true;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(100)==std::vector<ObjectGuid>{10}&&!count("aoe-scan"),"star-authorized prio-five off-target reaches actual control casting path");}
 {Fixture f;f.a.nativeResult=f.b.nativeResult=SPELL_FAILED_IMMUNE;
  check(f.run()==DamageLayerResult::Single,"all AOE centers refused fall through to single");
  check(nativeTargets(200)==std::vector<ObjectGuid>({20,21}),"AOE retries same spell at every eligible center");
  check(f.bot.victim==&f.s&&f.bot.selected==30&&at("aoe-scan")<at("single-scan"),"single layer independently ranks target after AOE failure");
  check(count("reset-threat")==5&&!f.mem.castThisTick,"single target synchronizes five threat caches without claiming a cast");trace("aoe-refused");}
 {Fixture f;f.a.nativeResult=SPELL_FAILED_BAD_TARGETS;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(200)==std::vector<ObjectGuid>({20,21}),"first native center refusal cannot poison second via shared spell cache");
  check(!f.mem.failUntil.count(200),"AOE native refusal leaves no future global failUntil");}
 {Fixture f;f.a.emissionResult=SPELL_FAILED_BAD_TARGETS;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(200)==std::vector<ObjectGuid>({20,21})&&count("emit",200)==2,"failed native emission at first center preserves second-center retry");}
 {Fixture f;f.a.areaCount=3;f.b.areaCount=5;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(200)==std::vector<ObjectGuid>{21},"AOE footprint size outranks GUID");}
 {Fixture f;std::reverse(world.begin(),world.end());check(f.run()==DamageLayerResult::Acted&&nativeTargets(200)==std::vector<ObjectGuid>{20},"equal AOE footprints sort by GUID independent of scan order");}
 {Fixture f;f.ai.aoe=false;f.s.threatHold=true;
  check(f.run()==DamageLayerResult::Single&&f.bot.victim==&f.b,"single skips refused priority-five target and chooses lower-priority safe target");
  check(f.ai.context.GetValue<ObjectGuid>("current target")->Get()==21&&f.ai.context.GetValue<ObjectGuid>("attack target")->Get()==21,"single commits independently chosen target to both contexts");
  check(f.ai.context.GetValue<ObjectGuid>("old target")->Get()==30&&!f.mem.scanCacheValid,"single records prior victim and invalidates cache");}
 {Fixture f;f.ai.aoe=false;f.a.rank=f.b.rank=4;f.s.threatHold=true;f.a.skull=true;
  check(f.run()==DamageLayerResult::Single&&f.bot.victim==&f.a,"real original single ranking retains equal-tier skull precedence");}
 {Fixture f;f.a.areaCount=f.b.areaCount=1;f.s.damageAllowed=false;f.a.threatHold=f.b.threatHold=true;
  check(f.run()==DamageLayerResult::NoTarget&&!count("emit"),"all three layers may decline without fake spell emission");}
 {Fixture f;f.a.areaCount=f.b.areaCount=1;
  check(f.run()==DamageLayerResult::Single,"first opportunity reaches single when pack is too small");
  f.next();CcTargetValue::target=&f.c;check(f.run()==DamageLayerResult::Acted&&count("native",100)==1&&!count("aoe-scan"),"same BotMem retries top control layer on next opportunity");
  f.next();CcTargetValue::target=nullptr;f.a.areaCount=f.b.areaCount=4;
  check(f.run()==DamageLayerResult::Acted&&count("native",200)==1,"third opportunity independently returns to AOE");trace("third-opportunity");}
 {Fixture f;check(f.run()==DamageLayerResult::Acted,"first AOE opportunity acts");f.next();CcTargetValue::target=&f.c;
  check(f.run()==DamageLayerResult::Acted&&count("native",100)==1,"AOE success does not persist a lower decision layer");}
 for(int busy=0;busy<3;++busy){Fixture f;f.bot.busy=busy==0;f.bot.gcd=busy==1;f.ai.issued=busy==2;
  check(f.run()==DamageLayerResult::Deferred&&events.empty()&&f.mem.scanCacheValid,"cast GCD or issued budget defers without scanning cancelling or changing victim");}
 for(int reject=0;reject<5;++reject){Fixture f;f.ai.aoe=false;world={&f.s};
  if(reject==0)f.s.alive=false;else if(reject==1)f.s.world=false;else if(reject==2)f.s.map=2;else if(reject==3)f.s.attackable=false;else f.s.damageAllowed=false;
  check(f.run()==DamageLayerResult::NoTarget,"single native world life map attack or damage-admission facts remain authoritative");}
 {Fixture f;f.ai.aoe=false;world={&f.a};f.a.engaged=false;
  check(f.run()==DamageLayerResult::NoTarget,"single does not pull unengaged candidate without explicit idle authorization");f.next();f.a.idleAllowed=true;
  check(f.run()==DamageLayerResult::Single&&f.bot.victim==&f.a,"explicit idle authorization remains effective after independent selection");}
 {Fixture f;f.ai.aoe=false;world={&f.a};f.a.engaged=false;f.a.orderedFocus=true;
  check(f.run()==DamageLayerResult::Single&&f.bot.victim==&f.a,"legally ordered idle focus remains selectable without prior engagement");
  f.next();f.a.threatHold=true;
  check(f.run()==DamageLayerResult::NoTarget&&count("threat")==1&&!count("attack"),"ordered idle focus cannot bypass per-target native threat refusal");}
 {Fixture f;f.ai.aoe=false;f.bot.attackOkay=false;f.s.threatHold=true;
  check(f.run()==DamageLayerResult::NoTarget&&count("attack")==4,"single tries every admitted target after native attack refusals");}
 {Fixture f;f.ai.aoe=false;f.s.threatHold=true;f.b.attackRefused=true;
  check(f.run()==DamageLayerResult::Single&&f.bot.victim==&f.a&&count("attack")==3,"single advances from refused rank-two native attacks to eligible rank one");
  check(f.ai.context.GetValue<ObjectGuid>("old target")->Get()==30,"native refusal fallback retains the original prior victim in context");}
 {Fixture f;CcTargetValue::target=&f.c;f.ai.context.GetValue<std::list<ObjectGuid>>("attackers")->value={10,20,21};
  check(f.run()==DamageLayerResult::Acted&&!count("native",100)&&count("native",200)==1,"three elites do not initiate ordinary automatic CC");}
 {Fixture f;CcTargetValue::target=&f.c;f.s.elite=false;
  check(f.run()==DamageLayerResult::Acted&&!count("native",100),"non-elite fourth target does not trigger CC");}
 {Fixture f;CcTargetValue::target=&f.c;f.ai.context.GetValue<std::list<ObjectGuid>>("attackers")->value={10,10,20,21};
  check(f.run()==DamageLayerResult::Acted&&!count("native",100),"duplicate target IDs do not inflate elite count");}
 {Fixture f;CcTargetValue::target=&f.c;f.s.engaged=false;
  check(f.run()==DamageLayerResult::Acted&&!count("native",100),"idle elite does not inflate engaged pack");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.star=true;f.ai.context.GetValue<std::list<ObjectGuid>>("attackers")->value={10,30};
  check(f.run()==DamageLayerResult::Acted&&count("native",100)==1,"explicit star control remains eligible below automatic pack threshold");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.nativeResult=SPELL_FAILED_OUT_OF_RANGE;f.a.rank=3;CcTargetValue::additional={&f.a};
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(100)==std::vector<ObjectGuid>({10,20})&&!count("aoe-scan"),"range-refused priority-four control falls through to castable priority-three control");
  check(!f.mem.ccTargets.count(10)&&f.mem.ccTargets.count(20),"only native successful control creates renewal ownership");}
 {Fixture f;CcTargetValue::target=&f.c;f.c.nativeResult=SPELL_FAILED_LINE_OF_SIGHT;f.a.rank=3;CcTargetValue::additional={&f.a};
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(100)==std::vector<ObjectGuid>({10,20}),"LOS-refused control does not starve remaining control candidates");}
 {Fixture f;CcTargetValue::target=&f.c;
  check(f.run()==DamageLayerResult::Acted&&f.mem.ccTargets.count(10),"four elites initiate control and retain its real target");
  f.next();f.c.cc=true;f.ai.context.GetValue<std::list<ObjectGuid>>("attackers")->value={20,30};
  check(f.run()==DamageLayerResult::Acted&&!count("native",100),"active control is maintained without recasting and damage can proceed");
  f.next();f.c.cc=false;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(100)==std::vector<ObjectGuid>{10},"expired control is reapplied below four elites even if missing from attackers cache");
  f.next();f.c.engaged=false;f.run();check(f.mem.ccTargets.empty(),"departed combat target releases renewal ownership");}
 {Fixture f;CcTargetValue::target=&f.c;spellBook[100].castTime=1500;f.bot.moving=true;f.c.requiresFacing=true;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(100)==std::vector<ObjectGuid>{10}&&count("emit",100)==1&&!count("aoe-scan"),"moving route control stops then faces before native cast start");
  check(!f.bot.moving&&f.bot.facing&&f.mem.ccTargets.count(10),"successful route control holds the actual current position");spellBook[100].castTime=0;}
 {Fixture f;CcTargetValue::target=&f.c;f.c.nativeResult=SPELL_FAILED_OUT_OF_RANGE;f.run();
  f.next();f.c.nativeResult=SPELL_CAST_OK;
  check(f.run()==DamageLayerResult::Acted&&count("native",100)==1,"control rechecks current range next opportunity without global failure delay");}
 {Fixture f;f.s.threatHold=true;check(SelectSingleDamageTarget(&f.ai,&f.mem,true)==nullptr,"forced encounter focus retains its own admission veto");}
 {Fixture f;starSuccess=true;CcTargetValue::target=&f.c;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single&&f.bot.victim==&f.s,"Boss focus retains designated single target over generic layers");
  check(!count("star-check")&&!count("cc-select")&&!count("aoe-scan")&&!count("single-scan")&&!count("native",200),"Boss focus bypasses generic star CC and independent AOE or single scanning");}
 {Fixture f;encounterAoe=true;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single&&!count("snapshot")&&!count("encounter-aoe"),"ordinary Boss focus performs no Janalai-only snapshot or add-AOE work");}
 {Fixture f;encounterAoe=true;starSuccess=true;janalai::active=true;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted,"Boss-specific area mechanic remains eligible at assigned focus");
  check(count("encounter-aoe")==1&&events.at(at("encounter-aoe")).target==30&&!count("aoe-scan")&&!count("star-check"),"Boss area helper sees only its assigned focus snapshot");}
 {Fixture f;f.s.threatHold=true;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::NoTarget&&f.bot.victim==&f.s&&!count("single-scan"),"native-refused Boss focus cannot silently retarget to generic safe enemy");}
 for(auto result:{SPELL_FAILED_NO_POWER,SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_NOT_READY,SPELL_FAILED_IMMUNE}){
  Fixture f;f.a.nativeResult=f.b.nativeResult=result;
  check(f.run()==DamageLayerResult::Single&&count("emit")==0,"native resource range LOS cooldown and immunity failures reach independent single layer");}
 {Fixture f;cooldowns.insert(200);check(f.run()==DamageLayerResult::Single&&!count("native",200),"unready AOE never bypasses Ready");}
 // Execute all three real fail-cache helpers at two centers with the same spell.
 for(int helper=0;helper<3;++helper){Fixture f;Snapshot snap;snap.bot=&f.bot;snap.target=&f.a;snap.aoeLayer=true;
  uint32 const id=helper?201:200;f.a.nativeResult=SPELL_FAILED_BAD_TARGETS;f.mem.failUntil[id]=time(nullptr)+30;
  auto invoke=[&](){return helper==0?CastChecked(&f.ai,&f.mem,snap,"chain lightning",snap.target)
   :helper==1?TryCastAt(&f.ai,&f.mem,snap,"ground",snap.target->x,0,0):CastIdAt(&f.ai,&f.mem,snap,201,snap.target->x,0,0);};
  check(!invoke()&&count("native",id)==1,"AOE helper rechecks native despite previous spell-wide failure");snap.target=&f.b;
  check(invoke()&&nativeTargets(id)==std::vector<ObjectGuid>({20,21}),"AOE helper can issue same spell at second native-admitted center");}
 for(int helper=0;helper<3;++helper){Fixture f;Snapshot snap;snap.bot=&f.bot;snap.target=&f.a;
  uint32 const id=helper?201:200;f.mem.failUntil[id]=time(nullptr)+30;
  bool const cast=helper==0?CastChecked(&f.ai,&f.mem,snap,"chain lightning",snap.target)
   :helper==1?TryCastAt(&f.ai,&f.mem,snap,"ground",20,0,0):CastIdAt(&f.ai,&f.mem,snap,201,20,0,0);
  check(!cast&&!count("native"),"non-AOE helper preserves existing spell-wide cache");}
 {Fixture f;f.mem.spec=Spec::Affliction;f.bot.cls=CLASS_WARLOCK;Snapshot snap;snap.bot=&f.bot;snap.target=&f.s;snap.aoe10=snap.aoe30=8;snap.pack30=3;snap.engaged30=3;
  snap.nearby={{20,true,false},{21,true,false}};int out=0;f.a.health=f.b.health=100000;
  check(AoeCount10(snap,&f.mem)==8&&AoeCount30(snap,&f.mem)==8,"AOE budget comes from measured counts, no global single-target switch");
  check(WarlockMultiCorruption(&f.ai,&f.mem,snap,out)&&count("native",300)==1,"same real warlock multidot body remains usable outside the AoE layer");}
 {Fixture f;f.mem.spec=Spec::Shadow;f.bot.cls=CLASS_PRIEST;Snapshot snap;snap.bot=&f.bot;snap.target=&f.s;
  snap.pack30=snap.engaged30=2;snap.nearby={{20,true,false},{21,true,false}};
  check(ShadowMultiDot(&f.ai,&f.mem,snap)&&count("native",301)==1,"Shadow multi-dot layer spreads at the two-target threshold");}
 {Fixture f;f.mem.spec=Spec::Affliction;f.bot.cls=CLASS_WARLOCK;Snapshot snap;snap.bot=&f.bot;snap.target=&f.s;
  snap.pack30=snap.engaged30=2;snap.nearby={{20,true,false},{21,true,false}};int out=0;
  f.a.health=f.b.health=100000;   // 肥血包：按价值模型能跳满 >=2 跳
  check(WarlockMultiCorruption(&f.ai,&f.mem,snap,out)&&count("native",300)==1,"Affliction multi-dot layer spreads at the two-target threshold");}
 for(auto spec:{Spec::Affliction,Spec::Demonology,Spec::Destruction,Spec::Shadow,Spec::Balance}){
  Fixture f;f.mem.spec=spec;Snapshot snap;snap.bot=&f.bot;snap.target=&f.a;snap.engaged30=snap.pack30=6;
  Creature extra[3];extra[0].guid=40;extra[1].guid=41;extra[2].guid=42;
  for(auto& u:extra)worldMap.units[u.guid]=&u;
  snap.nearby={{20,true,false},{21,true,false},{30,true,false},{40,true,false},{41,true,false},{42,true,false}};
  auto prof=ai::dpsfsm::profiles::DotProfileOf(spec);uint32 id=spellIds[prof->dots[0]];int multi=0;
  std::vector<ObjectGuid> covered;
  for(int i=0;i<5;++i){f.next();bool cast=MultiDotSpread(&f.ai,&f.mem,snap,multi);
   check(cast&&count("emit",id)==1,"each specialization pre-spreads exactly its chosen one DoT per opportunity");
   if(cast){auto target=events.back().target;covered.push_back(target);ownDotRemain[{target,prof->dots[0]}]=15000;}}
  check(covered==std::vector<ObjectGuid>({20,21,30,40,41}),"pre-spread includes current target and reaches every one of the first five");
  f.next();check(!MultiDotSpread(&f.ai,&f.mem,snap,multi)&&!count("emit"),"covered first five do not extend pre-spread to sixth target or a second DoT");
  ownDotRemain[{20,prof->dots[0]}]=0;snap.nearby[0].threatOpen=false;
  check(!MultiDotSpread(&f.ai,&f.mem,snap,multi),"an unsafe first target is not refreshed");
  snap.nearby[0].threatOpen=true;snap.engaged30=1;
  check(!MultiDotSpread(&f.ai,&f.mem,snap,multi),"one engaged target falls through to single-target rotation");
 }
 {Fixture f;f.mem.spec=Spec::Affliction;Snapshot snap;snap.bot=&f.bot;snap.target=&f.a;
  snap.engaged30=2;snap.nearby={{20,true,false},{21,true,false}};f.a.nativeResult=SPELL_FAILED_IMMUNE;int multi=0;
  check(MultiDotSpread(&f.ai,&f.mem,snap,multi)&&nativeTargets(300)==std::vector<ObjectGuid>({20,21}),
   "a refused target does not block the next threat-safe target in the same opportunity");}
 {Fixture f;burnPhase=true;check(f.run()==DamageLayerResult::Single&&!count("native",200),"Curator burn phase retains single-target restriction");}
 {Fixture f;f.bot.map=f.s.map=f.a.map=f.b.map=532;f.s.entry=15688;
  check(f.run()==DamageLayerResult::Acted&&count("native",200)==1,"Illhoof permits ordinary AOE at eligible three-target center");}
 {Fixture f;f.bot.map=f.s.map=f.a.map=f.b.map=532;f.s.entry=17248;
  check(f.run()!=DamageLayerResult::Acted&&!count("native",200),"chains focus retains single-target restriction");}
 std::cout<<checks<<" combat-layer production checks, "<<failures<<" failures; controlled engine facts, not live combat\n";
 return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='combat-decision-layers-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []
    fsm_path = 'playerbot/strategy/DpsFsm.cpp'

    def read(path):
        return (module / path).read_text(encoding='utf-8-sig')

    def take(path, marker):
        source = block(read(path), marker)
        manifest.append({'file': path, 'symbol': marker, 'sha256': hashlib.sha256(source.encode()).hexdigest()})
        return source

    fsm = read(fsm_path)
    casts = '\n'.join(take(fsm_path, marker) for marker in [
        '    static void RecordDamageSpellFailure(', '    bool CastChecked(', '    bool TryCast(', '    bool TryCastAt(', '    bool CastIdAt(',
        '    int AoeCount10(', '    int AoeCount30(', '    size_t GauntletAoeCount(',
        '    static bool MultiDotSpread(', '    bool WarlockMultiCorruption(', '    bool ShadowMultiDot('])
    layer_geometry_stub = ('float AoeRadiusForSpec(Player*,BotMem*,bool,float f){return f;}\n'
        'bool AoeUsesTargetCenter(PlayerbotAI*,Player*,BotMem*,bool){return false;}\n')

    layers = layer_geometry_stub + '\n'.join(take(fsm_path, marker) + (';' if 'enum class' in marker else '') for marker in [
        '    static bool TryRotationAoe(', '    static bool SpecHasMultiDot(', '    static bool TryMultiDotLayer(',
        '    static Unit* PrioritySingleTarget(',
        '    static int SlowCoverage(', '    static uint32 RankOneSpellId(',
        '    static bool TryUtilitySlow(',
        '    static bool TryThreatAllowedAoe(',
        '    static bool SkipImmuneDamageTarget(', '    static Unit* SelectSingleDamageTarget(', '    static bool SelectSingleDamageLayer(',
        '    static bool RetargetAfterDamageImmunity(',
        '    static bool TickCrowdControl(', '    static bool TickControlLayer(PlayerbotAI* ai, BotMem* m)\n    {', '    enum class DamageLayerResult', '    static DamageLayerResult TryDamageLayers('])
    frost = take(fsm_path, '    ai::dpsfsm::TickResult TickFrostFsm(')
    frost_aoe = block(frost, '            case State::Aoe:')
    layers += '\nTickResult TickFrostAoeCase(PlayerbotAI* ai,BotMem* m,Snapshot& s,ThreatLevel threat)\n' + frost_aoe[frost_aoe.index('{'):]
    layers = 'bool TickMaulgarBanish(PlayerbotAI*, BotMem*) { return false; }\n' + layers
    begin_frame = take(fsm_path, '    void BeginFrame(')
    assert 'm->aoeLayerChecked = false;' in begin_frame
    ranking = take('playerbot/strategy/values/LeastHpTargetValue.h', '    class FindDpsThreatTargetStrategy') + ';'
    # BuildSnapshot measurements are fixture data. Only this production wiring is source-checked.
    snapshot = take(fsm_path, '    void BuildSnapshot(')
    assert 's.target = selectedTarget ? selectedTarget' in snapshot
    assert 'm->scanCacheTarget == snapTargetGuid' in snapshot
    update = take('playerbot/PlayerbotAI.cpp', 'void ai::dpsfsm::Update(')
    assert update.index('dpsfsm::TickControl(ai) || dpsfsm::TickInterrupt(ai)') < update.index('Tick(ai);')
    layers_body = take(fsm_path, '    static DamageLayerResult TryDamageLayers(')
    aoe = layers_body.index('if (TryThreatAllowedAoe(ai, m)) return DamageLayerResult::Acted;')
    multi = layers_body.index('if (TryMultiDotLayer(ai, m)) return DamageLayerResult::Acted;', aoe)
    assert aoe < multi < layers_body.rindex('SelectSingleDamageLayer('), 'AoE -> multi-dot -> single fallback order'
    tick = take(fsm_path, '    static bool TickInner(')
    assert 'DamageLayerResult const layer = TryDamageLayers(ai, m, forcedFocus);' in tick
    # [2026-12-11 站长口径] 不许再用全局开关压 AoE：共享阈值由真实拍照计数决定。
    assert 'singleTargetOnly' not in re.sub(r'//[^\n]*', '', tick)
    no_target = block(tick, '                if (layer == DamageLayerResult::NoTarget)')
    assert 'damageTargetReady = false;' in no_target and 'return' not in no_target
    assert tick.index('ShTickCombatTotems(ai, m, bot)') < tick.index('if (!damageTargetReady) return false;')
    assert 'singleTargetOnly' not in re.sub(r'//[^\n]*', '', tick)
    boss_control = take(fsm_path, '    static bool TryDelrissaControls(')
    assert boss_control[:boss_control.index('{')].strip() == 'static bool TryDelrissaControls(PlayerbotAI* ai, BotMem* m)'
    assigned_control = take(fsm_path, '    static bool TryAssignedControls(')
    assert 'return TryAssignedControls(ai, m, plan.controls);' in boss_control
    reach_control = block(assigned_control, '            if (bot->IsSpellReady(task.spell) && ReachWizardOfOzSpell(ai, target, task.name))')
    assert 'm->holdThisTick = true;' in reach_control and 'return true;' in reach_control
    boss_decision = take(fsm_path, '    static bool TryBossMechanicDecision(')
    priority_control = take(fsm_path, '    static bool TickPriorityControls(')
    assert 'TryDelrissaControls(ai, m)' in priority_control
    assert 'TickPriorityControls(ai, m)' in boss_decision and tick.index('TryBossMechanicDecision(ai, m)') < tick.index('DamageLayerResult const layer = TryDamageLayers(')
    assert 'if (!damageTargetReady && !forcedFocus && PossibleAttackTargetsValue::MaintainStar(ai))' in tick and 'TryDelrissaControls(' not in tick
    # [2026-12-11 站长口径] 控制优先于 add 集火：add 焦点落地前必须给控制层一次机会 ——
    #   `m->encounterFocus` 一置位，`TryDamageLayers(true)` 就整支跳过控制层（埃兰水元素放逐靠这条才生效）。
    assert update.index('dpsfsm::TickControl(ai)') < update.index('Tick(ai);')
    # [2026-12-12 站长口径] 群战/遭遇焦点也要先点杀骷髅/prio5；转火不得掐断控制读条。
    priority = take(fsm_path, '    static Unit* PrioritySingleTarget(')
    assert 'm->priorityFocus' in priority and '"attackers"' in priority
    encounter = block(layers_body, '        if (encounterFocus)')
    assert 'PrioritySingleTarget(ai, m, true)' in encounter
    assert layers_body.index('PrioritySingleTarget(ai, m, true)') < layers_body.index('TryThreatAllowedAoe(ai, m)')
    assert layers_body.rindex('PrioritySingleTarget(ai, m))') < aoe
    assert 'SelectSingleDamageLayer(ai, m, false, priority)' in layers_body
    retarget = take(fsm_path, '    static void InterruptForRetarget(')
    assert 'IsNonDamagingControl' in retarget and 'InterruptNonMeleeSpells' not in retarget
    preempt = take(fsm_path, '    static bool TryPriorityPreempt(')
    assert 'InterruptForRetarget(bot);' in preempt and 'InterruptNonMeleeSpells(false)' not in preempt
    assert 'SkipImmuneDamageTarget(bot, m, u)' in preempt and 'SkipImmuneDamageTarget(bot, m, focus)' in preempt
    assert 'RetargetAfterDamageImmunity(ai, m, s, damageSpellFailures, fsmResult, forcedFocus)' in tick
    assert 'preserveTarget && !PossibleAttackTargetsValue::IsImmuneToDamage(victim, bot)' in tick
    fixture = FIXTURE.replace('// ACTUAL_DOT_PROFILES', take('playerbot/strategy/DpsProfiles.h',
                            '            inline DotProfile const* DotProfileOf('))
    fixture = fixture.replace('// ACTUAL_DAMAGE_FAILURES', take('playerbot/strategy/DpsFsm.h', '        struct DamageSpellFailures') + ';')
    generated = fixture.replace('// ACTUAL_RANKING', ranking).replace('// ACTUAL_CASTS_AND_GUARDS', casts).replace('// ACTUAL_LAYERS', layers)
    source, binary = output / 'combat_decision_layers_fixture.cpp', output / 'combat_decision_layers_fixture'
    source.write_text(generated, encoding='utf-8')
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie', '-fsanitize=address,undefined',
                            '-I' + str(module), str(source), '-o', str(binary)], capture_output=True, text=True, timeout=60)
    (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stdout + build.stderr, end='')
        raise SystemExit(build.returncode)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    result.check_returncode()
    print('PASS source-wiring checks: snapshot/dispatch/NoTarget boundaries, boss control/priority, forced-focus fallback exclusion, control before add focus, group-fight prio5 single, control-safe retarget, immunity fallback')


if __name__ == '__main__':
    main()
