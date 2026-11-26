#!/usr/bin/env python3
"""Execute production interrupt readiness, observation and team allocation with explicit engine stubs."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='interrupt-control-'))
out.mkdir(parents=True, exist_ok=True)


def read(path):
    return (root / path).read_text(encoding='utf-8-sig')


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


stub = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "playerbot/InterruptAllocation.h"
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;
enum {EFFECT_MASK_ALL=7,MAX_EFFECT_INDEX=3,EFFECT_INDEX_0=0,EFFECT_INDEX_2=2,MECHANIC_BANISH=1,
 SPELL_EFFECT_APPLY_AURA=1,SPELL_EFFECT_INTERRUPT_CAST=2,SPELL_EFFECT_DAMAGE=3,SPELL_EFFECT_CHARGE=4,
 SPELL_AURA_MOD_CONFUSE=1,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_CHARM,
 SPELL_AURA_MOD_POSSESS,SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_ROOT,
 SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3,TRIGGERED_NONE=0,
 CLASS_WARRIOR=1,CLASS_PALADIN,CLASS_HUNTER,CLASS_ROGUE,CLASS_PRIEST,CLASS_SHAMAN,CLASS_MAGE,CLASS_WARLOCK,CLASS_DRUID};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_INFRONT,SPELL_FAILED_UNIT_NOT_INFRONT,
 SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_NO_POWER,SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS};
using SpellEffectIndex=int;
struct ObjectGuid {int id=0;ObjectGuid(int id=0):id(id){}bool operator==(ObjectGuid o)const{return id==o.id;}
 bool operator!=(ObjectGuid o)const{return id!=o.id;}bool operator<(ObjectGuid o)const{return id<o.id;}};
'''
control = '\n'.join(line for line in read('playerbot/InterruptControl.h').splitlines()
                    if not line.startswith(('#include', '#pragma')))
stub += control
stub += r'''
struct Unit;struct Player;struct PlayerbotAI;
struct SpellEntry {uint32 Id=0,Mechanic=0;int Effect[3]={},EffectMechanic[3]={},EffectApplyAuraName[3]={},EffectRadiusIndex[3]={};
 uint32 castTime=0;float range=30;};
struct Spell {Unit* actor=nullptr;SpellEntry const* m_spellInfo=nullptr;uint32 remaining=500;int state=SPELL_STATE_CASTING;
 struct Targets {Unit* target=nullptr;void setUnitTarget(Unit* u){target=u;}ObjectGuid getUnitTargetGuid();}m_targets;
 Spell(SpellEntry const* info,uint32 ms):m_spellInfo(info),remaining(ms){}
 Spell(Unit* actor,SpellEntry const* info,bool):actor(actor),m_spellInfo(info){}
 uint32 GetCastedTime(){return remaining;}int getState(){return state;}
 SpellCastResult CheckCast(bool);SpellCastResult CheckRange(bool);SpellCastResult CheckItems();
 SpellCastResult CheckPower(bool);SpellCastResult CheckCasterAuras(uint32&);
};
struct Map {std::map<int,Unit*> units;Unit* GetUnit(ObjectGuid g){auto i=units.find(g.id);return i==units.end()?nullptr:i->second;}}worldMap;
struct Unit {int guid=1,map=1,instance=1,entry=1,rank=0,ignore=0;float x=0;
 bool alive=true,world=true,hostile=true,los=true,interruptible=true,controlled=false,rooted=false,breakable=false,engaged=true,healing=false;
 uint8 immuneMask=0;Spell* casts[2]={};virtual ~Unit()=default;
 bool power=true,auras=true,items=true,stance=true,facing=true,gcd=false;
 std::set<uint32> known,cooldowns;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map&&instance==u->instance;}
 ObjectGuid GetObjectGuid(){return guid;}uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}uint32 GetEntry(){return entry;}
 char const* GetName(){return "fixture unit";}
 Map* GetMap(){return &worldMap;}float GetDistance(Unit* u){return std::abs(x-u->x);}
 Spell* GetCurrentSpell(CurrentSpellTypes type){return casts[type];}
 bool IsCrowdControlled(){return controlled;}bool HasAuraType(int aura){return aura==SPELL_AURA_MOD_ROOT&&rooted;}
 bool HasBreakableByDamageCrowdControlAura(){return breakable;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){for(auto p:casts)if(p&&p->state!=SPELL_STATE_FINISHED)return true;return false;}
 bool IsInterruptible(){return interruptible;}bool HasSpell(uint32 id){return known.count(id);}
 bool IsSpellReady(uint32 id){return !cooldowns.count(id);}
 bool IsWithinLOSInMap(Unit* u,bool){return IsInMap(u)&&u->los;}
 bool IsImmuneToSpell(SpellEntry const*,bool,uint8 mask,Unit*){return (immuneMask&mask)==mask;}
 bool IsImmuneToSpellEffect(SpellEntry const*,int i,bool){return (immuneMask&(1<<i))!=0;}
};
ObjectGuid Spell::Targets::getUnitTargetGuid(){return target?target->GetObjectGuid():ObjectGuid{};}
struct Pet:Unit {};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit {PlayerbotAI* ai=nullptr;Group* group=nullptr;Pet* pet=nullptr;int clz=CLASS_MAGE;
 bool real=false,teleport=false,mounted=false;
 Group* GetGroup(){return group;}Pet* GetPet(){return pet;}PlayerbotAI* GetPlayerbotAI(){return ai;}
 bool isRealPlayer(){return real;}bool IsBeingTeleported(){return teleport;}bool IsMounted(){return mounted;}
 int getClass(){return clz;}bool CanAttack(Unit* u){return u->hostile;}
};
struct Untyped {virtual ~Untyped()=default;};
template<class T>struct Value:Untyped {T v{};T Get(){return v;}};
struct EnemyCastingTargetValue:Value<ObjectGuid> {ai::interrupts::Memory memory;
 ai::interrupts::Memory& InterruptMemory(){return memory;}};
struct Context {std::map<std::string,std::unique_ptr<Untyped>> values;
 template<class T>Value<T>* GetValue(std::string key,std::string qualifier=""){
  if(!qualifier.empty())key+=':'+qualifier;
  if(!values.count(key))values[key]=std::make_unique<Value<T>>();
  return dynamic_cast<Value<T>*>(values.at(key).get());}
};
struct PlayerbotAI {Player* bot;Context context;bool issued=false;
 static int recorded;static void RecordSpellCast(ObjectGuid,uint32){++recorded;}
 explicit PlayerbotAI(Player* p):bot(p){p->ai=this;context.values["enemy casting interruptible target"]=std::make_unique<EnemyCastingTargetValue>();}
 Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}bool SkillIssuedThisTick(){return issued;}
 bool IsSafe(Unit* u){return u&&bot->IsInMap(u);}
 bool IsInterruptableSpellCasting(Unit* target,uint32 id,uint8 mask=EFFECT_MASK_ALL);
};
int PlayerbotAI::recorded=0;
std::map<uint32,SpellEntry> spells;
struct Facade {SpellEntry const* LookupSpellInfo(uint32 id){auto i=spells.find(id);return i==spells.end()?nullptr:&i->second;}}sServerFacade;
struct Config {float sightDistance=60;}sPlayerbotAIConfig;
uint32 GetSpellCastTime(SpellEntry const* info,Unit*){return info->castTime;}
struct RadiusStore {float radii[3]={0,8,10};float const* LookupEntry(int id){return &radii[id];}}sSpellRadiusStore;
float GetSpellRadius(float const* entry){return *entry;}
void ObservePriorityCastOf(Unit*){}
bool IsAuraApplyEffect(SpellEntry const* s,int i){return s->Effect[i]==SPELL_EFFECT_APPLY_AURA;}
int rangeChecks=0,powerChecks=0,auraChecks=0,itemChecks=0;
SpellCastResult Spell::CheckRange(bool){++rangeChecks;return actor->GetDistance(m_targets.target)<=m_spellInfo->range?
 (actor->facing?SPELL_CAST_OK:SPELL_FAILED_UNIT_NOT_INFRONT):SPELL_FAILED_OUT_OF_RANGE;}
SpellCastResult Spell::CheckItems(){++itemChecks;return actor->items?SPELL_CAST_OK:SPELL_FAILED_BAD_TARGETS;}
SpellCastResult Spell::CheckPower(bool){++powerChecks;return actor->power?SPELL_CAST_OK:SPELL_FAILED_NO_POWER;}
SpellCastResult Spell::CheckCasterAuras(uint32&){++auraChecks;return actor->auras?SPELL_CAST_OK:SPELL_FAILED_BAD_TARGETS;}
SpellCastResult Spell::CheckCast(bool){
 if(!actor->stance||actor->gcd)return SPELL_FAILED_NOT_READY;
 // Model the native early facing return, before later range/resource checks.
 if(!actor->facing)return SPELL_FAILED_NOT_INFRONT;
 uint32 param=0;for(auto result:{CheckRange(true),CheckItems(),CheckPower(true),CheckCasterAuras(param)})
  if(result!=SPELL_CAST_OK)return result;
 return SPELL_CAST_OK;
}
struct PossibleAttackTargetsValue {static int PriorityRankOf(Unit* u){return u?u->rank:0;}
 static int IgnoreModeOf(Unit* u){return u->ignore;}
 static bool IsHealerCaster(Unit* u){return u&&u->healing&&u->IsNonMeleeSpellCasted(true);}};
namespace ai {using ::PossibleAttackTargetsValue;namespace spread {
 struct TimingRule {uint32 mapId,entry,spell,remainingMs;};std::vector<TimingRule> rules;
 TimingRule const* InterruptTimingRules(size_t& count){count=rules.size();return rules.data();}
}namespace partypos {bool EngagedByParty(Player*,Unit* u){return u->engaged;}}
 namespace targetpolicy {bool IgnoresAll(int mode){return mode!=0;}}
 namespace targetadmission {bool Allows(Unit*,SpellEntry const*,Unit* target,uint8,bool){return !target->ignore;}}
}
using WorldObject=Unit;std::list<Unit*> nearby;
namespace MaNGOS {struct AnyUnfriendlyUnitInObjectRangeCheck {Unit* bot;float range;
 AnyUnfriendlyUnitInObjectRangeCheck(Unit* b,float r):bot(b),range(r){}};
 template<class Check>struct UnitListSearcher{std::list<Unit*>& units;Check& check;UnitListSearcher(std::list<Unit*>& u,Check& c):units(u),check(c){}};}
struct Cell {template<class Search>static void VisitAllObjects(WorldObject const*,Search& s,float range){
 for(auto u:nearby)if(s.check.bot->GetDistance(u)<=range&&u->hostile&&u->los)s.units.push_back(u);}};
namespace WorldTimer {uint32 getMSTime(){return 1000;}}
struct Log {template<class... T>void outError(char const*,T...) {}}sLog;
struct BotMem {int castCount=0,shEarthShocks=0;bool castThisTick=false;uint32 lastCastId=0,kickAt=0;std::map<uint32,time_t>lastOk;};
bool areaAdmission=true;int faces=0;
bool CanStartDamageArea(Player*,SpellEntry const*,Unit*){return areaAdmission;}
namespace ai {namespace dpsfsm {bool CanStartDamageArea(Player* bot,SpellEntry const* spell,Unit* target){return ::CanStartDamageArea(bot,spell,target);}}}
void FaceForCombat(Player*,Unit*){++faces;}
namespace bottrace {Unit* caster=nullptr;Unit* target=nullptr;uint32 spell=0;int casts=0;SpellCastResult result=SPELL_CAST_OK;
 SpellCastResult Cast(Unit* actor,char const*,Unit* victim,uint32 id,uint32){caster=actor;target=victim;spell=id;++casts;return result;}}
int checks=0,failures=0;
void check(bool result,char const* description){++checks;if(!result){++failures;std::cerr<<"FAIL "<<description<<'\n';}}
'''

production = '\n'.join(line for line in read('playerbot/PartyControl.h').splitlines()
                       if not line.startswith(('#include', '#pragma')))
production += '\nnamespace encountertactics {\n' + '\n'.join(
    block(read('playerbot/EncounterTactics.h'), marker) for marker in [
        '    inline bool InterruptWindowOpen(', '    inline bool InterruptAllowed(']) + '\n}\n'
production += '\n' + block(read('playerbot/PlayerbotAI.cpp'),
    'bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, uint32 spellId, uint8 effectMask)')
target = read('playerbot/strategy/values/TargetValue.cpp')
start = target.index('namespace ai { namespace interrupts {')
production += '\n' + target[start:]
production += '\nnamespace interrupts=ai::interrupts;\nnamespace partycontrol=ai::partycontrol;\n' + block(
    read('playerbot/strategy/DpsFsm.cpp'), '    static bool TickInterrupt(PlayerbotAI* ai, BotMem* m)\n    {')

driver = r'''
int main(){
 Player mage,warrior,rogue;mage.guid=1;warrior.guid=2;rogue.guid=3;
 mage.clz=CLASS_MAGE;warrior.clz=CLASS_WARRIOR;rogue.clz=CLASS_ROGUE;
 PlayerbotAI ma{&mage},wa{&warrior},ra{&rogue};
 Group group;GroupReference one{&mage,nullptr},two{&warrior,nullptr},three{&rogue,nullptr};
 group.first=&one;mage.group=warrior.group=rogue.group=&group;
 SpellEntry cast;cast.Id=9000;Spell current{&cast,500},early{&cast,2000};
 spells[1001].Id=1001;spells[1001].Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;spells[1001].range=30;
 spells[1002]=spells[1001];spells[1002].Id=1002;spells[1002].range=5;
 spells[1003]=spells[1002];spells[1003].Id=1003;
 spells[1004].Id=1004;spells[1004].Effect[0]=SPELL_EFFECT_APPLY_AURA;
 spells[1004].EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;spells[1004].range=10;
 spells[1005].Id=1005;spells[1005].Effect[0]=SPELL_EFFECT_DAMAGE;spells[1005].Effect[1]=SPELL_EFFECT_INTERRUPT_CAST;
 mage.known={1001,1004,1005};warrior.known={1002};rogue.known={1003};
 ma.context.GetValue<uint32>("spell id","counterspell")->v=1001;
 wa.context.GetValue<uint32>("spell id","pummel")->v=1002;
 ra.context.GetValue<uint32>("spell id","kick")->v=1003;
 Unit low,second,third,high;low.guid=100;second.guid=101;third.guid=102;high.guid=200;
 worldMap.units={{1,&mage},{2,&warrior},{3,&rogue},{100,&low},{101,&second},{102,&third},{200,&high}};
 auto memory=[&]() -> ai::interrupts::Memory& {return dynamic_cast<EnemyCastingTargetValue*>(
  ma.context.GetValue<ObjectGuid>("enemy casting interruptible target"))->InterruptMemory();};
 auto reset=[&](){
  nearby.clear();memory().casters.clear();memory().map=memory().instance=1;ai::spread::rules.clear();
  one.following=nullptr;two.following=nullptr;three.following=nullptr;
  current.remaining=500;current.state=SPELL_STATE_CASTING;early.remaining=2000;early.state=SPELL_STATE_CASTING;
  for(Player* p:{&mage,&warrior,&rogue}){
   p->map=p->instance=1;p->alive=p->world=true;p->real=p->teleport=p->mounted=p->gcd=false;
   p->power=p->auras=p->items=p->stance=p->facing=true;p->cooldowns.clear();p->casts[0]=p->casts[1]=nullptr;p->x=0;p->ai->issued=false;p->pet=nullptr;
   dynamic_cast<EnemyCastingTargetValue*>(p->ai->context.GetValue<ObjectGuid>("enemy casting interruptible target"))->InterruptMemory()={};
  }
  for(Unit* u:{&low,&second,&third,&high}){
   u->map=u->instance=1;u->alive=u->world=u->hostile=u->los=u->interruptible=u->engaged=true;
   u->controlled=u->rooted=u->breakable=u->healing=false;u->ignore=0;u->immuneMask=0;u->casts[0]=&current;u->casts[1]=nullptr;
  }
  low.rank=2;second.rank=1;third.rank=0;high.rank=5;low.x=1;second.x=2;third.x=3;high.x=25;
 };
 using ai::interrupts::Ready;using ai::interrupts::Select;
 reset();nearby={&low};check(Select(&ma).target==&low,"one actor uses last interrupt without high demand");
 for(int rank=0;rank<=5;++rank){low.rank=rank;check(Select(&ma).target==&low,"all six priorities are interruptible");}
 reset();nearby={&low,&high};high.casts[0]=&early;
 check(!Select(&ma).spell,"one actor reserves last ready interrupt for observed early high cast");
 high.casts[0]=nullptr;check(!Select(&ma).spell,"idle previously observed high caster keeps covering actor reserved");
 high.controlled=true;check(Select(&ma).target==&low,"native control releases high reserve");
 high.controlled=false;check(Select(&ma).target==&low,"released observation does not reserve idle high again");
 reset();nearby={&low,&high};high.casts[0]=nullptr;
 check(Select(&ma).target==&low,"unobserved high-priority melee enemy does not reserve interrupt");
 reset();one.following=&two;two.following=&three;nearby={&low,&second,&third,&high};high.casts[0]=&early;
 auto md=Select(&ma),wd=Select(&wa),rd=Select(&ra);
 check(!md.spell,"only ranged actor is reserved for distant high caster");
 check(wd.spell&&rd.spell&&wd.target!=rd.target,"three actors spend two surplus interrupts on different low casts");
 check((wd.target==&low||rd.target==&low)&&(wd.target==&second||rd.target==&second),"surplus chooses priorities 2 and 1 before 0");
 check(Select(&ra).target==rd.target&&Select(&ma).target==md.target,"team assignment is independent of caller evaluation order");
 high.casts[0]=nullptr;check(!Select(&ma).spell,"only ranged coverage remains reserved while observed high caster idles");
 high.engaged=false;check(Select(&ma).spell&&Select(&wa).spell&&Select(&ra).spell,"leaving encounter releases reserve and all three low casts are covered");
 reset();one.following=&two;two.following=&three;
 Unit nearHigh;nearHigh.guid=201;nearHigh.rank=3;nearHigh.x=3;nearHigh.casts[0]=&early;worldMap.units[201]=&nearHigh;
 high.casts[0]=&early;nearby={&low,&second,&third,&nearHigh,&high};
 check(!Select(&ma).spell,"near priority 3 does not replace unique ranged coverage of distant priority 5 reserve");
 wd=Select(&wa);rd=Select(&ra);check(wd.spell&&rd.spell&&wd.target!=rd.target,
  "multiple high threats still allow two surplus melee interrupts on low casts");
 reset();spells[1008]=spells[1001];spells[1008].Id=1008;spells[1008].Effect[0]=SPELL_EFFECT_CHARGE;
 spells[1008].Effect[1]=SPELL_EFFECT_INTERRUPT_CAST;warrior.known.insert(1008);
 wa.context.GetValue<uint32>("spell id","intercept")->v=1008;high.casts[0]=&early;
 warrior.facing=false;check(!Ready(&warrior,&high,1008,false),"back-facing charge cannot reserve before native root and path checks finish");
 check(!Ready(&warrior,&low,1008,true),"back-facing charge cannot execute through facing fallback");
 group.first=&two;nearby={&low,&high};check(Select(&wa).target==&low,
  "unvalidated back-facing charge does not reserve warrior instead of usable nearby interrupt");
 warrior.facing=true;check(Ready(&warrior,&high,1008,false),"fully successful native charge probe remains usable coverage");
 group.first=&one;wa.context.GetValue<uint32>("spell id","intercept")->v=0;warrior.known.erase(1008);
 reset();one.following=&two;two.following=&three;nearby={&low,&second,&high};high.x=3;
 md=Select(&ma);wd=Select(&wa);rd=Select(&ra);
 int highOwners=(md.target==&high)+(wd.target==&high)+(rd.target==&high);
 check(highOwners==1,"one live high cast is assigned to exactly one of three actors");
 check(int(bool(md.spell))+int(bool(wd.spell))+int(bool(rd.spell))==2,"one high cast and one low cast consume two actors while one stays ready");
 reset();one.following=&two;two.following=&three;nearby={&low,&second,&high};high.x=3;high.casts[0]=&early;
 (void)Select(&ma);high.casts[0]=nullptr;mage.alive=false;
 check(int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==1,
  "surviving members retain one reserve after former observation anchor dies");
 high.engaged=false;check(Select(&wa).spell&&Select(&ra).spell,"surviving members release reserve after high threat leaves combat");
 reset();nearby={&low,&high};check(Select(&ma).target==&high,"priority 5 outranks priority 2");
 high.rank=3;low.rank=4;check(Select(&ma).target==&low,"priority 4 outranks priority 3");
 high.rank=0;low.rank=1;check(Select(&ma).target==&low,"priority 1 outranks priority 0");
 reset();nearby={&low};current.remaining=501;check(!Select(&ma).spell,"planner does not execute before common deadline");
 current.remaining=500;check(Select(&ma).target==&low,"planner executes at exactly 500ms");
 current.remaining=0;check(!Select(&ma).spell,"zero remaining ordinary cast is not scheduled");
 current.remaining=2000;current.state=SPELL_STATE_CHANNELING;check(Select(&ma).target==&low,"channel is scheduled immediately");
 ai::spread::rules={{1,1,9000,300}};check(!Select(&ma).spell,"boss rule remains authoritative for channels");
 reset();nearby={&low};low.engaged=false;check(!Select(&ma).spell,"unengaged caster is excluded");
 low.engaged=true;low.instance=2;check(!Select(&ma).spell,"cross-instance enemy is excluded");
 reset();one.following=&two;nearby={&low};mage.cooldowns.insert(1001);warrior.instance=2;
 check(!Select(&ma).spell,"cross-instance actor cannot cover current group");
 reset();nearby={&low,&high};high.casts[0]=&early;high.instance=2;
 check(Select(&ma).target==&low,"cross-instance high caster cannot reserve an actor");
 reset();nearby={&low,&high};high.casts[0]=&early;high.x=40;
 check(Select(&ma).target==&low,"high caster outside actual interrupt range does not reserve an actor");
 reset();nearby={&low,&high};high.casts[0]=&early;high.immuneMask=7;
 check(Select(&ma).target==&low,"immune high caster does not consume nominal coverage");
 reset();nearby={&low};
 check(Ready(&mage,&low,1001,true),"ready spell passes native probe");
 areaAdmission=false;check(!Ready(&mage,&low,1001,true)&&!Ready(&mage,&low,1001,false),
  "damage-area rejection excludes both execution and nominal reserve readiness");areaAdmission=true;
 mage.power=false;check(!Ready(&mage,&low,1001,true),"empty resource rejects coverage");mage.power=true;
 low.x=31;check(!Ready(&mage,&low,1001,true),"real spell range rejects coverage");low.x=1;
 low.los=false;check(!Ready(&mage,&low,1001,true),"missing LOS rejects coverage");low.los=true;
 mage.cooldowns.insert(1001);check(!Ready(&mage,&low,1001,true),"cooldown rejects coverage");mage.cooldowns.clear();
 ma.issued=true;check(!Select(&ma).spell,"calling actor already issued a skill this tick cannot execute");ma.issued=false;
 mage.gcd=true;check(!Ready(&mage,&low,1001,true),"native GCD rejects coverage");mage.gcd=false;
 mage.stance=false;check(!Ready(&mage,&low,1001,true),"native form or stance rejects coverage");mage.stance=true;
 mage.mounted=true;check(!Ready(&mage,&low,1001,true),"mounted actor cannot cover cast");mage.mounted=false;
 mage.casts[0]=&early;check(!Ready(&mage,&low,1001,true),"busy actor cannot cover cast");mage.casts[0]=nullptr;
 low.immuneMask=1;check(!Ready(&mage,&low,1001,true),"actual stop effect immunity rejects coverage");
 check(Ready(&mage,&low,1005,true),"secondary damage immunity does not hide usable interrupt effect");low.immuneMask=0;
 low.interruptible=false;check(!Ready(&mage,&low,1001,true),"pure interrupt cannot stop uninterruptible native cast");
 check(Ready(&mage,&low,1004,true),"effective stun can stop uninterruptible native cast");low.interruptible=true;
 mage.facing=false;check(Ready(&mage,&low,1001,true),"instant turn can cover otherwise ready cast");
 int const oldPower=powerChecks,oldAura=auraChecks,oldItems=itemChecks;
 mage.power=false;check(!Ready(&mage,&low,1001,true),"early facing error cannot hide resource failure");mage.power=true;
 mage.auras=false;check(!Ready(&mage,&low,1001,true),"early facing error cannot hide silence or control");mage.auras=true;
 mage.items=false;check(!Ready(&mage,&low,1001,true),"early facing error cannot hide equipment requirement");mage.items=true;
 low.x=31;check(!Ready(&mage,&low,1001,true),"early facing error cannot hide distance failure");low.x=1;
 check(powerChecks>oldPower&&auraChecks>oldAura&&itemChecks>oldItems,"facing fallback executes native resource aura and item probes");
 mage.facing=true;low.casts[0]=nullptr;
 check(Ready(&mage,&low,1001,false),"idle threat readiness probes do not require active enemy cast");
 check(!Ready(&mage,&low,1001,true),"idle target cannot receive executed interrupt");
 check(!Ready(&mage,&low,9999,false),"unknown spell cannot be counted as coverage");
 check(ai::interrupts::IsInterruptSpell(&mage,1001),"registered learned interrupt is recognized");
 check(!ai::interrupts::IsInterruptSpell(&mage,1004),"ordinary unregistered class stun does not become interrupt by effect alone");
 reset();nearby={&low};
 spells[1006]=spells[1001];spells[1006].Id=1006;spells[1006].range=100;
 spells[1006].Effect[0]=SPELL_EFFECT_APPLY_AURA;spells[1006].EffectApplyAuraName[0]=SPELL_AURA_MOD_SILENCE;
 spells[1006].EffectRadiusIndex[0]=1;mage.known.insert(1006);mage.cooldowns.insert(1001);
 ma.context.GetValue<uint32>("spell id","arcane torrent")->v=1006;
 low.x=8;check(Select(&ma).spell==1006,"racial silence uses actual 8-yard effect radius");
 low.x=8.01;check(!Select(&ma).spell,"self-range racial silence cannot cover enemy outside 8 yards");
 ma.context.GetValue<uint32>("spell id","arcane torrent")->v=0;mage.known.erase(1006);
 reset();nearby={&low};Pet pet;pet.guid=10;pet.known={1007};mage.pet=&pet;mage.clz=CLASS_WARLOCK;
 spells[1007]=spells[1001];spells[1007].Id=1007;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 check(Select(&ma).spell==1007,"warlock pet Spell Lock participates in owner assignment");
 pet.cooldowns.insert(1007);check(!Select(&ma).spell,"pet cooldown is checked independently of owner");pet.cooldowns.clear();
 pet.power=false;check(!Ready(&mage,&low,1007,true),"pet resource failure rejects nominal owner coverage");pet.power=true;
 pet.auras=false;check(!Ready(&mage,&low,1007,true),"pet silence rejects nominal owner coverage");pet.auras=true;
 pet.alive=false;check(!Select(&ma).spell,"dead pet cannot cover an interrupt");pet.alive=true;
 pet.instance=2;check(!Select(&ma).spell,"cross-instance pet cannot cover an interrupt");pet.instance=1;
 pet.x=40;check(!Select(&ma).spell,"coverage range is measured from actual pet caster");pet.x=0;
 mage.known.insert(1004);ma.context.GetValue<uint32>("spell id","shadowfury")->v=1004;
 nearby={&low,&second};auto own=Select(&ma);
 check(own.spell&&Select(&ma).target==own.target,"owner and pet remain one team capacity slot");
 mage.clz=CLASS_MAGE;ma.context.GetValue<uint32>("spell id","shadowfury")->v=0;
 reset();one.following=&two;two.following=&three;nearby={&low,&second,&third};
 auto beforeStale=Select(&ma);wa.issued=ra.issued=true;
 check(Ready(&warrior,&low,1002,true),"remote actor's stale issued flag does not hide native readiness");
 auto afterStale=Select(&ma);check(beforeStale.target==afterStale.target&&beforeStale.spell==afterStale.spell,
  "remote stale tick flags do not remove team surplus from caller allocation");wa.issued=ra.issued=false;
 reset();one.following=&two;two.following=&three;
 std::vector<Unit> dense(23);
 for(size_t i=0;i<dense.size();++i){auto& u=dense[i];u.guid=300+int(i);u.x=1+float(i%3);u.casts[0]=&current;
  u.rank=i<3?5-int(i):int(i%3);nearby.push_back(&u);worldMap.units[u.guid]=&u;}
 auto denseMage=Select(&ma),denseWarrior=Select(&wa),denseRogue=Select(&ra);
 check(denseMage.target&&denseMage.target->rank>=3&&denseWarrior.target&&denseWarrior.target->rank>=3
  &&denseRogue.target&&denseRogue.target->rank>=3,"dense engaged 5/4/3 plus twenty low casts assigns high priorities first");
 check(denseMage.target!=denseWarrior.target&&denseMage.target!=denseRogue.target&&denseWarrior.target!=denseRogue.target,
  "dense high casts each have exactly one actor");
 for(size_t i=0;i<3;++i)dense[i].casts[0]=&early;
 denseMage=Select(&ma);denseWarrior=Select(&wa);denseRogue=Select(&ra);
 check(int(bool(denseMage.spell))+int(bool(denseWarrior.spell))+int(bool(denseRogue.spell))==2,
  "dense early high threats retain one shared reserve and permit two low casts");
 for(int query=0;query<8;++query){
  auto nextMage=Select(&ma),nextWarrior=Select(&wa),nextRogue=Select(&ra);
  check(nextMage.target==denseMage.target&&nextWarrior.target==denseWarrior.target&&nextRogue.target==denseRogue.target,
   "repeated native-state queries do not accumulate per-actor reservations");}
 for(size_t i=0;i<3;++i)dense[i].casts[0]=nullptr;
 check(int(bool(Select(&ma).spell))+int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==2,
  "dense observed idle high threats keep exactly one shared reserve");
 for(size_t i=0;i<3;++i)dense[i].engaged=false;
 check(Select(&ma).spell&&Select(&wa).spell&&Select(&ra).spell,
  "dense high threats leaving combat releases final reserve to low casts");
 reset();one.following=&two;two.following=&three;
 Unit healer;healer.guid=400;healer.rank=0;healer.x=25;healer.healing=true;healer.casts[0]=&early;
 worldMap.units[400]=&healer;high.x=3;high.casts[0]=&early;nearby={&low,&second,&third,&high,&healer};
 (void)Select(&ma);healer.casts[0]=nullptr;healer.healing=false;
 md=Select(&ma);wd=Select(&wa);rd=Select(&ra);
 check(int(bool(md.spell))+int(bool(wd.spell))+int(bool(rd.spell))==1,
  "three actors retain generic plus observed healing reserves and spend one surplus interrupt");
 check(!md.spell,"extra healing reserve preserves unique ranged coverage of distant idle healer");
 healer.alive=false;
 check(int(bool(Select(&ma).spell))+int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==2,
  "dead healer releases extra reserve while generic high threat keeps one");
 healer.alive=true;healer.healing=true;healer.casts[0]=&early;(void)Select(&ma);
 healer.casts[0]=nullptr;healer.healing=false;healer.controlled=true;
 check(int(bool(Select(&ma).spell))+int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==2,
  "controlled healer releases extra reserve immediately");
 healer.controlled=false;
 check(int(bool(Select(&ma).spell))+int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==2,
  "released healer observation does not reappear until a new real healing cast");
 healer.healing=true;healer.casts[0]=&current;one.following=nullptr;
 check(Select(&ma).target==&healer,"priority 0 current heal consumes last actor before generic reserve");
 high.casts[0]=&current;
 check(Select(&ma).target==&healer,"priority 0 current heal is selected before ordinary priority 5 cast");
 healer.healing=false;healer.casts[0]=nullptr;healer.engaged=false;
 check(Select(&ma).target==&high,"ordinary priority 5 resumes after healing threat leaves");
 reset();one.following=&two;two.following=&three;
 for(size_t i=0;i<dense.size();++i){auto& u=dense[i];u.engaged=true;u.controlled=false;u.casts[0]=i<3?&early:&current;u.healing=false;nearby.push_back(&u);}
 dense[3].healing=true;dense[3].casts[0]=&early;(void)Select(&ma);
 dense[3].casts[0]=nullptr;dense[3].healing=false;
 denseMage=Select(&ma);denseWarrior=Select(&wa);denseRogue=Select(&ra);
 check(int(bool(denseMage.spell))+int(bool(denseWarrior.spell))+int(bool(denseRogue.spell))==1,
  "dense 23-enemy mixed pack keeps one generic and one observed-healer reserve");
 for(int query=0;query<8;++query){
  auto nextMage=Select(&ma),nextWarrior=Select(&wa),nextRogue=Select(&ra);
  check(nextMage.target==denseMage.target&&nextWarrior.target==denseWarrior.target&&nextRogue.target==denseRogue.target,
   "repeated dense queries keep two shared reserves without accumulating personal reservations");}
 dense[3].engaged=false;
 check(int(bool(Select(&ma).spell))+int(bool(Select(&wa).spell))+int(bool(Select(&ra).spell))==2,
  "dense healer departure releases only the additional healing reserve");
 reset();nearby={&low};BotMem execution;
 check(TickInterrupt(&ma,&execution),"actual FSM interrupt tick executes shared selected self spell");
 check(bottrace::caster==&mage&&bottrace::target==&low&&bottrace::spell==1001,
  "actual FSM emits selected target and spell through actual player caster");
 check(execution.castCount==1&&execution.castThisTick&&execution.lastCastId==1001&&execution.kickAt==1000,
  "actual FSM records successful interrupt in its normal cast accounting");
 int const recorded=PlayerbotAI::recorded,nativeCasts=bottrace::casts;
 areaAdmission=false;check(!TickInterrupt(&ma,&execution)&&bottrace::casts==nativeCasts,
  "actual FSM retains damage-area admission before native emission");areaAdmission=true;
 bottrace::result=SPELL_FAILED_NOT_READY;
 check(!TickInterrupt(&ma,&execution)&&execution.castCount==1&&PlayerbotAI::recorded==recorded,
  "failed native interrupt does not record a success or consume synthetic reservation");bottrace::result=SPELL_CAST_OK;
 reset();nearby={&low};mage.clz=CLASS_WARLOCK;mage.pet=&pet;pet.alive=pet.world=true;pet.instance=1;pet.x=0;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 int const beforePetFaces=faces;BotMem petExecution;
 check(TickInterrupt(&ma,&petExecution),"actual FSM executes selected pet Spell Lock without CastChecked player-only rejection");
 check(bottrace::caster==&pet&&bottrace::spell==1007&&faces==beforePetFaces,
  "actual FSM emits through actual pet and does not face owner for pet cast");
 check(petExecution.castCount==1&&petExecution.lastCastId==1007,
  "pet interrupt success is accounted to owner FSM once");mage.clz=CLASS_MAGE;
 std::cout<<checks<<" interrupt planner/readiness checks, "<<failures<<" failures\n";return failures?1:0;
}
'''
cpp, exe = out / 'fixture.cpp', out / 'fixture'
cpp.write_text(stub + production + driver, encoding='utf-8')
build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
    '-Wno-misleading-indentation', '-Wno-unused-parameter', '-fsanitize=address,undefined',
    '-fno-pie', '-no-pie', '-I' + str(root), str(cpp), '-o', str(exe)], capture_output=True, text=True)
(out / 'compile.log').write_text(build.stdout + build.stderr)
if build.returncode:
    print(build.stderr)
    raise SystemExit(build.returncode)
run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=20)
(out / 'result.log').write_text(run.stdout + run.stderr)
print(run.stdout + run.stderr, end='')
raise SystemExit(run.returncode)
