#!/usr/bin/env python3
"""Exercise ignore utility/control selection and final admission with real policy bodies.

Run under WSL Ubuntu-20.04. The fixture extracts production functions and native
spell enums; unrelated encounter rules and engine state are explicit test facts.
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
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--admission-source', type=Path, help='TargetCastAdmission override for negative controls')
    parser.add_argument('--party-source', type=Path, help='PartyControl override for negative controls')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='ignore-utility-mask-'))
    out.mkdir(parents=True, exist_ok=True)
    manifest = []

    def read(path):
        override = {'playerbot/TargetCastAdmission.h': args.admission_source,
                    'playerbot/PartyControl.h': args.party_source}.get(path)
        return (override or root / path).read_text(encoding='utf-8-sig')

    def take(path, marker):
        source = block(read(path), marker)
        manifest.append({'file': path, 'symbol': marker,
                         'sha256': hashlib.sha256(source.encode()).hexdigest()})
        return source

    core = '../../game/'
    enums = '\n'.join(take(path, marker) + ';' for path, marker in [
        (core + 'Spells/SpellEffectDefines.h', 'enum SpellEffects'),
        (core + 'Spells/SpellAuraDefines.h', 'enum AuraType'),
        (core + 'Spells/SpellTargetDefines.h', 'enum SpellTarget\n'),
        (core + 'Globals/SharedDefines.h', 'enum DispelType'),
        (core + 'Globals/SharedDefines.h', 'enum Mechanics'),
        (core + 'Globals/SharedDefines.h', 'enum Classes'),
        (core + 'Spells/SpellDefines.h', 'enum SpellAuraInterruptFlags')])
    policy = read('playerbot/TargetRulePolicy.h')
    manifest.append({'file': 'playerbot/TargetRulePolicy.h', 'symbol': 'whole included header',
                     'sha256': hashlib.sha256(policy.encode()).hexdigest()})

    fixture = r'''
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <strings.h>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;
/* NATIVE_ENUMS */
constexpr int MAX_EFFECT_INDEX=3,EFFECT_MASK_ALL=7,TYPEID_UNIT=3,TYPEID_PLAYER=4;
constexpr int NPC_AKILZON=23574,NPC_JANALAI=23578;
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum {SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3};
using SpellEffectIndex=int;
struct Unit;struct Player;struct PlayerbotAI;
struct SpellEntry {uint32 Id=1,Dispel=DISPEL_MAGIC,Mechanic=0,AuraInterruptFlags=0;
 uint32 Effect[3]{},EffectMechanic[3]{},EffectApplyAuraName[3]{},EffectChainTarget[3]{},EffectImplicitTargetA[3]{};
 char const* SpellName[1]{};bool positive=false,positiveAura=false,area=false,requireTarget=true;};
using ObjectGuid = uint32;
struct Aura {ObjectGuid GetCasterGuid() const {return 0;}SpellEntry const* info;int effect=0,duration=10000;
 SpellEntry const* GetSpellProto()const{return info;}int GetEffIndex()const{return effect;}
 int GetAuraDuration()const{return duration;}};
struct Spell {SpellEntry const* m_spellInfo;uint32 remaining=300;int state=SPELL_STATE_CASTING;
 uint32 GetCastedTime(){return remaining;}int getState(){return state;}};
struct Unit {unsigned ignore=0;int rank=4;bool marked=false,friendly=false,alive=true,inWorld=true,casting=true,interruptible=true,engaged=true,breakable=false;
 uint32 map=1,entry=1,backlash=0;Player* owner=nullptr;Spell* casts[2]{};
 using AuraList=std::vector<Aura const*>;std::map<int,AuraList> auras;
 virtual ~Unit()=default;Player const* GetControllingPlayer(){return owner;}
 bool IsFriend(Unit* u){return u==this||u->friendly;}bool IsAlive(){return alive;}bool IsInWorld(){return inWorld;}
 bool IsInCombat(){return engaged;}bool IsInterruptible(){return interruptible;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){return casting;}
 bool IsPlayer(){return GetTypeId()==TYPEID_PLAYER;}bool HasAura(uint32){return false;}
 bool HasBreakableByDamageCrowdControlAura(){return breakable;}
 struct Map {bool IsRegularDifficulty(){return true;}};Map* GetMap(){static Map m;return &m;}
 uint32 GetMapId(){return map;}uint32 GetEntry(){return entry;}virtual int GetTypeId(){return TYPEID_UNIT;}
 uint32 GetInstanceId(){return 1;}uint32 GetGUIDLow(){return 1;}
 Spell* GetCurrentSpell(CurrentSpellTypes type){return casts[type];}
 struct Combat {bool IsInEvadeMode(){return false;}};Combat GetCombatManager(){return {};}
 AuraList const& GetAurasByType(AuraType type){return auras[type];}
 std::map<uint32,Aura const*> GetSpellAuraHolderMap(){return {};}
};
struct Player:Unit {PlayerbotAI* ai=nullptr;Unit* pet=nullptr;bool tank=false;int cls=CLASS_PALADIN;
 Player(){owner=this;}PlayerbotAI* GetPlayerbotAI(){return ai;}int getClass(){return cls;}
 Unit* GetPet(){return pet;}
 int GetTypeId() override{return TYPEID_PLAYER;}};
struct Creature:Unit {Unit* GetVictim(){return nullptr;}};
template<class T>struct Value {T value{};T Get(){return value;}};
struct Context {Value<uint32> spell;template<class T>Value<T>* GetValue(std::string,std::string){return reinterpret_cast<Value<T>*>(&spell);}};
struct PlayerbotAI {Player* bot;Context context;PlayerbotAI(Player* p):bot(p){p->ai=this;}
 static bool IsTank(Player* p){return p->tank;}Context* GetAiObjectContext(){return &context;}
 bool IsMelee(Player*){return false;}
 bool IsSafe(Unit*){return true;}bool IsInterruptableSpellCasting(Unit*,uint32,uint8){return true;}
 bool HasAuraToDispel(Unit*,uint32);bool canDispel(SpellEntry const*,uint32);};
struct PullStrategy {static PullStrategy* current;Unit* target=nullptr;bool manual=false,pending=true,started=false;
 static PullStrategy* Get(PlayerbotAI*){return current;}Unit* GetTarget(){return target;}
 bool IsManualPullTarget(Unit* u){return manual&&target==u;}char const* GetManualPullFailure(){return nullptr;}
 bool IsPullPendingToStart(){return pending;}bool HasPullStarted(){return started;}
 std::string GetSpellName(){return "opener";}};
PullStrategy* PullStrategy::current=nullptr;
struct PossibleAttackTargetsValue {
 inline static bool allowControl=true;
 inline static unsigned priorityReads=0;
 static int PriorityRankOf(Unit* u){++priorityReads;return u->rank;}
 static bool IsCcMarked(Unit* u,Player*){return u->marked;}
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return ai::targetpolicy::IgnoreMode(u->ignore);}
 static bool AllowsTarget(Unit*,Player*){return true;}static bool ProtectBreakableCC(Unit*,Player*){return false;}
 static bool AllowsDamageTarget(Unit*,Player*){return true;}
 static bool ProtectStar(Unit*,Player*){return false;}static bool CanStartCrowdControl(Unit*,Player*,Unit*){return allowControl;}};
struct AttackAction {static bool IsDamageArea(SpellEntry const* s){return s->area;}
 static bool IsEliteThreatTarget(Unit*){return false;}static bool UsesRankedTankCeiling(Unit*,Player*){return false;}
 static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit*,SpellEntry const*){return false;}};
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
struct WorldTimer {static uint32 getMSTime(){return 1;}};
struct Log {template<class...T>void outError(char const*,T...){}template<class...T>void outString(char const*,T...){}}sLog;
bool IsAutoRepeatRangedSpell(SpellEntry const*){return false;}bool IsChanneledSpell(SpellEntry const*){return false;}
int GetSpellCastTime(SpellEntry const*,Player*){return 0;}
bool IsSpellEffectDamage(SpellEntry const& s,int i){return s.Effect[i]==SPELL_EFFECT_SCHOOL_DAMAGE;}
bool IsPositiveEffect(SpellEntry const* s,int,Unit*,Unit*){return s->positive;}
bool IsSpellRequireTarget(SpellEntry const* s){return s->requireTarget;}
bool IsPositiveSpell(SpellEntry const* s,Player*,Unit*){return s->positive;}
struct Item {};
std::map<uint32,bool> positiveSpells;
bool IsPositiveSpell(uint32 id){return positiveSpells.at(id);}bool IsPositiveAuraEffect(SpellEntry const* s,int){return s->positiveAura;}
int strcmpi(char const* a,char const* b){return strcasecmp(a,b);}
uint32 GetDispellMask(DispelType type){return 1U<<unsigned(type);}
uint32 BotDispelBacklashMask(Unit* u){return u->backlash;}
struct Facade {bool IsFriendlyTo(Player* p,Unit* u){return p->IsFriend(u);}
 bool IsHostileTo(Unit* u,Player* p){return !p->IsFriend(u);}}sServerFacade;
struct Config {uint32 dispelAuraDuration=0;}sPlayerbotAIConfig;
namespace ai {
namespace combatcooldowns {bool AllowCast(Player*,SpellEntry const*,bool,Unit*){return true;}}
using ::PossibleAttackTargetsValue;
namespace dpsfsm {bool CanExecutePreparedPull(PlayerbotAI*,Unit*){return true;}bool WaitingForPreparation(PlayerbotAI*,Unit*){return false;}}
namespace partycontrol {constexpr int StopsCast=1;bool Pending(Player*,Unit*,Unit*,int){return false;}
 bool PendingLongControl(Player*,Unit*,Unit*){return false;}
 int Effects(SpellEntry const*,uint8){return 0;}}
namespace interrupts {bool IsInterruptSpell(Player*,uint32){return false;}}
namespace partypos {bool EngagedByParty(Player*,Unit*){return true;}}
namespace kaelthas {bool AllowsTarget(Player*,Unit*){return true;}bool MayFocusPhoenix(Player*,Unit*){return true;}}
namespace delrissa {bool assigned=false;bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return assigned;}
 bool Reserved(Player*,Unit*){return false;}bool AllowsDamage(Player*,Unit*){return true;}}
namespace malacrass {bool assigned=false;bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return assigned;}
 bool Reserved(Player*,Unit*){return false;}bool AllowsDamage(Player*,Unit*){return true;}}
namespace targetadmission {
 bool RefreshesAssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}
 bool CanPrecastBanish(Player*,Unit*,SpellEntry const*,Unit*){return false;}}
namespace nalorakk {bool DeferPickup(Player*,Unit*){return false;}Creature* ActiveBoss(Player*){return nullptr;}
 bool AllowsDamage(Player*,Unit*){return true;}}
namespace vexallus {bool AllowsHealing(Player*,Unit*){return true;}bool AllowsTarget(Unit*,Player*){return true;}
 bool EnergyThreatIrrelevant(Unit*){return false;}Creature* OverloadBoss(Player*){return nullptr;}}
namespace akilzon {constexpr uint32 Eagle=24858,SeedExplosion=27285;bool OpeningHeld(Player*,Unit*){return false;}
 Player* MainTank(Player*){return nullptr;}bool GauntletDamageHeld(Player*,Unit*){return false;}}
namespace janalai {bool AllowsTarget(Player*,Unit*){return true;}bool IsHatcher(Unit*){return false;}
 bool AllowsFriendlyDispel(Player*,SpellEntry const*,Unit*){return true;}
 bool ActiveInstance(Player*){return false;}struct Tanks{Player* main=nullptr;};Tanks AssignTanks(Player*){return {};}}
namespace kargath {bool AllowsTarget(Player*,Unit*){return true;}}
namespace bosshealing {bool Allows(Player*,Unit*,Unit*,SpellEntry const*,uint8){return true;}}
// The fixture has no NPC-specific friendly dispel exclusion auras.
namespace dispelpolicy {bool Ignored(SpellEntry const*, ObjectGuid){return false;}bool AllowsCast(Player*,SpellEntry const*,Unit*){return true;}
 bool AllowsMask(Player*,Unit*,uint32){return true;}}
namespace wizardofoz {bool assigned=false;bool AssignedFear(Player*,Unit*,SpellEntry const*,Unit*){return assigned;}bool ReservedLion(Player*,Unit*){return false;}}
namespace operalovers {bool AllowsDamage(Player*,Unit*){return true;}}
namespace creaturecombat {struct Rule{bool Enabled(){return false;}};Rule GetThreatRule(uint32,uint32){return {};}}
namespace spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit*){return true;}}
namespace bossburst {bool LongBurstAllowed(Player*,SpellEntry const*,bool){return true;}
 bool OffensiveSpell(SpellEntry const*,bool){return false;}
 int ForEncounter(Player*){return 0;}bool Allows(int,bool){return true;}}
namespace spread {struct Rule{uint32 mapId,entry,spell,remainingMs;};std::vector<Rule> timing;
 Rule const* InterruptTimingRules(size_t& count){count=timing.size();return timing.data();}}
namespace maulgarcontrol {bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}}
namespace maulgaropening {bool reserved=false;bool Reserved(Player*,Unit*,SpellEntry const*,Unit*){return reserved;}
 bool Salvation(SpellEntry const*){return false;}bool AllowsSpell(Player*,Unit*,SpellEntry const*,Unit*){return true;}
 bool AllowsAttack(Player*,Unit*,Unit*){return true;}}
namespace encountergroup {bool IsAssignedTank(Player*,Unit*){return false;}bool Active(Player*){return false;}bool PlannedTank(Player*,Player*){return false;}
 bool HasAssignedOwner(Player*,Unit*){return false;}Player* Owner(Player*,Unit*){return nullptr;}
 bool AllowsHealing(Player*,Unit*){return true;}bool AllowsTarget(Player*,Unit*){return true;}}
namespace maulgartarget {bool Allows(uint32,uint32,bool,bool){return true;}}
namespace nightbane {bool AllowsSpell(Player*,SpellEntry const*){return true;}bool AllowsTarget(Player*,Unit*){return true;}}
namespace pullback {bool HoldDps(Player*,Unit*){return false;}}
namespace chaincc {bool Allows(Unit*,SpellEntry const*,Unit*){return true;}}
namespace gruul {bool AllowsTaunt(Player*,Unit*){return true;}bool ThreatHold(Player*,Unit*,bool&){return false;}}
namespace zuljin {bool AllowsEagleSpell(Player*,SpellEntry const*){return true;}}
}
using namespace ai;
int checks=0,failures=0;
void check(bool okay,char const* name){++checks;if(!okay){++failures;std::cerr<<"FAIL "<<name<<'\n';}}
'''.replace('/* NATIVE_ENUMS */', enums)
    vexallus_map = '\n'.join(line for line in read('playerbot/encounters/vexallus/vexallus.h').splitlines()
                            if 'constexpr uint32 MapId =' in line)
    manifest.append({'file': 'playerbot/encounters/vexallus/vexallus.h', 'symbol': 'MapId',
                     'sha256': hashlib.sha256(vexallus_map.encode()).hexdigest()})
    parts = [fixture, 'namespace ai::vexallus {' + vexallus_map + '}',
             'template<class T>\n' + take(core + 'Globals/FlagConvertibleEnum.h',
        'constexpr uint32 const convertEnumToFlag(T item)')]
    parts += [take(core + 'Spells/SpellMgr.h', marker) for marker in [
        'inline uint32 GetSpellMechanicMask(', 'inline bool IsAuraApplyEffect(']]
    parts += ['namespace ai::partycontrol {']
    parts += [take('playerbot/PartyControl.h', marker) for marker in [
        '    inline bool IsBreakableIncapacitation(', '    inline bool IsLongControl(',
        '    inline bool IsLongControlEffect(']]
    parts += ['}', 'namespace encountertactics {']
    parts += [take('playerbot/EncounterTactics.h', marker) for marker in [
        '    inline bool InterruptWindowOpen(', '    inline bool InterruptAllowed(']]
    parts += ['}', 'namespace ai::interrupts {']
    parts += [take('playerbot/strategy/values/TargetValue.cpp', '    struct PlanningProbe') + ';',
              'static thread_local PlanningProbe planningProbe;',
              take('playerbot/strategy/values/TargetValue.cpp', '    bool IsPlanningProbe('),
              take('playerbot/strategy/values/TargetValue.cpp', '    class PlanningProbeScope') + ';', '}']
    parts += ['namespace ai::targetadmission {']
    parts += [take('playerbot/TargetCastAdmission.h', marker) for marker in [
        '    inline Player* Controller(', '    inline bool AllowsMaulgarTarget(',
        '    inline bool AllowsAttack(', '    inline bool AssignedControl(', '    inline bool IsReservedOpening(',
        '    inline bool IsManualOpening(', '    inline bool AllowsVexallusSpell(',
        '    inline bool AllowsUtility(', '    inline bool AllowsPriorityControl(', '    inline bool AllowsDispelTarget(',
        '    inline bool AllowsAoePrimary(', '    inline bool IsEmergencyFear(', '    inline bool Allows(']]
    parts += ['}', 'namespace ai::bossburst {',
              take('playerbot/BossBurstControl.h', '    inline bool AllowCast('), '}',
              take('playerbot/strategy/values/TargetValue.cpp', '    static bool IsEnemyCastingCandidate('),
              take('playerbot/PlayerbotAI.cpp', 'bool PlayerbotAI::HasAuraToDispel('),
              take('playerbot/PlayerbotAI.cpp', 'bool PlayerbotAI::canDispel(')]
    parts += [r'''
int main(){
 Player bot;PlayerbotAI ai(&bot);Unit target,friendUnit,pet;friendUnit.friendly=true;pet.owner=&bot;
 SpellEntry enemyCast;enemyCast.Id=900;Spell active{&enemyCast};target.casts[0]=&active;
 SpellEntry damage,dispel,steal,kick,heal;damage.Id=10;damage.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
 dispel.Id=11;dispel.Effect[0]=SPELL_EFFECT_DISPEL;steal.Id=12;steal.Effect[0]=SPELL_EFFECT_STEAL_BENEFICIAL_BUFF;
 kick.Id=13;kick.Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;heal.Id=14;heal.Effect[0]=SPELL_EFFECT_HEAL;heal.positive=true;
 auto admit=[&](SpellEntry const& s,Unit* u=nullptr,uint8 mask=7,bool direct=true,Unit* caster=nullptr,Unit* primary=nullptr){
  return targetadmission::Allows(caster?caster:&bot,&s,u?u:&target,mask,direct,primary);};
 auto candidate=[&](){return IsEnemyCastingCandidate(&ai,&bot,&target,true,0);};
 auto mode=[&](unsigned value){target.ignore=value;friendUnit.ignore=value;};
 check(admit(damage)&&admit(dispel)&&admit(steal)&&admit(kick)&&candidate(),"unconfigured enemy utility and damage admitted");
 mode(32);check(admit(damage)&&admit(dispel)&&admit(steal),"interrupt flag preserves ordinary damage and enemy dispel/steal");
 check(!admit(kick)&&!candidate()&&!encountertactics::InterruptAllowed(&target),"interrupt rejected in selection and final admission");
 check(IsEnemyCastingCandidate(&ai,&bot,&target,false,0),"non-interrupt observation still sees ignored caster");
 check(!IsEnemyCastingCandidate(&ai,&bot,&target,true,enemyCast.Id),"matching spell filter cannot restore interrupt candidate");
 mode(64);check(admit(damage)&&admit(kick)&&candidate(),"decur flag preserves damage and interrupt selection");
 check(!admit(dispel)&&!admit(steal),"decur rejects enemy dispel and beneficial-buff theft");
 mode(96);check(admit(damage)&&!admit(dispel)&&!admit(steal)&&!admit(kick),"combined flags apply independently");
 check(admit(heal,&friendUnit)&&admit(dispel,&friendUnit),"friendly healing and dispel unaffected by combined flags");
 for(uint32 aura:{SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_CONFUSE}){
  SpellEntry control;control.Effect[0]=SPELL_EFFECT_APPLY_AURA;control.EffectApplyAuraName[0]=aura;
  mode(0);target.casting=true;check(admit(control),"unconfigured cast-stopping aura admitted");
  mode(32);check(!admit(control),"interrupt flag rejects silence or cast-stopping control");
  target.casting=false;target.casts[0]=nullptr;
  bool const silence=aura==SPELL_AURA_MOD_SILENCE||aura==SPELL_AURA_MOD_PACIFY_SILENCE;
  check(targetadmission::AllowsUtility(&bot,&control,&target,7)==!silence,"silence always denied; idle stun/fear/confuse retain control use");
  if(!silence)check(admit(control),"idle stun/fear/confuse survive complete final admission");
  target.casting=true;target.casts[0]=&active;
 }
 SpellEntry root;root.Effect[0]=SPELL_EFFECT_APPLY_AURA;root.EffectApplyAuraName[0]=SPELL_AURA_MOD_ROOT;
 check(admit(root),"ordinary root does not count as interrupt");
 // For each native effect slot, exclude/include only the restricted effect.
 for(uint32 effect:{SPELL_EFFECT_DISPEL,SPELL_EFFECT_STEAL_BENEFICIAL_BUFF,SPELL_EFFECT_INTERRUPT_CAST})
  for(int slot=0;slot<MAX_EFFECT_INDEX;++slot){
   SpellEntry mixed=damage;for(auto& e:mixed.Effect)e=SPELL_EFFECT_SCHOOL_DAMAGE;mixed.Effect[slot]=effect;
   mode(effect==SPELL_EFFECT_INTERRUPT_CAST?32:64);
   check(admit(mixed,&target,0),"empty effect mask applies no forbidden utility");
   check(!admit(mixed,&target,uint8(1<<slot)),"selected forbidden effect slot vetoes final admission");
   check(admit(mixed,&target,uint8(7&~(1<<slot))),"damage-only effect mask remains admitted");
   check(!admit(mixed,&target,7),"mixed damage utility full mask vetoed");
  }
 for(uint32 aura:{SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_CONFUSE})
  for(int slot=0;slot<MAX_EFFECT_INDEX;++slot){
   SpellEntry mixed;for(auto& e:mixed.Effect)e=SPELL_EFFECT_SCHOOL_DAMAGE;
   mixed.Effect[slot]=SPELL_EFFECT_APPLY_AURA;mixed.EffectApplyAuraName[slot]=aura;mode(32);
   check(!admit(mixed,&target,uint8(1<<slot)),"selected cast-stopping aura slot vetoes final admission");
   check(admit(mixed,&target,uint8(7&~(1<<slot))),"masked-out cast-stopping aura does not veto damage effects");
   check(!admit(mixed,&target,7),"mixed damage/control full mask vetoed");
  }
 SpellEntry mixed; mixed.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;mixed.Effect[1]=SPELL_EFFECT_INTERRUPT_CAST;mixed.Effect[2]=SPELL_EFFECT_DISPEL;
 mode(32);check(!admit(mixed,&target,2)&&admit(mixed,&target,4),"interrupt bit does not disable decur-only effect slice");
 mode(64);check(admit(mixed,&target,2)&&!admit(mixed,&target,4),"decur bit does not disable interrupt-only effect slice");
 mode(96);check(admit(mixed,&target,1)&&!admit(mixed,&target,2)&&!admit(mixed,&target,4),"combined flags preserve effect-mask isolation");
 for(unsigned bit:{1U,2U,4U,8U,16U}){
  auto const value=targetpolicy::IgnoreMode(bit|96);
  check(targetpolicy::IgnoresInterrupt(value)&&targetpolicy::IgnoresDecur(value),"new flags survive each existing combined bit");
  check(targetpolicy::Allows(value,true)==targetpolicy::Allows(targetpolicy::IgnoreMode(bit),true)
   &&targetpolicy::Allows(value,false)==targetpolicy::Allows(targetpolicy::IgnoreMode(bit),false),"utility flags preserve tank/dps bit semantics");
 }
 // CC is independent of damage, slows, silence/interrupt and the old utility bits.
 {
  unsigned const cc=unsigned(targetpolicy::IgnoreMode::Control);
  check(cc==256,"control bit has verified ninth-bit identity");
  uint32 const hardAuras[]={SPELL_AURA_MOD_CONFUSE,
   SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_CHARM,SPELL_AURA_MOD_POSSESS};
  uint32 const auraEffects[]={SPELL_EFFECT_APPLY_AURA,SPELL_EFFECT_PERSISTENT_AREA_AURA,
   SPELL_EFFECT_APPLY_AREA_AURA_PARTY,SPELL_EFFECT_APPLY_AREA_AURA_PET,
   SPELL_EFFECT_APPLY_AREA_AURA_FRIEND,SPELL_EFFECT_APPLY_AREA_AURA_ENEMY,SPELL_EFFECT_APPLY_AREA_AURA_OWNER};
  check(!partycontrol::IsLongControlEffect(nullptr,0),"null prototype never fabricates control");
  for(uint32 aura:hardAuras)for(uint32 effect:auraEffects)for(int slot=0;slot<MAX_EFFECT_INDEX;++slot){
   SpellEntry control;for(auto& e:control.Effect)e=SPELL_EFFECT_SCHOOL_DAMAGE;
   control.Effect[slot]=effect;control.EffectApplyAuraName[slot]=aura;
   mode(0);check(admit(control),"unmarked native long-control effect stays available");
   mode(cc);check(partycontrol::IsLongControlEffect(&control,slot),"all native aura-apply kinds classify long control");
   for(uint8 mask=0;mask<=7;++mask)
    check(admit(control,&target,mask)==!(mask&(1<<slot)),"cc restriction follows only the actually resolved effect mask");
   check(admit(control,&friendUnit),"friendly rescue/control is not blocked by hostile cc policy");
   check(!admit(control,&target,7,true,&pet)&&!admit(control,&target,7,false,&pet,&friendUnit),"pet primary and native secondary obey cc policy");
   control.Effect[slot]=SPELL_EFFECT_SCHOOL_DAMAGE;
   check(!partycontrol::IsLongControlEffect(&control,slot)&&admit(control),"stale aura name on a damage effect cannot ban damage");
  }
  for(uint32 mechanic:{MECHANIC_POLYMORPH,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,MECHANIC_BANISH,MECHANIC_SHACKLE}){
   for(int slot=0;slot<MAX_EFFECT_INDEX;++slot){
    SpellEntry control;control.Effect[slot]=SPELL_EFFECT_APPLY_AURA;control.Mechanic=mechanic;
    mode(cc);check(partycontrol::IsLongControlEffect(&control,slot)&&!admit(control,&target,uint8(1<<slot)),"native main long-control mechanic rejects aura application");
    control.Mechanic=0;control.EffectMechanic[slot]=mechanic;
    check(partycontrol::IsLongControlEffect(&control,slot)&&!admit(control,&target,uint8(1<<slot)),"native effect long-control mechanic rejects its own effect");
    int const other=(slot+1)%MAX_EFFECT_INDEX;
    control.Effect[other]=SPELL_EFFECT_APPLY_AURA;control.EffectApplyAuraName[other]=SPELL_AURA_MOD_DECREASE_SPEED;
    check(!partycontrol::IsLongControlEffect(&control,other)&&admit(control,&target,uint8(1<<other)),"unselected other-slot mechanic cannot turn a slow into control");
    control.Effect[slot]=SPELL_EFFECT_SCHOOL_DAMAGE;
    check(!partycontrol::IsLongControlEffect(&control,slot)&&admit(control,&target,uint8(1<<slot)),"mechanic metadata on non-aura damage does not manufacture cc");
   }
  }
  mode(cc);
  for(uint32 aura:{SPELL_AURA_MOD_DECREASE_SPEED,SPELL_AURA_PERIODIC_DAMAGE,SPELL_AURA_MOD_TAUNT,
   SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_ROOT,SPELL_AURA_MOD_STUN}){
   SpellEntry allowed;allowed.Effect[0]=SPELL_EFFECT_APPLY_AURA;allowed.EffectApplyAuraName[0]=aura;
   check(!partycontrol::IsLongControlEffect(&allowed,0)&&admit(allowed),"cc alone permits slows, periodic damage, taunt, pure silence, ordinary roots and stuns");
  }
  SpellEntry blizzard=damage;blizzard.area=true;blizzard.Effect[1]=SPELL_EFFECT_APPLY_AURA;
  blizzard.EffectApplyAuraName[1]=SPELL_AURA_MOD_DECREASE_SPEED;blizzard.EffectMechanic[1]=MECHANIC_SNARE;
  check(admit(blizzard)&&admit(blizzard,&target,7,false,&bot,&friendUnit),"Blizzard-shaped damage and ordinary slow preserve primary and collateral damage");
  SpellEntry taunt;taunt.Effect[0]=SPELL_EFFECT_ATTACK_ME;
  check(admit(damage)&&admit(kick)&&admit(dispel)&&admit(steal)&&admit(taunt),"cc alone preserves damage, pure interrupt, dispel, steal and taunt");
  check(targetadmission::AllowsAttack(&bot,&target)&&targetadmission::AllowsAttack(&pet,&target),"cc alone preserves native player and pet swings");
  mode(320);check(admit(damage)&&admit(kick)&&admit(root)&&!admit(dispel)&&!admit(steal),"320 composes decur64 and cc256 without blocking damage or pure interrupt");
  mode(288);check(admit(damage)&&admit(dispel)&&admit(root)&&!admit(kick),"interrupt32 and cc256 retain independent effects");
  mode(cc);check(targetpolicy::Allows(targetpolicy::IgnoreMode(cc),true)&&targetpolicy::Allows(targetpolicy::IgnoreMode(cc),false),"control flag leaves tank/DPS damage bits unchanged");
 }
 // Actual selection body examines real aura entries and the real canDispel helper.
 SpellEntry buff,debuff;buff.Id=100;debuff.Id=101;buff.Dispel=debuff.Dispel=DISPEL_MAGIC;
 positiveSpells={{100,true},{101,false}};Aura beneficial{&buff},harmful{&debuff};
 target.auras[SPELL_AURA_MOD_STAT]={&beneficial};friendUnit.auras[SPELL_AURA_MOD_STAT]={&harmful};
 mode(0);check(ai.HasAuraToDispel(&target,DISPEL_MAGIC),"enemy beneficial aura selected without ignore");
 mode(32);check(ai.HasAuraToDispel(&target,DISPEL_MAGIC),"interrupt-only flag preserves enemy dispel selection");
 mode(64);check(!ai.HasAuraToDispel(&target,DISPEL_MAGIC),"decur removes enemy aura from selection");
 mode(96);check(!ai.HasAuraToDispel(&target,DISPEL_MAGIC)&&ai.HasAuraToDispel(&friendUnit,DISPEL_MAGIC),"combined flag blocks enemy selection and preserves friendly cleanse");
 friendUnit.backlash=GetDispellMask(DISPEL_MAGIC);check(!ai.HasAuraToDispel(&friendUnit,DISPEL_MAGIC),"friendly backlash protection remains authoritative");friendUnit.backlash=0;
 check(!ai.HasAuraToDispel(&friendUnit,DISPEL_CURSE),"dispel-type mismatch remains authoritative");
 // Exercise real manual-opener recognition and reservation before probing bypasses.
 PullStrategy pull;PullStrategy::current=&pull;pull.target=&target;pull.manual=true;bot.tank=true;
 for(SpellEntry* s:{&kick,&dispel,&steal}){
  mode(0);ai.context.spell.value=s->Id;
  check(targetadmission::IsManualOpening(&bot,&bot,s,&target)&&targetadmission::IsReservedOpening(&bot,&bot,s,&target),"exact manual opener genuinely eligible for early return");
  check(admit(*s),"unconfigured exact manual opener admitted");
  mode(s==&kick?32:64);check(!admit(*s),"manual direct opener cannot bypass utility ignore");
  SpellEntry chain=*s;chain.EffectChainTarget[0]=3;chain.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;
  check(!admit(chain,&target,7,false,&bot,&target),"manual native chain secondary cannot bypass utility ignore");
  check(!admit(*s,&target,7,true,&pet),"pet spell cannot bypass owner-controlled target utility ignore");
  check(!admit(*s,&target,7,false,&pet,&target),"pet secondary target cannot bypass utility ignore");
  mode(0);check(admit(*s,&target,7,true,&pet),"unconfigured pet utility remains admitted");
 }
 PullStrategy::current=nullptr;bot.tank=false;
 // Every real opener/assignment shortcut follows utility admission, including
 // secondary targets resolved independently by the native area-spell engine.
 {
  SpellEntry stun,polymorph;stun.Effect[0]=SPELL_EFFECT_APPLY_AURA;stun.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
  polymorph.Effect[0]=SPELL_EFFECT_APPLY_AURA;polymorph.Mechanic=MECHANIC_POLYMORPH;
  PullStrategy::current=&pull;pull.target=&target;pull.manual=true;bot.tank=true;
  for(SpellEntry* s:{&root,&stun,&polymorph}){
   ai.context.spell.value=s->Id;mode(0);
   check(targetadmission::IsManualOpening(&bot,&bot,s,&target)&&targetadmission::IsReservedOpening(&bot,&bot,s,&target)&&admit(*s),"hard-control manual opener is genuinely authorized before applying cc flag");
   mode(256);check(admit(*s)==(s!=&polymorph),"manual opener permits roots and ordinary stuns and rejects Polymorph");
   SpellEntry chain=*s;chain.EffectChainTarget[0]=3;chain.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;
   check(admit(chain,&target,7,false,&bot,&target)==(s!=&polymorph),"manual chain secondary follows the same long-control restriction");
  }
  PullStrategy::current=nullptr;bot.tank=false;
  PossibleAttackTargetsValue::allowControl=false;
  mode(0);check(!admit(polymorph),"unassigned long control fixture actually requires control authorization");
  for(bool* assigned:{&ai::delrissa::assigned,&ai::malacrass::assigned,&ai::wizardofoz::assigned}){
   *assigned=true;mode(0);check(admit(polymorph),"real assigned-control branch grants otherwise denied long control");
   mode(256);check(!admit(polymorph)&&!admit(polymorph,&target,7,false,&bot,&friendUnit),"assigned control cannot bypass cc for direct or secondary target");
   check(!admit(polymorph,&target,7,true,&pet),"assigned pet control cannot bypass cc");*assigned=false;
  }
  PossibleAttackTargetsValue::allowControl=true;
  maulgaropening::reserved=true;mode(0);check(admit(root),"reserved encounter opener genuinely passes before flag");
  mode(256);check(admit(root)&&admit(root,&target,7,false,&bot,&friendUnit),"reserved encounter root remains available");maulgaropening::reserved=false;
  mode(0);SpellEntry rescue=polymorph;rescue.Id=6789;rescue.Mechanic=0;rescue.EffectApplyAuraName[0]=SPELL_AURA_MOD_FEAR;
  check(admit(rescue),"engaged enemy rescue fear is admitted without cc");
  mode(256);check(!admit(rescue),"enemy rescue fear remains a forbidden control effect under cc");
  check(admit(rescue,&friendUnit),"friendly rescue retains native admission");
 }
 // A real planning scope permits boss timing, but must never permit ignore.
 ai::spread::timing.push_back({1,1,enemyCast.Id,100});active.remaining=300;
 mode(0);check(!admit(kick),"boss timing closes ordinary final emission");
 {
  interrupts::PlanningProbeScope probe(&bot,&kick,&target,true);
  check(interrupts::IsPlanningProbe(&bot,&kick,&target)&&admit(kick),"exact real planning scope bypasses only boss timing");
  mode(32);check(!admit(kick),"exact planning scope cannot bypass interrupt ignore");
  check(!admit(kick,&target,7,false,&bot,&target),"planning secondary cannot bypass interrupt ignore");
 }
 ai::spread::timing.clear();mode(96);
 for(SpellEntry* s:{&dispel,&steal}){
  interrupts::PlanningProbeScope probe(&pet,s,&target,true);
  check(interrupts::IsPlanningProbe(&pet,s,&target)&&!admit(*s,&target,7,true,&pet),"exact pet planning scope cannot bypass decur ignore");
 }
 check(!interrupts::IsPlanningProbe(&bot,&kick,&target),"planning scope restores previous context");
 Unit human;check(targetadmission::Allows(&human,&kick,&target,7,true),"non-bot caster retains native behavior");
 // Area/target classification is a native fact; both actual admission gates run.
 ai::spread::timing.clear();mode(128);SpellEntry area=damage;area.area=true;
 // Fixture-only identifiers; this suite supplies area/target classification.
 for(uint32 id:{600U,200U}){area.Id=id;
  check(admit(area),"ignore aoe permits direct seed or chain-lightning primary");
  check(admit(area,&target,7,false,&bot,&friendUnit),"ignore aoe admits collateral resolved damage");
  check(admit(area,&target,7,true,&pet),"pet direct area primary remains usable with ignore aoe");
 }
 check(admit(damage),"ignore aoe keeps ordinary single-target damage");
 check(admit(area,&friendUnit)&&admit(area,&bot),"friendly and self primary placeholders remain usable");
 area.requireTarget=false;
 check(admit(area)&&bossburst::AllowCast(&bot,&area,nullptr,&target),"self or ground AOE ignores hostile placeholder mask");
 area.requireTarget=true;
 check(targetadmission::AllowsAoePrimary(nullptr,&area,&target)
  &&targetadmission::AllowsAoePrimary(&bot,nullptr,&target)
  &&targetadmission::AllowsAoePrimary(&bot,&area,nullptr),"null planning inputs preserve previous native behavior");
 PullStrategy::current=&pull;pull.target=&target;pull.manual=true;bot.tank=true;ai.context.spell.value=area.Id;
 check(targetadmission::IsManualOpening(&bot,&bot,&area,&target),"manual area opener fixture is actually authorized");
 check(admit(area)&&bossburst::AllowCast(&bot,&area,nullptr,&target),"both real gates permit masked manual area primary");
 mode(0);check(admit(area)&&bossburst::AllowCast(&bot,&area,nullptr,&target),"unmasked manual area opener keeps original admission");
 PullStrategy::current=nullptr;bot.tank=false;
 // prio0 forbids only damage-breakable long control. Execute the complete
 // admission body for planning, emitted primary/secondary and owner-held pets.
 {
  int const before=checks;
  mode(0);ai::spread::timing.clear();target.breakable=false;target.marked=false;
  struct ControlCase {SpellEntry spell;bool restricted;};std::vector<ControlCase> cases;
  for(uint32 aura:{SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_CONFUSE,SPELL_AURA_MOD_CHARM,SPELL_AURA_MOD_POSSESS}){
   SpellEntry s;s.Effect[0]=SPELL_EFFECT_APPLY_AURA;s.EffectApplyAuraName[0]=aura;
   s.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;cases.push_back({s,true});
  }
  for(uint32 mechanic:{MECHANIC_POLYMORPH,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,MECHANIC_SHACKLE}){
   SpellEntry s;s.Effect[0]=SPELL_EFFECT_APPLY_AURA;s.EffectMechanic[0]=mechanic;
   s.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;cases.push_back({s,true});
  }
  SpellEntry incapacitate;incapacitate.Effect[0]=SPELL_EFFECT_APPLY_AURA;
  incapacitate.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;incapacitate.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
  check(partycontrol::IsBreakableIncapacitation(&incapacitate)&&partycontrol::IsLongControl(&incapacitate),"damage-breaking native STUN shape uses existing Gouge/freezing-trap long-control classification");
  cases.push_back({incapacitate,true});
  SpellEntry stun=incapacitate;stun.AuraInterruptFlags=0;stun.Mechanic=MECHANIC_STUN;
  check(!partycontrol::IsLongControl(&stun),"ordinary native stun stays outside long-control classification");
  cases.push_back({stun,false});
  for(uint32 aura:{SPELL_AURA_MOD_ROOT,SPELL_AURA_MOD_DECREASE_SPEED,SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE}){
   SpellEntry s;s.Effect[0]=SPELL_EFFECT_APPLY_AURA;s.EffectApplyAuraName[0]=aura;
   s.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;cases.push_back({s,false});
  }
  SpellEntry banish;banish.Effect[0]=SPELL_EFFECT_APPLY_AURA;banish.Mechanic=MECHANIC_BANISH;
  check(partycontrol::IsLongControl(&banish),"nonbreaking Banish remains long control without acquiring the prio0 ban");
  cases.push_back({banish,false});
  SpellEntry nonbreakingFear=cases.front().spell;nonbreakingFear.AuraInterruptFlags=0;cases.push_back({nonbreakingFear,false});
  SpellEntry metadataDamage=damage;metadataDamage.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
  metadataDamage.Mechanic=MECHANIC_POLYMORPH;cases.push_back({metadataDamage,false});
  cases.push_back({damage,false});cases.push_back({kick,false});
  for(auto const& item:cases)for(int rank=0;rank<=5;++rank){
   target.rank=rank;
   for(Unit* actor:{static_cast<Unit*>(&bot),&pet})for(bool direct:{false,true}){
    PossibleAttackTargetsValue::priorityReads=0;
    check(admit(item.spell,&target,7,direct,actor,&friendUnit)==(!item.restricted||rank!=0),"complete admission limits only prio0 damage-breakable long control for bot/pet primary and native secondary");
    check(PossibleAttackTargetsValue::priorityReads==unsigned(item.restricted),"ordinary damage, root, stun, slow, interrupt and nonbreaking control add no priority lookup");
   }
  }
  target.rank=0;
  for(auto const& item:cases)if(item.restricted){
   for(Unit* actor:{static_cast<Unit*>(&bot),&pet}){
    interrupts::PlanningProbeScope probe(actor,&item.spell,&target,true);
    check(interrupts::IsPlanningProbe(actor,&item.spell,&target),"prio0 fixture enters the exact bot or pet planning scope");
    check(!admit(item.spell,&target,7,true,actor)&&!admit(item.spell,&target,7,false,actor,&friendUnit),"real bot/pet planning scope cannot bypass prio0 primary or native secondary admission");
   }
   PossibleAttackTargetsValue::priorityReads=0;Player enemyPlayer;
   check(admit(item.spell,&friendUnit)&&admit(item.spell,&enemyPlayer),"friendly rescue and hostile player retain existing admission outside creature prio0 gate");
   check(PossibleAttackTargetsValue::priorityReads==0,"friendly or player long-control admission adds no creature priority lookup");
   target.marked=true;PossibleAttackTargetsValue::priorityReads=0;
   check(admit(item.spell)&&admit(item.spell,&target,7,false,&pet,&friendUnit),"explicit star authorizes prio0 control for primary and pet secondary");
   check(PossibleAttackTargetsValue::priorityReads==0,"star authorization does not query the priority table");
   for(unsigned ignore:{256U,320U}){mode(ignore);check(!admit(item.spell)&&!admit(item.spell,&target,7,false,&pet,&friendUnit),"independent cc flag beats rank-zero star authorization");}
   mode(0);target.marked=false;
   for(bool* assigned:{&ai::delrissa::assigned,&ai::malacrass::assigned,&ai::wizardofoz::assigned}){
    *assigned=true;PossibleAttackTargetsValue::priorityReads=0;
    check(admit(item.spell)&&admit(item.spell,&target,7,false,&pet,&friendUnit),"explicit encounter assignment authorizes prio0 long control for owner and pet secondary");
    check(PossibleAttackTargetsValue::priorityReads==0,"encounter assignment avoids the priority lookup");
    for(unsigned ignore:{256U,320U}){mode(ignore);check(!admit(item.spell)&&!admit(item.spell,&target,7,false,&pet,&friendUnit),"independent cc flag beats explicit encounter assignment");}
    mode(0);*assigned=false;
   }
   PullStrategy::current=&pull;pull.target=&target;pull.manual=true;bot.tank=true;ai.context.spell.value=item.spell.Id;
   check(targetadmission::IsManualOpening(&bot,&bot,&item.spell,&target)&&targetadmission::IsReservedOpening(&bot,&bot,&item.spell,&target),"prio0 opener fixture reaches genuine manual and reserved authorization");
   check(!admit(item.spell),"manual opening does not override prio0 breakable long control");
   SpellEntry chain=item.spell;chain.EffectChainTarget[0]=3;chain.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;
   check(!admit(chain,&target,7,false,&bot,&target),"manual chain secondary does not override prio0 breakable long control");
   target.marked=true;check(admit(item.spell),"explicit star may authorize the otherwise denied manual opener");target.marked=false;
   PullStrategy::current=nullptr;bot.tank=false;
   maulgaropening::reserved=true;check(!admit(item.spell),"reserved encounter opening alone cannot bypass prio0 long-control gate");maulgaropening::reserved=false;
  }
  // Aura metadata elsewhere in the spell does not restrict a damage-only mask.
  for(int slot=0;slot<MAX_EFFECT_INDEX;++slot){
   SpellEntry mixed=cases.front().spell;for(auto& e:mixed.Effect)e=SPELL_EFFECT_SCHOOL_DAMAGE;
   mixed.Effect[slot]=SPELL_EFFECT_APPLY_AURA;mixed.EffectApplyAuraName[slot]=SPELL_AURA_MOD_FEAR;
   for(uint8 mask=0;mask<=7;++mask){
    PossibleAttackTargetsValue::priorityReads=0;
    check(admit(mixed,&target,mask,false,&pet,&friendUnit)==!(mask&(1<<slot)),"native secondary prio0 gate follows only the selected control effect");
    check(PossibleAttackTargetsValue::priorityReads==unsigned(bool(mask&(1<<slot))),"masked-out long-control effect adds no priority lookup to damage");
   }
  }
  for(uint32 id:{6789U,5484U,8122U,5246U}){
   SpellEntry rescue=cases.front().spell;rescue.Id=id;
   check(targetadmission::IsEmergencyFear(&rescue)&&!admit(rescue),"emergency fear cannot bypass prio0 when its real shape is breakable long control");
   target.rank=1;check(admit(rescue),"same emergency fear remains usable on a nonzero-priority engaged target");target.rank=0;
   target.marked=true;check(admit(rescue),"star explicitly authorizes prio0 emergency fear");target.marked=false;
   check(admit(rescue,&friendUnit),"friendly rescue remains outside hostile prio0 control restriction");
   rescue.AuraInterruptFlags=0;check(admit(rescue),"nonbreaking emergency fear remains outside the prio0 restriction");
  }
  target.rank=4;mode(0);
  std::cout<<(checks-before)<<" prio0 complete-admission checks, including priority-lookup counters\n";
 }
 std::cout<<checks<<" ignore utility selection/admission checks, "<<failures<<" failures; real policy bodies, controlled engine facts\n";
 return failures?1:0;
}
''']
    native_gate = take(core + 'Spells/Spell.cpp', 'bool Spell::CheckBotTargets()')
    ai_source = read('playerbot/PlayerbotAI.cpp')
    assert 'Spell::BotTargetGateProvider() = &ai::targetadmission::Allows;' in ai_source
    assert 'BotTargetGateProvider()' in native_gate and 'effectMask' in native_gate
    admission = block(read('playerbot/TargetCastAdmission.h'), '    inline bool Allows(')
    utility_gate = admission.index('if (!AllowsUtility(bot, spell, target, mask)) return false;')
    priority_gate = admission.index('if (!AllowsPriorityControl(bot, caster, spell, target, mask)) return false;')
    assert utility_gate < priority_gate, 'independent cc utility policy must precede priority control exemptions'
    for shortcut in ['maulgaropening::Reserved(', 'IsManualOpening(', 'bool const assignedControl =']:
        assert priority_gate < admission.index(shortcut), 'utility and priority control must precede ' + shortcut
    source, binary = out / 'ignore_utility_mask_fixture.cpp', out / 'ignore_utility_mask_fixture'
    source.write_text('\n'.join(parts), encoding='utf-8')
    (out / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-parameter', '-Wno-misleading-indentation', '-Wno-ignored-qualifiers', '-fno-pie', '-no-pie',
                            '-fsanitize=address,undefined', '-I' + str(root), str(source), '-o', str(binary)],
                           capture_output=True, text=True, timeout=60)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        raise SystemExit(build.returncode)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (out / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    result.check_returncode()
    print('wiring=passed: native target-gate registration and per-target effect-mask source checked')


if __name__ == '__main__':
    main()
