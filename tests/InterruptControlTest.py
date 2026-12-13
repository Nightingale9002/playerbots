#!/usr/bin/env python3
"""Execute production interrupt readiness, observation and team allocation with explicit engine stubs."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--stale-target-negative-control', action='store_true',
                    help='Restore the cached target access to verify the lifetime regression fails.')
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
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "playerbot/InterruptAllocation.h"
#include "playerbot/TargetRulePolicy.h"
using uint8=uint8_t;using uint32=uint32_t;using uint64=uint64_t;using int32=int32_t;
enum {EFFECT_MASK_ALL=7,MAX_EFFECT_INDEX=3,EFFECT_INDEX_0=0,EFFECT_INDEX_2=2,AURA_INTERRUPT_FLAG_DAMAGE=0x2,MECHANIC_BANISH=1,
 MECHANIC_POLYMORPH=2,MECHANIC_SAPPED=3,MECHANIC_SLEEP=4,MECHANIC_FREEZE=5,MECHANIC_SHACKLE=6,
 MECHANIC_FEAR=7,MECHANIC_STUN=8,MECHANIC_KNOCKOUT=9,MECHANIC_DISORIENTED=10,MECHANIC_HORROR=11,MECHANIC_TURN=12,
 SPELL_EFFECT_NONE=0,SPELL_EFFECT_APPLY_AURA=1,SPELL_EFFECT_INTERRUPT_CAST=2,SPELL_EFFECT_DAMAGE=3,SPELL_EFFECT_CHARGE=4,
 SPELL_EFFECT_HEALTH_LEECH=5,SPELL_EFFECT_HEAL=6,SPELL_EFFECT_ATTACK_ME=7,SPELL_AURA_PERIODIC_LEECH=20,SPELL_AURA_MOD_TAUNT=21,
 SPELL_EFFECT_HEAL_MAX_HEALTH=8,SPELL_EFFECT_HEAL_MECHANICAL=9,SPELL_EFFECT_HEAL_PCT=10,
 SPELL_EFFECT_APPLY_AREA_AURA_PARTY=11,SPELL_EFFECT_APPLY_AREA_AURA_FRIEND=12,
 SPELL_AURA_PERIODIC_HEAL=22,SPELL_AURA_MOD_HEALING_PCT=23,SPELL_AURA_MOD_HEALING_DONE=24,
 SPELL_AURA_MOD_CONFUSE=1,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_CHARM,
 SPELL_AURA_MOD_POSSESS,SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_ROOT,
 SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3,SPELL_STATE_TRAVELING=4,TRIGGERED_NONE=0,
 SPELLMOD_COOLDOWN=1,TYPEID_PLAYER=4,
 CLASS_WARRIOR=1,CLASS_PALADIN,CLASS_HUNTER,CLASS_ROGUE,CLASS_PRIEST,CLASS_SHAMAN,CLASS_MAGE,CLASS_WARLOCK,CLASS_DRUID};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_INFRONT,SPELL_FAILED_UNIT_NOT_INFRONT,
 SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_NO_POWER,SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS};
using SpellEffectIndex=int;
struct ObjectGuid {int id=0;ObjectGuid(int id=0):id(id){}bool operator==(ObjectGuid o)const{return id==o.id;}
 bool operator!=(ObjectGuid o)const{return id!=o.id;}bool operator<(ObjectGuid o)const{return id<o.id;}
 explicit operator bool()const{return id!=0;}};
'''
control = '\n'.join(line for line in read('playerbot/InterruptControl.h').splitlines()
                    if not line.startswith(('#include', '#pragma')))
stub += control
stub += r'''
struct Unit;struct Player;struct PlayerbotAI;
struct SpellEntry {uint32 Id=0,Mechanic=0,AuraInterruptFlags=0;int Effect[3]={},EffectMechanic[3]={},EffectApplyAuraName[3]={},EffectRadiusIndex[3]={};
 uint32 castTime=0,RecoveryTime=0,CategoryRecoveryTime=0,Category=0,StartRecoveryCategory=133,StartRecoveryTime=1500;float range=30;};
struct Spell {Unit* actor=nullptr;SpellEntry const* m_spellInfo=nullptr;uint32 remaining=500;int state=SPELL_STATE_CASTING;
 bool m_ignoreGCD=false,m_IsTriggeredSpell=false;
 struct Targets {Unit* target=nullptr;ObjectGuid guid;void setUnitTarget(Unit* u);
  ObjectGuid getUnitTargetGuid(){return guid;}Unit* getUnitTarget(){return target;}}m_targets;
 Spell(SpellEntry const* info,uint32 ms):m_spellInfo(info),remaining(ms){}
 Spell(Unit* actor,SpellEntry const* info,bool):actor(actor),m_spellInfo(info){}
 uint32 GetCastedTime(){return remaining;}int getState(){return state;}
 SpellCastResult CheckCast(bool);SpellCastResult CheckRange(bool);SpellCastResult CheckItems();
 SpellCastResult CheckPower(bool);SpellCastResult CheckCasterAuras(uint32&);
};
struct Map {std::map<int,Unit*> units;Unit* GetUnit(ObjectGuid g){auto i=units.find(g.id);return i==units.end()?nullptr:i->second;}}worldMap;
bool NativeCooldownReady(Unit*,uint32);
struct AuraHolder {SpellEntry const* info=nullptr;SpellEntry const* GetSpellProto()const{return info;}bool IsDeleted()const{return false;}
 ObjectGuid GetCasterGuid()const{return {};}uint32 GetId()const{return info?info->Id:0;}
 int GetAuraDuration()const{return -1;}bool HasMechanic(int mechanic)const{return info&&info->Mechanic==uint32(mechanic);}};
using SpellAuraHolder=AuraHolder;
struct Unit {int guid=1,map=1,instance=1,entry=1,rank=0,ignore=0;float x=0;
 bool alive=true,world=true,hostile=true,los=true,interruptible=true,controlled=false,rooted=false,breakable=false,engaged=true,healing=false;
 Unit* victim=nullptr;
 uint8 immuneMask=0;Spell* casts[2]={};virtual ~Unit()=default;
 SpellEntry healingInfo{};Spell healingSpell{&healingInfo,500};
 bool power=true,auras=true,items=true,stance=true,facing=true,gcd=false,mechanic=false;
 std::set<uint32> known,cooldowns,categoryCooldowns,immuneSpells;Player* modOwner=nullptr;
 Player* GetSpellModOwner(){return modOwner;}virtual uint32 GetTypeId(){return 0;}
 bool IsPlayer(){return GetTypeId()==TYPEID_PLAYER;}bool IsInCombat(){return engaged;}
 bool IsFriend(Unit* unit){return !unit->hostile;}Unit* GetVictim(){return victim;}
 Player const* GetControllingPlayer() const;
 Unit* GetOwner(){return nullptr;}
 bool HasAura(uint32 id){return auraHolders.count(id);}
 bool CanAttack(Unit* u){return u->hostile;}
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map&&instance==u->instance;}
 ObjectGuid GetObjectGuid(){return guid;}uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}uint32 GetEntry(){return entry;}
 uint32 GetGUIDLow(){return guid;}
 char const* GetName(){return "fixture unit";}
 Map* GetMap(){return &worldMap;}float GetDistance(Unit* u){return std::abs(x-u->x);}
 Spell* GetCurrentSpell(CurrentSpellTypes type){
  Spell* cast=casts[type];
  if(type!=CURRENT_GENERIC_SPELL||!healing||!cast)return cast;
  healingInfo=*cast->m_spellInfo;
  healingInfo.Effect[0]=SPELL_EFFECT_HEAL;
  healingSpell=*cast;
  healingSpell.m_spellInfo=&healingInfo;
  return &healingSpell;
 }
 int interruptions=0;void InterruptSpell(CurrentSpellTypes type,bool){if(casts[type]){++interruptions;casts[type]->state=SPELL_STATE_FINISHED;casts[type]=nullptr;}}
 std::map<int,AuraHolder*> auraHolders;auto const& GetSpellAuraHolderMap(){return auraHolders;}
 bool IsCrowdControlled(){return controlled;}bool HasAuraType(int aura){return aura==SPELL_AURA_MOD_ROOT&&rooted;}
 bool HasBreakableByDamageCrowdControlAura(){return breakable;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){for(auto p:casts)if(p&&p->state!=SPELL_STATE_FINISHED)return true;return false;}
 bool IsInterruptible(){return interruptible;}bool HasSpell(uint32 id){return known.count(id);}
 bool IsSpellReady(uint32 id){return NativeCooldownReady(this,id);}
 bool IsWithinLOSInMap(Unit* u,bool){return IsInMap(u)&&u->los;}
 bool IsImmuneToSpell(SpellEntry const* info,bool,uint8 mask,Unit*){return immuneSpells.count(info->Id)||(immuneMask&mask)==mask;}
 bool IsImmuneToSpellEffect(SpellEntry const* info,int i,bool){return immuneSpells.count(info->Id)||(immuneMask&(1<<i))!=0;}
};
void Spell::Targets::setUnitTarget(Unit* u){target=u;guid=u?u->GetObjectGuid():ObjectGuid{};}
struct Pet:Unit {};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}
 uint32 GetId(){return 1;}bool IsMember(ObjectGuid);};
struct Player:Unit {PlayerbotAI* ai=nullptr;Group* group=nullptr;Pet* pet=nullptr;int clz=CLASS_MAGE;
 bool real=false,teleport=false,mounted=false;std::map<uint32,int32> cooldownMods;int modReads=0,modConsumes=0;
 Player(){modOwner=this;}uint32 GetTypeId()override{return TYPEID_PLAYER;}
 template<class T>void ApplySpellMod(uint32 id,int,T& duration,bool consume=true){
  ++modReads;if(consume)++modConsumes;duration=T(std::max<int64_t>(0,int64_t(duration)+cooldownMods[id]));}
 Group* GetGroup(){return group;}Pet* GetPet(){return pet;}PlayerbotAI* GetPlayerbotAI(){return ai;}
 bool isRealPlayer(){return real;}bool IsBeingTeleported(){return teleport;}bool IsMounted(){return mounted;}
 int getClass(){return clz;}
};
Player const* Unit::GetControllingPlayer()const{return modOwner;}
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
 static bool IsTank(Player*){return false;}
 static int recorded;static void RecordSpellCast(ObjectGuid,uint32){++recorded;}
 explicit PlayerbotAI(Player* p):bot(p){p->ai=this;context.values["enemy casting interruptible target"]=std::make_unique<EnemyCastingTargetValue>();}
 Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}bool SkillIssuedThisTick(){return issued;}
 bool IsSafe(Unit* u){return u&&bot->IsInMap(u);}
 bool IsInterruptableSpellCasting(Unit* target,uint32 id,uint8 mask=EFFECT_MASK_ALL);
};
int PlayerbotAI::recorded=0;
std::map<uint32,SpellEntry> spells;
 bool NativeCooldownReady(Unit* actor,uint32 id){auto i=spells.find(id);return i!=spells.end()&&!actor->cooldowns.count(id)
  &&(!i->second.Category||!actor->categoryCooldowns.count(i->second.Category));}
struct Facade {SpellEntry const* LookupSpellInfo(uint32 id){auto i=spells.find(id);return i==spells.end()?nullptr:&i->second;}}sServerFacade;
struct Config {float sightDistance=60;uint32 reactDelay=100;}sPlayerbotAIConfig;
uint32 GetSpellCastTime(SpellEntry const* info,Unit*){return info->castTime;}
struct RadiusStore {float radii[3]={0,8,10};float const* LookupEntry(int id){return &radii[id];}}sSpellRadiusStore;
float GetSpellRadius(float const* entry){return *entry;}
void ObservePriorityCastOf(Unit*){}
bool IsAuraApplyEffect(SpellEntry const* s,int i){return s->Effect[i]==SPELL_EFFECT_APPLY_AURA;}
int rangeChecks=0,powerChecks=0,auraChecks=0,itemChecks=0;
bool nativeCastAdmission=true,targetAdmission=true;
int exactPlanningProbes=0,nativeReadyProbes=0;
SpellCastResult Spell::CheckRange(bool){++rangeChecks;return actor->GetDistance(m_targets.target)<=m_spellInfo->range?
 (actor->facing?SPELL_CAST_OK:SPELL_FAILED_UNIT_NOT_INFRONT):SPELL_FAILED_OUT_OF_RANGE;}
SpellCastResult Spell::CheckItems(){++itemChecks;return actor->items?SPELL_CAST_OK:SPELL_FAILED_BAD_TARGETS;}
SpellCastResult Spell::CheckPower(bool){++powerChecks;return actor->power?SPELL_CAST_OK:SPELL_FAILED_NO_POWER;}
SpellCastResult Spell::CheckCasterAuras(uint32&){++auraChecks;return actor->auras?SPELL_CAST_OK:SPELL_FAILED_BAD_TARGETS;}
SpellCastResult Spell::CheckCast(bool){
 ++nativeReadyProbes;
 if(!nativeCastAdmission||!NativeCooldownReady(actor,m_spellInfo->Id)||!actor->stance
  ||(actor->gcd&&m_spellInfo->StartRecoveryCategory&&!m_ignoreGCD))return SPELL_FAILED_NOT_READY;
 if(m_ignoreGCD&&ai::interrupts::IsPlanningProbe(actor,m_spellInfo,m_targets.target))++exactPlanningProbes;
 // Model the native early facing return, before later range/resource checks.
 if(!actor->facing)return SPELL_FAILED_NOT_INFRONT;
 uint32 param=0;for(auto result:{CheckRange(true),CheckItems(),CheckPower(true),CheckCasterAuras(param)})
  if(result!=SPELL_CAST_OK)return result;
 return SPELL_CAST_OK;
}
struct PossibleAttackTargetsValue {static int PriorityRankOf(Unit* u){return u?u->rank:0;}
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return ai::targetpolicy::IgnoreMode(u->ignore);}
 static bool IsHealerCaster(Unit*);};
namespace ai {using ::PossibleAttackTargetsValue;namespace spread {
 struct TimingRule {uint32 mapId,entry,spell,remainingMs;};std::vector<TimingRule> rules;
 TimingRule const* InterruptTimingRules(size_t& count){count=rules.size();return rules.data();}
}namespace partypos {bool EngagedByParty(Player*,Unit* u){return u->engaged;}
 bool MechanicOwnsPosition(Player* p){return p&&p->mechanic;}}
 namespace targetadmission {bool Allows(Unit*,SpellEntry const*,Unit*,uint8,bool);}
}
uint32 GetAllSpellMechanicMask(SpellEntry const* s){return s->Mechanic|s->EffectMechanic[0]|s->EffectMechanic[1]|s->EffectMechanic[2];}
uint32 GetSpellMechanicMask(SpellEntry const* s,uint8){return GetAllSpellMechanicMask(s);}
bool IsSpellEffectDamage(SpellEntry const& s,SpellEffectIndex i){return s.Effect[i]==SPELL_EFFECT_DAMAGE||s.Effect[i]==SPELL_EFFECT_HEALTH_LEECH;}
bool IsSpellEffectsDamage(SpellEntry const& s){for(auto e:s.Effect)if(e&&e!=SPELL_EFFECT_DAMAGE&&e!=SPELL_EFFECT_HEALTH_LEECH)return false;return true;}
bool IsPositiveEffect(SpellEntry const*,SpellEffectIndex,Unit*,Unit* target){return !target->hostile;}
using WorldObject=Unit;std::list<Unit*> nearby;
namespace MaNGOS {struct AnyUnfriendlyUnitInObjectRangeCheck {Unit* bot;float range;
 AnyUnfriendlyUnitInObjectRangeCheck(Unit* b,float r):bot(b),range(r){}};
 template<class Check>struct UnitListSearcher{std::list<Unit*>& units;Check& check;UnitListSearcher(std::list<Unit*>& u,Check& c):units(u),check(c){}};}
struct Cell {template<class Search>static void VisitAllObjects(WorldObject const*,Search& s,float range){
 for(auto u:nearby)if(s.check.bot->GetDistance(u)<=range&&u->hostile&&u->los)s.units.push_back(u);}};
namespace WorldTimer {uint32 getMSTime(){return 1000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
bool Group::IsMember(ObjectGuid guid){for(auto p=first;p;p=p->next())if(p->getSource()->GetObjectGuid()==guid)return true;return false;}
namespace ai {namespace gruul {bool AllowsTaunt(Player*,Unit*){return true;}}}
namespace ai::pullback {bool HoldDps(Player*,Unit*){return false;}}
struct Log {int assignments=0;template<class... T>void outError(char const* text,T...) {
 if(std::string(text).find("[DPSFSM-KICK-ASSIGN]")!=std::string::npos)++assignments;}}sLog;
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
# Use the real admission classifier and both real timing guards. Other encounter
# admission is represented by an explicit independent veto, never by an always-OK
# substitute for timing. This catches preparation being blocked after CheckCast.
admission = read('playerbot/TargetCastAdmission.h')
timing_start = admission.index('        bool hostile = false, taunt = false, interrupt = false, damage = false, disruption = false;')
timing_end = admission.index('        if (direct)\n', timing_start)
boss_timing_start = admission.index('            bool const allowed = encountertactics::InterruptAllowed(target)')
boss_timing_end = admission.index(';', boss_timing_start) + 1
production += '\nnamespace ai { namespace targetadmission {\n' + r'''
bool Allows(Unit* caster,SpellEntry const* spell,Unit* target,uint8 mask,bool direct){
 Player* bot=caster->GetSpellModOwner();if(!bot)return true;
''' + admission[timing_start:timing_end] + r'''
''' + '\nif(disruption){\n' + admission[boss_timing_start:boss_timing_end] + r'''
 if(!allowed)return false;}
 (void)damage;(void)taunt;
 return targetAdmission&&!target->ignore;
}
} }
'''
production += '\n' + block(read('playerbot/PlayerbotAI.cpp'),
    'bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, uint32 spellId, uint8 effectMask)')
target = read('playerbot/strategy/values/TargetValue.cpp')
production += '\n' + block(read('playerbot/strategy/values/PossibleAttackTargetsValue.cpp'),
    'bool PossibleAttackTargetsValue::IsHealerCaster(Unit* target)')
start = target.index('namespace ai { namespace interrupts {')
if args.stale_target_negative_control:
    lookup = 'Unit* target = caster->GetMap()->GetUnit(cast->m_targets.getUnitTargetGuid());'
    assert target.count(lookup) == 1, 'The negative control must replace exactly one target lookup.'
    target = target.replace(lookup, 'Unit* target = cast->m_targets.getUnitTarget();', 1)
production += '\n' + target[start:]
production += '\nnamespace interrupts=ai::interrupts;\nnamespace partycontrol=ai::partycontrol;\n' + block(
    read('playerbot/strategy/DpsFsm.cpp'), '    static bool TickInterrupt(PlayerbotAI* ai, BotMem* m)\n    {')

driver = r'''
int main(){
 Player mage,warrior,rogue,paladin;mage.guid=1;warrior.guid=2;rogue.guid=3;paladin.guid=4;
 PlayerbotAI ma{&mage},wa{&warrior},ra{&rogue},pa{&paladin};
 Group group;GroupReference one{&mage,nullptr},two{&warrior,nullptr},three{&rogue,nullptr},four{&paladin,nullptr};
 mage.group=warrior.group=rogue.group=paladin.group=&group;
 SpellEntry cast;cast.Id=9000;Spell current{&cast,500},early{&cast,2000};
 spells[1001].Id=1001;spells[1001].Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;
 spells[1001].range=30;spells[1001].RecoveryTime=24000;
 spells[1001].StartRecoveryCategory=spells[1001].StartRecoveryTime=0;
 spells[1002]=spells[1001];spells[1002].Id=1002;spells[1002].range=5;spells[1002].RecoveryTime=10000;
 spells[1002].StartRecoveryCategory=133;spells[1002].StartRecoveryTime=1500;
 spells[1003]=spells[1002];spells[1003].Id=1003;
 spells[1004].Id=1004;spells[1004].Effect[0]=SPELL_EFFECT_APPLY_AURA;
 spells[1004].EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;spells[1004].range=10;spells[1004].RecoveryTime=20000;
 spells[1005].Id=1005;spells[1005].Effect[0]=SPELL_EFFECT_DAMAGE;spells[1005].Effect[1]=SPELL_EFFECT_INTERRUPT_CAST;
 spells[1006]=spells[1004];spells[1006].Id=1006;spells[1006].range=100;spells[1006].RecoveryTime=120000;
 spells[1006].EffectApplyAuraName[0]=SPELL_AURA_MOD_SILENCE;spells[1006].EffectRadiusIndex[0]=1;
 spells[1007]=spells[1001];spells[1007].Id=1007;
 spells[1007].StartRecoveryCategory=133;spells[1007].StartRecoveryTime=1500;
 spells[1008]=spells[1004];spells[1008].Id=1008;spells[1008].range=5;spells[1008].RecoveryTime=45000;
 spells[1009]=spells[1004];spells[1009].Id=1009;spells[1009].RecoveryTime=60000;
 auto const baseSpells=spells;
 Unit low,second,third,high,healer,otherHealer;
 low.guid=100;second.guid=101;third.guid=102;high.guid=200;healer.guid=400;otherHealer.guid=401;
 Pet pet;pet.guid=10;
 worldMap.units={{1,&mage},{2,&warrior},{3,&rogue},{4,&paladin},{10,&pet},
  {100,&low},{101,&second},{102,&third},{200,&high},{400,&healer},{401,&otherHealer}};
 auto memoryOf=[&](PlayerbotAI& ai) -> ai::interrupts::Memory& {return dynamic_cast<EnemyCastingTargetValue*>(
  ai.context.GetValue<ObjectGuid>("enemy casting interruptible target"))->InterruptMemory();};
 auto team=[&](std::initializer_list<GroupReference*> refs){
  group.first=nullptr;GroupReference* previous=nullptr;
  for(auto ref:refs){ref->following=nullptr;if(previous)previous->following=ref;else group.first=ref;previous=ref;}
 };
 auto reset=[&](){
  nearby.clear();spells=baseSpells;ai::spread::rules.clear();areaAdmission=true;nativeCastAdmission=targetAdmission=true;sPlayerbotAIConfig.reactDelay=100;
  one.following=two.following=three.following=four.following=nullptr;group.first=&one;
  current.remaining=500;current.state=SPELL_STATE_CASTING;early.remaining=2000;early.state=SPELL_STATE_CASTING;
  for(Player* p:{&mage,&warrior,&rogue,&paladin}){
   p->map=p->instance=1;p->alive=p->world=true;p->real=p->teleport=p->mounted=p->gcd=p->mechanic=false;
   p->power=p->auras=p->items=p->stance=p->facing=true;p->cooldowns.clear();p->categoryCooldowns.clear();
   p->cooldownMods.clear();p->modReads=p->modConsumes=0;p->modOwner=p;p->immuneSpells.clear();
   p->casts[0]=p->casts[1]=nullptr;p->x=0;p->ai->issued=false;p->pet=nullptr;
   memoryOf(*p->ai)={};
   for(auto& value:p->ai->context.values)
    if(value.first.compare(0,9,"spell id:")==0)dynamic_cast<Value<uint32>*>(value.second.get())->v=0;
  }
  mage.clz=CLASS_MAGE;warrior.clz=CLASS_WARRIOR;rogue.clz=CLASS_ROGUE;paladin.clz=CLASS_PALADIN;
  mage.known={1001,1004,1005};warrior.known={1002};rogue.known={1003};paladin.known={1009};
  ma.context.GetValue<uint32>("spell id","counterspell")->v=1001;
  wa.context.GetValue<uint32>("spell id","pummel")->v=1002;
  ra.context.GetValue<uint32>("spell id","kick")->v=1003;
  pa.context.GetValue<uint32>("spell id","hammer of justice")->v=1009;
  pet=Pet{};pet.guid=10;pet.modOwner=&mage;pet.known={1007};
  for(Unit* u:{&low,&second,&third,&high,&healer,&otherHealer}){
   u->map=u->instance=u->entry=1;u->alive=u->world=u->hostile=u->los=u->interruptible=u->engaged=true;
   u->controlled=u->rooted=u->breakable=u->healing=false;u->ignore=0;u->immuneMask=0;u->immuneSpells.clear();
   u->casts[0]=&current;u->casts[1]=nullptr;
  }
  low.rank=2;second.rank=1;third.rank=0;high.rank=5;healer.rank=otherHealer.rank=0;
  low.x=1;second.x=2;third.x=3;high.x=25;healer.x=3;otherHealer.x=25;
 };
 using ai::interrupts::Ready;using ai::interrupts::Select;using ai::interrupts::Decision;using ai::interrupts::Reservation;
 auto count=[](std::initializer_list<Decision> decisions){int n=0;for(auto d:decisions)n+=bool(d.spell);return n;};
 auto observe=[&](PlayerbotAI& observer,Unit& unit){
  unit.healing=true;unit.casts[0]=&early;(void)Select(&observer);unit.casts[0]=nullptr;unit.healing=false;
 };
 auto enableConcussion=[&](){warrior.known.insert(1008);wa.context.GetValue<uint32>("spell id","concussion blow")->v=1008;};
 reset();nearby={&low};check(Select(&ma).target==&low,"one actor uses last interrupt without healer demand");
 for(int rank=0;rank<=5;++rank){low.rank=rank;check(Select(&ma).target==&low,"all six ordinary priorities are interruptible");}
 reset();nearby={&low,&high};high.casts[0]=&early;
 check(Reservation(&ma).target==&high&&!Select(&ma).spell,"early high priority cast receives a concrete owner who waits to fire");
 high.casts[0]=nullptr;check(Select(&ma).target==&low,"remembered non-healing high caster does not retain a reserve");
 high.casts[0]=&current;check(Select(&ma).target==&high,"ordinary priority 5 outranks priority 2");
 high.rank=3;low.rank=4;check(Select(&ma).target==&low,"ordinary priority 4 outranks priority 3");
 high.rank=0;low.rank=1;check(Select(&ma).target==&low,"ordinary priority 1 outranks priority 0");
 reset();team({&one,&two,&three});nearby={&low,&second,&third,&high};high.casts[0]=&early;
 auto md=Select(&ma),wd=Select(&wa),rd=Select(&ra),pd=Decision{};
 check(count({md,wd,rd})==2,"early priority task keeps one owner while two due ordinary casts can fire");
 check(md.target!=wd.target&&md.target!=rd.target&&wd.target!=rd.target,"ordinary team assignments cover three distinct casts");
 check(Select(&ra).target==rd.target&&Select(&ma).target==md.target,"assignment is independent of caller evaluation order");
 high.casts[0]=&current;high.x=3;
 md=Select(&ma);wd=Select(&wa);rd=Select(&ra);
 check((md.target==&high)+(wd.target==&high)+(rd.target==&high)==1,"one ordinary high cast has exactly one owner");
 check(count({md,wd,rd})==3,"ordinary high cast does not additionally consume a synthetic reserve");
 reset();nearby={&low,&healer};healer.casts[0]=nullptr;healer.healing=true;
 check(Select(&ma).target==&low,"healer flag without a real observed healing cast does not reserve");
 reset();mage.map=low.map=healer.map=544;
 low.entry=healer.entry=17256;low.rank=5;
 SpellEntry darkMending=cast;darkMending.Id=30528;darkMending.Effect[0]=SPELL_EFFECT_HEAL;
 Spell darkMendingCast{&darkMending,500};healer.casts[0]=&darkMendingCast;
 nearby={&low,&healer};
 Decision const mendingInterrupt=Select(&ma);
 check(mendingInterrupt.target==&healer&&mendingInterrupt.healing,
  "Dark Mending from an engaged off-target channeler outranks ordinary rank-5 casts");
 healer.casts[0]=nullptr;
 check(!Select(&ma).spell,"observed channeler retains an interrupt for its next heal");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};observe(ma,healer);
 md=Select(&ma);rd=Select(&ra);pd=Select(&pa);
 check(count({md,rd,pd})==2&&!pd.spell&&md.spell==1001&&rd.spell==1003,
  "ready 60s HoJ is reserved globally while ready 24s Counterspell and 10s Kick remain usable");
 check(md.target!=rd.target,"two ordinary skills cover distinct casts while one concrete skill is reserved");
 high.x=3;nearby.push_back(&high);
 check(!Select(&pa).spell,"ordinary priority 5 cannot consume reserved 60s HoJ");
 healer.healing=true;healer.casts[0]=&current;
 md=Select(&ma);rd=Select(&ra);pd=Select(&pa);
 check((md.target==&healer)+(rd.target==&healer)==1&&!pd.spell,
  "normal actor covers current healing before emergency HoJ is considered");
 check(count({md,rd,pd})==2,"normal healing plus ordinary priority 5 uses two actors without emergency");
 mage.cooldowns.insert(1001);rogue.cooldowns.insert(1003);
 pd=Select(&pa);check(pd.target==&healer&&pd.spell==1009,"reserved HoJ stops current healing when no normal skill can cover it");
 healer.healing=false;healer.casts[0]=nullptr;
 check(!Select(&pa).spell,"only emergency skill cannot be spent on ordinary priority 5 while idle healer remains");
 reset();team({&one,&four});nearby={&low,&healer};healer.healing=true;healer.casts[0]=&current;
 md=Select(&ma);pd=Select(&pa);
 check(md.target==&healer&&md.spell==1001&&!pd.spell,
  "emergency is not spent merely to free normal healing actor for another ordinary cast");
 reset();team({&one,&two});enableConcussion();spells[1008].range=30;
 nearby={&low,&healer};healer.x=20;low.immuneSpells.insert(1001);observe(ma,healer);
 healer.healing=true;healer.casts[0]=&current;
 md=Select(&ma);wd=Select(&wa);
 check(md.target==&healer&&md.spell==1001&&wd.target==&low&&wd.spell==1002,
  "normal actor heals coverage and reserved actor short skill handles exclusive ordinary target without emergency");
 reset();team({&one,&four});nearby={&healer,&otherHealer};
 healer.healing=otherHealer.healing=true;healer.casts[0]=otherHealer.casts[0]=&current;
 md=Select(&ma);pd=Select(&pa);
 check(pd.target==&healer&&pd.spell==1009&&md.target==&otherHealer&&md.spell==1001,
  "emergency HoJ takes near H1 and displaces ordinary Counterspell to ranged H2 to cover both heals");
 reset();team({&two});enableConcussion();nearby={&low,&high,&healer};high.x=3;observe(wa,healer);
 wd=Select(&wa);check(wd.target==&high&&wd.spell==1002,"same actor can spend independent 10s Pummel while 45s Concussion Blow is reserved");
 healer.healing=true;healer.casts[0]=&current;
 wd=Select(&wa);check(wd.target==&healer&&wd.spell==1002,"normal short skill covers healing instead of emergency skill on same actor");
 warrior.cooldowns.insert(1002);
 wd=Select(&wa);check(wd.target==&healer&&wd.spell==1008,"same actor uses emergency long skill only after short skill becomes unavailable");
 reset();team({&two});enableConcussion();nearby={&low,&healer};observe(wa,healer);
 spells[1002].Category=spells[1008].Category=77;
 spells[1002].CategoryRecoveryTime=10000;spells[1008].CategoryRecoveryTime=45000;
 check(!Select(&wa).spell,"actual shared positive category cooldown also protects other spell on reserved caster");
 healer.healing=true;healer.casts[0]=&current;
 check(Select(&wa).spell==1002,"shared category short skill remains a normal healing interrupt before emergency long skill");
 healer.healing=false;healer.casts[0]=nullptr;
 spells[1002].CategoryRecoveryTime=0;
 check(Select(&wa).spell==1002,"same category with no positive category recovery does not spend reserved category");
 spells[1002].CategoryRecoveryTime=10000;
 spells[1002].Category=78;
 check(Select(&wa).spell==1002,"different category leaves same actor short skill available");
 spells[1002].Category=spells[1008].Category=0;
 check(Select(&wa).spell==1002,"zero category does not create a false shared cooldown");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer,&otherHealer};
 healer.rank=5;healer.x=25;otherHealer.rank=0;otherHealer.x=3;observe(ma,healer);observe(ma,otherHealer);
 md=Select(&ma);rd=Select(&ra);pd=Select(&pa);
 check(count({md,rd,pd})==2&&!pd.spell&&md.spell,
  "all remembered healers are scanned globally before choosing longest usable skill on lower-priority healer");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};spells[1001].RecoveryTime=60000;observe(ma,healer);
 check(!Select(&ma).spell&&Select(&pa).spell==1009,"equal longest cooldowns use stable actor order rather than reserve both actors");
 reset();team({&two});enableConcussion();nearby={&low,&healer};spells[1002].RecoveryTime=45000;observe(wa,healer);
 check(Select(&wa).spell==1008,"equal longest cooldown skills on one actor reserve first stable spell and leave independent peer usable");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};
 spells[1009].RecoveryTime=1000;spells[1009].Category=77;spells[1009].CategoryRecoveryTime=60000;observe(ma,healer);
 check(!Select(&pa).spell&&Select(&ma).spell,"category recovery length participates in longest cooldown selection");
 spells[1001].Category=78;spells[1001].CategoryRecoveryTime=90000;
 check(!Select(&ma).spell&&Select(&pa).spell,"longer category cooldown outranks another skill's longer own recovery");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};
 paladin.cooldownMods[1009]=-55000;observe(ma,healer);
 check(!Select(&ma).spell&&Select(&pa).spell==1009,"read-only player cooldown modifiers change actual longest usable skill");
 check(mage.modReads+rogue.modReads+paladin.modReads>0&&mage.modConsumes+rogue.modConsumes+paladin.modConsumes==0,
  "cooldown comparison applies native spell modifiers without consuming charges");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};
 spells[1001].Category=77;spells[1001].CategoryRecoveryTime=60000;mage.cooldownMods[1001]=-23000;observe(ma,healer);
 check(!Select(&pa).spell&&Select(&ma).spell==1001,"player spell modifiers apply to both own and category recovery lengths");
 for(int state=0;state<4;++state){
  reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};observe(ma,healer);
  if(state==0)healer.alive=false;else if(state==1)healer.controlled=true;else if(state==2)healer.engaged=false;else healer.breakable=true;
  check(count({Select(&ma),Select(&ra),Select(&pa)})==3,"dead controlled departed or protected healer immediately releases emergency reserve");
  healer.alive=true;healer.controlled=healer.breakable=false;healer.engaged=true;
  check(count({Select(&ma),Select(&ra),Select(&pa)})==3,"released healer observation stays released until a fresh healing cast");
 }
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};observe(ma,healer);mage.alive=false;
 check(count({Select(&ra),Select(&pa)})==1&&!Select(&pa).spell,"surviving members retain concrete reserve after observation anchor dies");
 healer.engaged=false;check(count({Select(&ra),Select(&pa)})==2,"surviving members release reserve when healer leaves encounter");
 reset();nearby={&low,&healer};healer.x=25;observe(ma,healer);
 mage.map=low.map=healer.map=2;check(Select(&ma).target==&low,"new map clears old healer observation");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};healer.x=25;observe(ma,healer);
 check(!Select(&ma).spell&&Select(&pa).spell==1009,"out-of-range 60s HoJ cannot replace actual ranged 24s reserve");
 healer.x=31;check(count({Select(&ma),Select(&ra),Select(&pa)})==3,"healer without any usable range coverage releases concrete reserve");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};healer.immuneSpells.insert(1009);observe(ma,healer);
 check(!Select(&ma).spell&&Select(&pa).spell==1009,"spell-immune longest candidate does not reserve merely nominal coverage");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};paladin.cooldowns.insert(1009);observe(ma,healer);
 check(!Select(&ma).spell&&Select(&ra).spell&&!Select(&pa).spell,"longest skill on native cooldown is excluded before selecting actual reserve");
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};
 spells[1009].Category=77;spells[1009].CategoryRecoveryTime=60000;paladin.categoryCooldowns.insert(77);observe(ma,healer);
 check(!Select(&ma).spell&&Select(&ra).spell,"native category cooldown excludes longest candidate from available coverage");
 reset();nearby={&low,&healer};healer.instance=2;healer.healing=true;healer.casts[0]=&early;
 check(Select(&ma).target==&low,"cross-instance healer cannot reserve current encounter skill");
 reset();team({&one,&two});nearby={&low};mage.cooldowns.insert(1001);warrior.instance=2;
 check(!Select(&ma).spell,"cross-instance actor cannot cover current group");
 reset();spells[1012]=spells[1001];spells[1012].Id=1012;spells[1012].Effect[0]=SPELL_EFFECT_CHARGE;
 spells[1012].Effect[1]=SPELL_EFFECT_INTERRUPT_CAST;warrior.known.insert(1012);
 wa.context.GetValue<uint32>("spell id","intercept")->v=1012;warrior.facing=false;
 check(!Ready(&warrior,&healer,1012,false),"back-facing charge cannot reserve before native root and path checks finish");
 check(!Ready(&warrior,&low,1012,true),"back-facing charge cannot execute through facing fallback");
 warrior.facing=true;check(Ready(&warrior,&healer,1012,false),"successful native charge probe remains usable coverage");
 reset();nearby={&low};current.remaining=501;check(!Select(&ma).spell,"planner does not execute before common deadline");
 current.remaining=500;check(Select(&ma).target==&low,"planner executes at exactly 500ms");
 current.remaining=0;check(!Select(&ma).spell,"zero remaining ordinary cast is not scheduled");
 current.remaining=2000;current.state=SPELL_STATE_CHANNELING;check(Select(&ma).target==&low,"channel is scheduled immediately");
 ai::spread::rules={{1,1,9000,300}};check(!Select(&ma).spell,"boss rule remains authoritative for channels");
 reset();nearby={&low};low.engaged=false;check(!Select(&ma).spell,"unengaged caster is excluded");
 low.engaged=true;low.instance=2;check(!Select(&ma).spell,"cross-instance enemy is excluded");
 reset();nearby={&low};
 check(Ready(&mage,&low,1001,true),"ready spell passes native probe");
 areaAdmission=false;check(!Ready(&mage,&low,1001,true)&&!Ready(&mage,&low,1001,false),
  "damage-area rejection excludes both execution and nominal reserve readiness");areaAdmission=true;
 mage.power=false;check(!Ready(&mage,&low,1001,true),"empty resource rejects coverage");mage.power=true;
 low.x=31;check(!Ready(&mage,&low,1001,true),"real spell range rejects coverage");low.x=1;
 low.los=false;check(!Ready(&mage,&low,1001,true),"missing LOS rejects coverage");low.los=true;
 mage.cooldowns.insert(1001);check(!Ready(&mage,&low,1001,true),"cooldown rejects coverage");mage.cooldowns.clear();
 ma.issued=true;check(!Select(&ma).spell,"calling actor already issued a skill this tick cannot execute");ma.issued=false;
 mage.gcd=true;check(!Ready(&mage,&low,1004,true),"native GCD rejects an ability in its actual GCD category");
 check(Ready(&mage,&low,1001,true),"zero-GCD Counterspell remains usable during ordinary GCD");mage.gcd=false;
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
 reset();nearby={&low};mage.known.insert(1006);mage.cooldowns.insert(1001);
 ma.context.GetValue<uint32>("spell id","arcane torrent")->v=1006;
 low.x=8;check(Select(&ma).spell==1006,"racial silence uses actual 8-yard effect radius");
 low.x=8.01;check(!Select(&ma).spell,"self-range racial silence cannot cover enemy outside 8 yards");
 reset();nearby={&low,&healer};mage.known.insert(1006);mage.cooldowns.insert(1001);healer.x=8.01;
 ma.context.GetValue<uint32>("spell id","arcane torrent")->v=1006;healer.healing=true;healer.casts[0]=&early;
 check(Select(&ma).spell==1006,"racial outside actual healer effect radius remains available for ordinary nearby cast");
 reset();nearby={&low};mage.pet=&pet;mage.clz=CLASS_WARLOCK;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 check(Select(&ma).spell==1007,"warlock pet Spell Lock participates in owner assignment");
 pet.cooldowns.insert(1007);check(!Select(&ma).spell,"pet cooldown is checked independently of owner");pet.cooldowns.clear();
 pet.power=false;check(!Ready(&mage,&low,1007,true),"pet resource failure rejects nominal owner coverage");pet.power=true;
 pet.auras=false;check(!Ready(&mage,&low,1007,true),"pet silence rejects nominal owner coverage");pet.auras=true;
 pet.alive=false;check(!Select(&ma).spell,"dead pet cannot cover an interrupt");pet.alive=true;
 pet.instance=2;check(!Select(&ma).spell,"cross-instance pet cannot cover an interrupt");pet.instance=1;
 pet.x=40;check(!Select(&ma).spell,"coverage range is measured from actual pet caster");pet.x=0;
 ma.context.GetValue<uint32>("spell id","shadowfury")->v=1004;nearby={&low,&second};
 check(Select(&ma).spell==1004,"ordinary candidates prefer shorter usable cooldown over pet spell-list order");
 auto own=Select(&ma);check(own.spell&&Select(&ma).target==own.target,"owner and pet remain one team capacity slot");
 reset();nearby={&low,&healer};healer.x=25;mage.pet=&pet;mage.clz=CLASS_WARLOCK;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 ma.context.GetValue<uint32>("spell id","shadowfury")->v=1004;observe(ma,healer);
 check(Select(&ma).spell==1004,"reserved pet spell does not lock owner's independent short interrupt");
 spells[1007].Category=spells[1004].Category=77;
 spells[1007].CategoryRecoveryTime=24000;spells[1004].CategoryRecoveryTime=20000;
 check(Select(&ma).spell==1004,"same category number on pet and owner is not a shared actual-caster cooldown");
 for(int state=0;state<4;++state){
  pet.alive=true;pet.instance=1;pet.x=0;pet.cooldowns.clear();
  if(state==0)pet.alive=false;else if(state==1)pet.instance=2;else if(state==2)pet.x=60;else pet.cooldowns.insert(1007);
  check(Select(&ma).spell==1004,"invalid reserved pet candidate releases coverage and keeps usable owner skill available");
 }
 reset();team({&one,&three,&four});nearby={&low,&second,&third,&healer};mage.pet=&pet;mage.clz=CLASS_WARLOCK;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 spells[1007].Category=77;spells[1007].CategoryRecoveryTime=60000;mage.cooldownMods[1007]=-23000;observe(ma,healer);
 check(!Select(&ma).spell&&Select(&pa).spell==1009,"pet with own recovery modifies own length and preserves native category length");
 spells[1007].RecoveryTime=0;
 check(Select(&ma).spell==1007&&!Select(&pa).spell,"pet without own recovery applies native owner modifier to category length");
 check(mage.modReads>0&&mage.modConsumes==0,"pet cooldown probing does not consume owner spell modifier charges");
 reset();team({&one,&two,&three});nearby={&low,&second,&third};
 auto beforeStale=Select(&ma);wa.issued=ra.issued=true;
 check(Ready(&warrior,&low,1002,true),"remote actor stale issued flag does not hide native readiness");
 auto afterStale=Select(&ma);check(beforeStale.target==afterStale.target&&beforeStale.spell==afterStale.spell,
  "remote stale tick flags do not remove team surplus from caller allocation");
 reset();team({&one,&three,&four});std::vector<Unit> dense(23);
 for(size_t i=0;i<dense.size();++i){auto& u=dense[i];u.guid=300+int(i);u.x=1+float(i%3);u.casts[0]=&current;
  u.rank=i<3?5-int(i):int(i%3);nearby.push_back(&u);worldMap.units[u.guid]=&u;}
 auto denseMage=Select(&ma),denseRogue=Select(&ra),densePaladin=Select(&pa);
 check(count({denseMage,denseRogue,densePaladin})==3&&denseMage.target->rank>=3&&denseRogue.target->rank>=3&&densePaladin.target->rank>=3,
  "dense 23 ordinary casts allocate all actors to priorities 5 4 3 without high reserve");
 check(denseMage.target!=denseRogue.target&&denseMage.target!=densePaladin.target&&denseRogue.target!=densePaladin.target,
  "dense ordinary high casts each have exactly one actor");
 for(size_t i=0;i<3;++i)dense[i].casts[0]=&early;
 check(count({Reservation(&ma),Reservation(&ra),Reservation(&pa)})==3
  &&count({Select(&ma),Select(&ra),Select(&pa)})==0,"dense early casts get three distinct assignments without firing early");
 for(size_t i=0;i<3;++i)dense[i].casts[0]=&current;
 observe(ma,dense[20]);observe(ma,dense[21]);
 denseMage=Select(&ma);denseRogue=Select(&ra);densePaladin=Select(&pa);
 check(count({denseMage,denseRogue,densePaladin})==2&&!densePaladin.spell,
  "dense 23-enemy pack with multiple observed healers reserves exactly one concrete 60s HoJ");
 for(int query=0;query<8;++query){
  auto nextMage=Select(&ma),nextRogue=Select(&ra),nextPaladin=Select(&pa);
  check(nextMage.target==denseMage.target&&nextRogue.target==denseRogue.target&&nextPaladin.spell==0,
   "repeated dense native-state queries do not accumulate healer or actor reservations");
 }
 dense[20].engaged=false;
 check(count({Select(&ma),Select(&ra),Select(&pa)})==2,"one surviving remembered healer retains the single shared emergency skill");
 dense[21].engaged=false;
 check(count({Select(&ma),Select(&ra),Select(&pa)})==3,"last remembered healer leaving combat releases the emergency skill");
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
 // Execute real planning, Ready and admission with explicit engine state.
 using ai::interrupts::ShouldHoldForInterrupt;
 using ai::interrupts::CanYieldDamageCast;
 using ai::interrupts::IsPlanningProbe;
 using ai::interrupts::AllowsSpellUse;
 SpellEntry damageInfo;damageInfo.Id=9100;damageInfo.Effect[0]=SPELL_EFFECT_DAMAGE;
 Spell damageCast{&damageInfo,1800};damageCast.m_targets.setUnitTarget(&low);
 reset();mage.casts[0]=&damageCast;
 worldMap.units.erase(low.guid);
 check(!CanYieldDamageCast(&mage),"removed target is rejected even while the cached object remains alive");
 worldMap.units[low.guid]=&low;
 damageCast.m_targets.target=nullptr;
 check(CanYieldDamageCast(&mage),"current map target remains usable when the spell cache has no pointer");
 {
  auto removed=std::make_unique<Unit>();removed->guid=777;
  worldMap.units[removed->guid]=removed.get();damageCast.m_targets.setUnitTarget(removed.get());
  worldMap.units.erase(removed->guid);removed.reset();
  check(!CanYieldDamageCast(&mage),"destroyed cached damage target is rejected without reading freed memory");
  mage.casts[0]=nullptr;mage.casts[1]=&damageCast;damageCast.state=SPELL_STATE_CHANNELING;
  check(!CanYieldDamageCast(&mage),"destroyed cached channel target is rejected without reading freed memory");
  Unit replacement;replacement.guid=777;replacement.hostile=false;worldMap.units[777]=&replacement;
  check(!CanYieldDamageCast(&mage),"current target hostility takes precedence over a destroyed cached target");
  replacement.hostile=true;
  check(CanYieldDamageCast(&mage),"current map replacement is resolved without touching the destroyed cache");
  worldMap.units.erase(777);
 }
 damageCast.state=SPELL_STATE_CASTING;damageCast.m_targets.setUnitTarget(&low);
 reset();nearby={&healer};healer.healing=true;mage.casts[0]=&damageCast;
 auto const beforeProbeCasts=bottrace::casts;auto const beforeProbeRecords=PlayerbotAI::recorded;
 auto yielding=Select(&ma);
 check(CanYieldDamageCast(&mage)&&yielding.target==&healer&&yielding.healing,
  "busy pure damage caster remains assignable for a current healing interrupt");
 check(mage.casts[0]==&damageCast&&damageCast.state==SPELL_STATE_CASTING
  &&bottrace::casts==beforeProbeCasts&&PlayerbotAI::recorded==beforeProbeRecords,
  "readiness and allocation probes neither cancel nor issue the current damage spell");
 healer.healing=false;check(!Select(&ma).spell,"busy damage caster cannot yield for ordinary damage interruption");
 healer.healing=true;damageInfo.Effect[1]=SPELL_EFFECT_HEAL;
 check(!CanYieldDamageCast(&mage)&&!Select(&ma).spell,"mixed healing damage cast is protected");
 damageInfo.Effect[1]=SPELL_EFFECT_APPLY_AURA;damageInfo.EffectApplyAuraName[1]=SPELL_AURA_MOD_STUN;
 check(!CanYieldDamageCast(&mage)&&!Select(&ma).spell,"damage plus control cast is protected");
 damageInfo.Effect[1]=damageInfo.EffectApplyAuraName[1]=0;damageInfo.Mechanic=MECHANIC_BANISH;
 check(!CanYieldDamageCast(&mage),"mechanic-bearing damage cast is protected");damageInfo.Mechanic=0;
 mage.mechanic=true;check(!CanYieldDamageCast(&mage),"encounter-owned current cast is protected");mage.mechanic=false;
 low.hostile=false;check(!CanYieldDamageCast(&mage),"friendly-target cast cannot yield as hostile damage");low.hostile=true;
 damageInfo.Effect[0]=SPELL_EFFECT_HEALTH_LEECH;
 check(!CanYieldDamageCast(&mage),"health-restoring leech is not a pure damage cast");damageInfo.Effect[0]=SPELL_EFFECT_DAMAGE;
 damageCast.m_IsTriggeredSpell=true;check(!CanYieldDamageCast(&mage),"triggered current cast is protected");damageCast.m_IsTriggeredSpell=false;
 mage.casts[0]=nullptr;mage.casts[1]=&damageCast;damageCast.state=SPELL_STATE_CHANNELING;
 check(CanYieldDamageCast(&mage)&&Select(&ma).healing,"pure damage channel may yield for healing interruption");
 damageCast.state=SPELL_STATE_CASTING;mage.casts[1]=nullptr;
 mage.casts[0]=&damageCast;mage.interruptions=0;BotMem yieldedExecution;
 check(TickInterrupt(&ma,&yieldedExecution)&&mage.interruptions==1
  &&damageCast.state==SPELL_STATE_FINISHED&&bottrace::target==&healer,
  "actual FSM cancels only selected pure damage and emits its assigned healing interrupt");
 damageCast.state=SPELL_STATE_CASTING;mage.casts[0]=&damageCast;mage.interruptions=0;
 nativeCastAdmission=false;
 check(!TickInterrupt(&ma,&yieldedExecution)&&mage.interruptions==0&&mage.casts[0]==&damageCast,
  "native readiness veto leaves current damage untouched before actual execution");nativeCastAdmission=true;
 damageInfo.Effect[1]=SPELL_EFFECT_HEAL;
 check(!TickInterrupt(&ma,&yieldedExecution)&&mage.interruptions==0,
  "actual FSM never cancels healing mixed into an existing cast");damageInfo.Effect[1]=0;
 mage.mechanic=true;
 check(!TickInterrupt(&ma,&yieldedExecution)&&mage.interruptions==0,
  "actual FSM never cancels encounter-owned current damage");mage.mechanic=false;
 healer.healing=false;
 check(!TickInterrupt(&ma,&yieldedExecution)&&mage.interruptions==0,
  "actual FSM does not cancel damage merely for an ordinary enemy cast");

 reset();team({&four});nearby={&healer};healer.healing=true;healer.casts[0]=&early;early.remaining=10000;
 int const beforeEarly=exactPlanningProbes;
 auto const firstAssignment=Reservation(&pa);
 check(firstAssignment.spell==1009&&firstAssignment.target==&healer,"a concrete healing skill is assigned at the beginning of a long native cast");
 check(exactPlanningProbes>beforeEarly,"native readiness probe sees exact synchronous planning context");
 check(!ShouldHoldForInterrupt(&pa)&&!Select(&pa).spell,"long cast protects its skill without holding ordinary GCD or firing early");
 check(Ready(&paladin,&healer,1009,true),"native actual admission accepts a valid cast before the old hard 500ms deadline");
 check(!IsPlanningProbe(&paladin,&spells[1009],&healer),"planning context does not leak outside readiness scope");
 early.remaining=2001;check(!ShouldHoldForInterrupt(&pa),"normal GCD is not held before the final 1500 plus 500ms");
 early.remaining=2000;check(ShouldHoldForInterrupt(&pa),"GCD hold starts at its exact final normal-GCD plus firing window boundary");
 healer.healing=false;memoryOf(pa)={};check(ShouldHoldForInterrupt(&pa)&&Reservation(&pa).spell==1009,
  "ordinary active casts receive the same early skill allocation and late GCD protection");healer.healing=true;
 {
  ai::interrupts::PlanningProbeScope scope(&paladin,&spells[1009],&healer,true);
  check(IsPlanningProbe(&paladin,&spells[1009],&healer),"context matches exact candidate triple");
  check(!IsPlanningProbe(&mage,&spells[1009],&healer)
   &&!IsPlanningProbe(&paladin,&spells[1004],&healer)
   &&!IsPlanningProbe(&paladin,&spells[1009],&otherHealer),"planning cannot widen another actor spell or target");
  check(Ready(&paladin,&healer,1009,true),"nested actual readiness retains normal native admission");
  check(IsPlanningProbe(&paladin,&spells[1009],&healer),"nested probe restores exact outer context");
 }
 check(!IsPlanningProbe(&paladin,&spells[1009],&healer),"outer scope also restores actual timing context");
 paladin.gcd=true;check(ShouldHoldForInterrupt(&pa),"current normal GCD does not prevent assigning its future interrupt");
 early.remaining=500;
 check(!Select(&pa).spell,"planning never bypasses actual native GCD at the firing deadline");
 paladin.gcd=false;check(Select(&pa).spell==1009,"actual firing becomes valid only after native GCD is ready");
 early.remaining=2000;paladin.cooldowns.insert(1009);
 check(!Reservation(&pa).spell&&!ShouldHoldForInterrupt(&pa),"planning does not ignore skill cooldown");paladin.cooldowns.clear();
 spells[1009].Category=77;paladin.categoryCooldowns.insert(77);
 check(!Reservation(&pa).spell,"planning does not ignore category cooldown");paladin.categoryCooldowns.clear();
 nativeCastAdmission=false;check(!Reservation(&pa).spell,"native admission veto remains authoritative during planning");nativeCastAdmission=true;
 targetAdmission=false;check(!Reservation(&pa).spell,"non-timing target admission veto remains authoritative during planning");targetAdmission=true;
 paladin.power=false;check(!Reservation(&pa).spell,"planning still checks actual resources");paladin.power=true;
 paladin.auras=false;check(!Reservation(&pa).spell,"planning still checks native silence or control");paladin.auras=true;
 healer.x=11;check(!Reservation(&pa).spell,"planning cannot claim out-of-range coverage");healer.x=3;
 healer.los=false;check(!Reservation(&pa).spell,"planning cannot claim blocked LOS coverage");healer.los=true;
 healer.immuneSpells.insert(1009);check(!Reservation(&pa).spell,"planning cannot claim immune stop effect coverage");healer.immuneSpells.clear();
 healer.casts[0]=nullptr;check(!ShouldHoldForInterrupt(&pa),"canceled or completed cast releases its hold");healer.casts[0]=&early;
 healer.alive=false;check(!ShouldHoldForInterrupt(&pa),"dead caster releases its hold");
 reset();team({&two,&four});nearby={&healer};healer.healing=true;healer.casts[0]=&early;
 check(ShouldHoldForInterrupt(&wa)&&!ShouldHoldForInterrupt(&pa),
  "normal-first plan holds one short-CD owner instead of every possible interrupter");
 paladin.cooldowns.insert(1009);
 check(ShouldHoldForInterrupt(&wa)&&!ShouldHoldForInterrupt(&pa),
  "reserved long skill on cooldown falls through to available short skill");
 warrior.cooldowns.insert(1002);paladin.cooldowns.clear();
 check(!ShouldHoldForInterrupt(&wa)&&ShouldHoldForInterrupt(&pa),
  "when short skill becomes unavailable the ready reserve gets the sole hold");
 reset();team({&one,&four});nearby={&healer};healer.healing=true;healer.casts[0]=&early;
 check(!ShouldHoldForInterrupt(&ma)&&!ShouldHoldForInterrupt(&pa),
  "normal zero-GCD Counterspell coverage needs no owner's offensive GCD hold");
 reset();nearby={&healer};healer.healing=true;healer.casts[0]=&early;mage.clz=CLASS_WARLOCK;mage.pet=&pet;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;mage.gcd=true;
 check(!ShouldHoldForInterrupt(&ma),"pet Spell Lock never holds independent owner offensive GCD");
 healer.casts[0]=&current;check(Select(&ma).spell==1007,"owner GCD does not block pet's native interrupt");
 pet.gcd=true;check(!Select(&ma).spell,"pet's own actual GCD blocks Spell Lock");

 reset();nearby={&low};low.casts[0]=&early;early.remaining=10000;
 check(Reservation(&ma).spell==1001&&!Select(&ma).spell,"ordinary long cast is assigned from native cast start and fires late");
 ma.issued=true;check(Reservation(&ma).spell==1001&&!Select(&ma).spell,
  "an ordinary skill already issued this tick does not erase its concrete reservation");ma.issued=false;
 check(!AllowsSpellUse(&ma,1001,&low)&&!AllowsSpellUse(&ma,1001,&second),"assigned exact skill cannot be spent on any target before firing time");
 spells[1001].Category=77;spells[1001].CategoryRecoveryTime=24000;
 spells[1005].Category=77;spells[1005].CategoryRecoveryTime=1000;
 check(!AllowsSpellUse(&ma,1005,&second),"a different spell sharing actual caster's assigned category cannot consume its cooldown");
 int const beforeFiller=nativeReadyProbes;
 check(AllowsSpellUse(&ma,1004,&second),"independent ordinary skill remains usable during early reservation");
 check(nativeReadyProbes==beforeFiller,"independent filler performs zero additional native readiness probes");
 spells[1005].CategoryRecoveryTime=0;
 check(AllowsSpellUse(&ma,1005,&second),"category member that adds no shared cooldown does not consume the reserved category");
 spells[1005].CategoryRecoveryTime=1000;
 early.remaining=501;check(!Select(&ma).spell,"default firing waits beyond 500ms");
 early.remaining=500;
 check(Select(&ma).spell==1001&&AllowsSpellUse(&ma,1001,&low)
  &&!AllowsSpellUse(&ma,1001,&second)&&!AllowsSpellUse(&ma,1005,&low),
  "only exact assigned skill and exact current due target may spend assigned cooldown");
 early.remaining=901;sPlayerbotAIConfig.reactDelay=900;
 check(!Select(&ma).spell,"slow reaction margin has a strict upper boundary");early.remaining=900;
 check(Select(&ma).spell==1001,"slow reaction can fire before 500ms to leave one configured scheduling interval");
 early.remaining=2401;spells[1001].StartRecoveryCategory=133;spells[1001].StartRecoveryTime=1500;
 check(!ShouldHoldForInterrupt(&ma),"slow reaction GCD hold does not start before its exact combined window");early.remaining=2400;
 check(ShouldHoldForInterrupt(&ma),"slow reaction GCD hold expands with its firing margin");
 early.state=SPELL_STATE_CHANNELING;early.remaining=10000;
 check(Select(&ma).spell==1001&&AllowsSpellUse(&ma,1001,&low),"channels fire immediately independent of remaining duration");

 reset();nearby={&low};low.casts[0]=&early;early.remaining=8000;mage.casts[0]=&damageCast;
 check(Reservation(&ma).spell==1001&&!Select(&ma).spell&&mage.casts[0]==&damageCast,
  "early allocation may project pure damage occupancy for ordinary cast without canceling it");
 damageInfo.Effect[1]=SPELL_EFFECT_HEAL;check(!Reservation(&ma).spell,"healing occupancy cannot be projected as available capacity");damageInfo.Effect[1]=0;

 reset();nearby={&low};spells[1004].Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;spells[1004].EffectApplyAuraName[0]=0;
 ma.context.GetValue<uint32>("spell id","arcane torrent")->v=1004;spells[1004].EffectRadiusIndex[0]=1;
 mage.gcd=true;
 check(Reservation(&ma).spell==1004&&Select(&ma).spell==1001,
  "when assigned shorter GCD skill is not actually ready Select reallocates to ready independent zero-GCD skill");

 reset();nearby={&low};mage.clz=CLASS_WARLOCK;mage.pet=&pet;
 ma.context.GetValue<uint32>("spell id","spell lock")->v=1007;
 spells[1007].Category=spells[1004].Category=77;spells[1007].CategoryRecoveryTime=spells[1004].CategoryRecoveryTime=24000;
 low.casts[0]=&early;early.remaining=10000;
 check(Reservation(&ma).spell==1007&&AllowsSpellUse(&ma,1004,&second),
  "pet assigned category does not block owner spell with numerically identical category");
 pet.known.insert(1014);spells[1014]=spells[1007];spells[1014].Id=1014;
 check(!AllowsSpellUse(&ma,1014,&second),"pet's own shared category is reserved independently of owner");

 reset();team({&four});nearby={&low};low.casts[0]=&early;early.remaining=10000;
 ai::spread::rules.push_back({1,uint32(low.entry),cast.Id,300});
 check(Reservation(&pa).spell==1009&&!Select(&pa).spell,
  "Boss cast receives assignment at cast start while its special timing still delays actual emission");
 check(!Ready(&paladin,&low,1009,true)&&!IsPlanningProbe(&paladin,&spells[1009],&low),
  "Boss timing is not bypassed by actual readiness or leaked planning scope");
 early.remaining=500;second.entry=2;nearby.push_back(&second);
 check(Reservation(&pa).target==&low&&!Select(&pa).spell,
  "before Boss timing opens its assigned skill cannot be reallocated to a lower priority due cast");
 nearby={&low};early.remaining=10000;
 {
  ai::interrupts::PlanningProbeScope scope(&paladin,&spells[1009],&low,true);
  check(IsPlanningProbe(&paladin,&spells[1009],&low),"Boss planning context permits only exact current triple");
  check(!Ready(&paladin,&low,1009,true),"nested actual native readiness suspends outer Boss planning exception");
  check(IsPlanningProbe(&paladin,&spells[1009],&low),"nested actual check restores outer planning scope");
 }
 early.remaining=301;check(!Select(&pa).spell,"Boss earliest fire rule stays stricter than ordinary scheduling margin");
 early.remaining=300;check(Select(&pa).spell==1009,"Boss fires only once its own special timing opens");
 int const loggedBefore=sLog.assignments;
 (void)Reservation(&pa);(void)Reservation(&pa);
 check(sLog.assignments==loggedBefore,"repeated same assignment probes do not spam changes");
 early.remaining=250;(void)Reservation(&pa);check(sLog.assignments==loggedBefore,"decreasing cast timer is not logged per frame");
 early.remaining=2000;(void)Reservation(&pa);check(sLog.assignments==loggedBefore+1,"new native cast with increased timer emits one assignment observation");
 cast.Id=9001;(void)Reservation(&pa);check(sLog.assignments==loggedBefore+2,"a changed native enemy spell emits one assignment observation");
 low.casts[0]=nullptr;(void)Reservation(&pa);(void)Reservation(&pa);
 check(sLog.assignments==loggedBefore+3&&AllowsSpellUse(&pa,1009,&second),"canceled native cast logs one release and immediately frees assigned cooldown");
 reset();nearby={&low};mage.clz=CLASS_PRIEST;mage.known={1013};spells[1013]=spells[1001];spells[1013].Id=1013;
 spells[1013].Effect[0]=SPELL_EFFECT_APPLY_AURA;spells[1013].EffectApplyAuraName[0]=SPELL_AURA_MOD_SILENCE;
 ma.context.GetValue<uint32>("spell id","silence")->v=1013;
 check(Select(&ma).spell==1013,"priest silence is selected by the same native team interrupt planner");
 reset();nearby={&low};mage.known={1014};spells[1014]=spells[1004];spells[1014].Id=1014;
 spells[1014].EffectRadiusIndex[0]=1;
 ma.context.GetValue<uint32>("spell id","war stomp")->v=1014;
 check(Select(&ma).spell==1014,"war stomp uses the same team planner instead of a racial Strategy decision");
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
