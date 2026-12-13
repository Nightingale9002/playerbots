#!/usr/bin/env python3
"""Compile production crowd-control ordering against a controlled engine fixture.

The native spell-state readers, mechanic-mask functions, shared CC policy and
damage protection are extracted verbatim. World perception and encounter state
are fixtures; this does not simulate DBC contents or gameplay.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--admission-source', type=Path)
    parser.add_argument('--possible-source', type=Path, help='PossibleAttackTargetsValue override for negative controls')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='cc-order-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def read(relative):
        override = {'playerbot/TargetCastAdmission.h': args.admission_source,
                    'playerbot/strategy/values/PossibleAttackTargetsValue.cpp': args.possible_source}.get(relative)
        path = override or module / relative
        return path.read_text(encoding='utf-8-sig')

    def block(relative, marker):
        source = read(relative)
        start = source.index(marker)
        opening = source.index('{', start)
        end, depth = opening + 1, 1
        while depth:
            depth += (source[end] == '{') - (source[end] == '}')
            end += 1
        result = source[start:end]
        manifest.append({'file': relative, 'marker': marker,
                         'sha256': hashlib.sha256(result.encode()).hexdigest()})
        return result

    possible = 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp'
    party = 'playerbot/PartyControl.h'
    core = '../../game/'
    # Check real broad entry points without copying their engine implementation.
    cc_strategy = block('playerbot/strategy/values/CcTargetValue.cpp', '    virtual void CheckAttacker(')
    assert 'CanStartCrowdControl(creature, bot)' in cc_strategy
    non_cc = block('playerbot/strategy/values/TargetValue.cpp', 'bool FindNonCcTargetStrategy::IsCcTarget(')
    assert non_cc.index('ShouldProtectCrowdControl') < non_cc.index('IsCcMarked')
    fsm = block('playerbot/strategy/DpsFsm.cpp', '    static bool TickCrowdControl(')
    assert fsm.index('CanStartCrowdControl(target, bot)') < fsm.index('if (!CastChecked(')
    assert 'if (!ShouldProtectCrowdControl(target, bot)) return false;' in block(possible, 'bool PossibleAttackTargetsValue::ProtectStar(')
    native_melee = block(core + 'Entities/Unit.cpp', 'bool Unit::UpdateMeleeAttackingState()')
    assert native_melee.index('if (result == BotAttackResult::Hold) return false;') < native_melee.index('AttackStop();')
    fsm_tick = block('playerbot/strategy/DpsFsm.cpp', '    static bool TickInner(')
    assert fsm_tick.index('if (preserveTarget)') < fsm_tick.index('bot->AttackStop();')
    admission = read('playerbot/TargetCastAdmission.h')
    native_gate = admission[admission.index('        bool const assignedControl ='):
                            admission.index('        if ((delrissa::Reserved(')]
    manifest.append({'file': 'playerbot/TargetCastAdmission.h', 'marker': 'native long-control gate',
                     'sha256': hashlib.sha256(native_gate.encode()).hexdigest()})
    utility_pos = admission.index('if (!AllowsUtility(bot, spell, target, mask)) return false;')
    priority_pos = admission.index('if (!AllowsPriorityControl(bot, caster, spell, target, mask)) return false;')
    assert utility_pos < priority_pos, 'independent cc policy must precede priority control exemptions'
    for shortcut in ['maulgaropening::Reserved(', 'if ((direct || chain) && IsManualOpening(',
                     '        bool const assignedControl =']:
        assert priority_pos < admission.index(shortcut), 'utility and priority admission must precede ' + shortcut
    policy = read('playerbot/TargetRulePolicy.h')
    manifest.append({'file': 'playerbot/TargetRulePolicy.h', 'marker': 'included policy header',
                     'sha256': hashlib.sha256(policy.encode()).hexdigest()})

    parts = [r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <mutex>
#include <tuple>
#include "playerbot/TargetRulePolicy.h"
namespace targetpolicy=ai::targetpolicy;
using uint8=uint8_t;using uint32=uint32_t;using uint64=uint64_t;using int32=int32_t;
using SpellEffectIndex=int;
struct ObjectGuid {
    uint32 value=0;ObjectGuid(uint32 value=0):value(value){}
    bool operator==(ObjectGuid other)const{return value==other.value;}
    bool operator!=(ObjectGuid other)const{return value!=other.value;}
    bool operator<(ObjectGuid other)const{return value<other.value;}
    explicit operator bool()const{return value!=0;}
    bool IsPlayer()const{return value>=100;}
};
constexpr uint8 EFFECT_MASK_ALL=7;
constexpr int MAX_EFFECT_INDEX=3,TYPEID_UNIT=1,TYPEID_PLAYER=2;
constexpr int UNIT_FIELD_TARGET=0;
constexpr uint32 SPELL_SCHOOL_NORMAL=0,MAX_SPELL_SCHOOL=7;
enum SpellSchoolMask {SPELL_SCHOOL_MASK_ALL=127};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
enum {SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3};
''']
    for file, marker in [(core + 'Globals/SharedDefines.h', 'enum Mechanics'),
                         (core + 'Spells/SpellAuraDefines.h', 'enum AuraType'),
                         (core + 'Spells/SpellEffectDefines.h', 'enum SpellEffects'),
                         (core + 'Spells/SpellDefines.h', 'enum SpellAuraInterruptFlags')]:
        parts.append(block(file, marker) + ';')
    parts.append(r'''
struct SpellEntry {
    uint32 Id=0,Mechanic=0,AuraInterruptFlags=0,Effect[3]={},EffectMechanic[3]={},EffectApplyAuraName[3]={};
};
struct {uint32 GetFirstSpellInChain(uint32 id){
    switch(id){case 27223:return 6789;case 17928:return 5484;case 10890:return 8122;default:return id;}
}}sSpellMgr;
''')
    parts.append('template<class T>\n' + block(core + 'Globals/FlagConvertibleEnum.h',
        'constexpr uint32 const convertEnumToFlag(T item)'))
    parts.append(block(core + 'Spells/SpellMgr.h', 'inline uint32 GetSpellMechanicMask('))
    parts.append(block(core + 'Spells/SpellMgr.h', 'inline uint32 GetAllSpellMechanicMask('))
    parts.append(block(core + 'Spells/SpellMgr.h', 'inline bool IsAuraApplyEffect('))
    parts.append(r'''
struct Unit;
struct Spell {
    SpellEntry const* m_spellInfo=nullptr;int state=SPELL_STATE_CASTING;uint32 remaining=1000;
    bool executing=false;uint32 castTime=1500;
    struct Targets {ObjectGuid guid=0;ObjectGuid getUnitTargetGuid(){return guid;}} m_targets;
    int getState(){return state;}uint32 GetCastedTime(){return remaining;}
    bool IsExecutedCurrently()const{return executing;}uint32 GetCastTime()const{return castTime;}
    static bool CheckTargetCreatureType(Unit*,SpellEntry const*);
};
struct SpellAuraHolder {SpellEntry const* info;bool positive=false,deleted=false;
    SpellEntry const* GetSpellProto()const{return info;}bool IsPositive()const{return positive;}
    bool IsDeleted()const{return deleted;}
    int32 GetAuraDuration()const{return 1000;}ObjectGuid GetCasterGuid()const{return {};}
    uint32 GetId()const{return info->Id;}
    bool HasMechanic(uint32 mechanic)const{return GetAllSpellMechanicMask(info)&(1u<<(mechanic-1));}};
struct Player;struct PlayerbotAI;
struct CombatManager {bool evade=false;bool IsInEvadeMode(){return evade;}};
struct Unit {
    virtual ~Unit()=default;
    uint32 guid=1;int type=TYPEID_UNIT,rank=4,instance=1,ignore=0,map=1,entry=1;
    bool alive=true,world=true,attackable=true,engaged=true,allowed=true,cc=false,
        breakable=false,skull=false,charmed=false,team=false,hasCharmer=false,scripted=false,
        stunned=false,feared=false,rooted=false,marked=false,spellImmune=false,creatureTypeAllowed=true,friendly=false;
    float health=100;uint32 immune=0;Spell* casts[2]={};CombatManager combat;
    Unit* victim=nullptr;
    std::map<uint32,SpellAuraHolder*> auras;
    bool IsAlive(){return alive;}bool IsInWorld(){return world;}
    bool IsInMap(Unit* other){return map==other->map&&instance==other->instance;}
    bool IsPlayer(){return type==TYPEID_PLAYER;}bool IsCreature(){return type==TYPEID_UNIT;}
    bool IsInTeam(Player*,bool){return team;}bool HasCharmer(){return hasCharmer;}
    int GetTypeId(){return type;}ObjectGuid GetObjectGuid(){return guid;}
    uint32 GetMapId(){return map;}uint32 GetEntry(){return entry;}
    uint32 GetInstanceId(){return instance;}Unit* GetOwner(){return nullptr;}
    ObjectGuid GetGuidValue(int){return {};}
    bool IsInCombat(){return engaged;}bool IsStunned(){return stunned;}
    Unit* GetVictim(){return victim;}
    bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){return casts[0]||casts[1];}
    bool IsFriend(Unit* target){return target==this||target->friendly;}
    float GetHealthPercent(){return health;}bool IsCrowdControlled(){return cc;}
    bool HasBreakableByDamageCrowdControlAura(){return breakable;}
    bool HasAura(uint32 id){return auras.count(id)&&auras[id]&&!auras[id]->deleted;}
    bool HasAuraType(int){return false;}CombatManager& GetCombatManager(){return combat;}
    Spell* GetCurrentSpell(CurrentSpellTypes type){return casts[type];}
    auto const& GetSpellAuraHolderMap(){return auras;}
    bool IsImmuneToDamage(SpellSchoolMask mask){return (immune&uint32(mask))!=0;}
    bool IsImmuneToSpell(SpellEntry const*,bool,uint8,Player*){return spellImmune;}
};
bool Spell::CheckTargetCreatureType(Unit* target,SpellEntry const*){return target->creatureTypeAllowed;}
struct CreatureInfo {uint32 SchoolImmuneMask=0;};
struct Creature:Unit {CreatureInfo info;CreatureInfo* GetCreatureInfo(){return &info;}
    bool IsCritter(){return false;}};
struct Pet:Unit {};
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {
    struct MemberSlot {ObjectGuid guid;};using MemberSlotList=std::vector<MemberSlot>;
    using member_citerator=MemberSlotList::const_iterator;MemberSlotList slots;
    GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}
    uint32 GetId(){return 1;}bool IsMember(ObjectGuid guid){return std::any_of(slots.begin(),slots.end(),[&](MemberSlot const& member){return member.guid==guid;});}
    MemberSlotList const& GetMemberSlots(){return slots;}uint64 GetTargetIcon(int){return 0;}
};
struct Player:Unit {
    Group* group=nullptr;Pet* pet=nullptr;PlayerbotAI* ai=nullptr;
    Player(){type=TYPEID_PLAYER;}
    bool IsBeingTeleported(){return false;}
    Group* GetGroup(){return group;}Pet* GetPet(){return pet;}
    PlayerbotAI* GetPlayerbotAI(){return ai;}
    bool CanAttack(Unit* target){return target->attackable;}
    bool IsInGroup(Player* member){return group&&group==member->group;}
    bool IsWithinDistInMap(Unit* target,float){return IsInMap(target);}
    std::set<uint32> known;bool HasSpell(uint32 id){return known.count(id)!=0;}
};
struct PlayerbotAI {
    static bool IsTank(Player*){return false;}
    Player* bot=nullptr;
    std::map<ObjectGuid,Unit*> units;
    Unit* GetUnit(ObjectGuid guid){return units.count(guid)?units[guid]:nullptr;}
    bool HasActivePlayerMaster(){return false;}
    bool IsMelee(Player*){return false;}
    bool IsInterruptableSpellCasting(Unit*,uint32,uint8){return false;}
    Player* GetBot(){return bot;}bool IsSafe(Unit* unit){return unit&&unit->world;}
};
#define PAI_VALUE(type, name) type{}
struct {float sightDistance=60,mediumHealth=50;bool skipCritters=true;}sPlayerbotAIConfig;
struct ThreatManager {Unit* getCurrentVictim(){return nullptr;}};
std::map<uint32,SpellEntry const*> spellBook;
struct {
    bool IsCharmed(Unit* u){return u->charmed;}
    bool IsAlive(Unit* u){return u->alive;}
    bool IsFeared(Unit* u){return u->feared;}bool IsInRoots(Unit* u){return u->rooted;}
    ThreatManager& GetThreatManager(Unit*){static ThreatManager threat;return threat;}
    SpellEntry const* LookupSpellInfo(uint32 id){return spellBook.count(id)?spellBook.at(id):nullptr;}
}sServerFacade;
struct {Player* GetPlayer(ObjectGuid){return nullptr;}}sObjectMgr;
struct WorldTimer {static uint32 getMSTime(){return 10000;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
namespace maulgartarget {bool Allows(uint32,uint32,bool,bool){return true;}}
namespace maulgarcontrol {bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}}
struct RtiTargetValue {static int GetRtiIndex(std::string){return 0;}};
struct AttackersValue {static bool IsValid(Unit* target,Player*){return target&&target->alive&&target->world;}};
namespace encounteradds {struct Range {bool urgent=false;Unit* anchor=nullptr;};Range Inspect(Unit*){return {};}}
using WorldObject=Unit;
std::list<Unit*> nearby;
int perceptions=0;
namespace MaNGOS {
struct AnyUnfriendlyUnitInObjectRangeCheck {AnyUnfriendlyUnitInObjectRangeCheck(Player*,float){}};
template<class Check>struct UnitListSearcher {std::list<Unit*>& units;
    UnitListSearcher(std::list<Unit*>& units,Check&):units(units){}};
}
namespace Cell {template<class Search>void VisitAllObjects(WorldObject const*,Search& search,float){
    ++perceptions;search.units=nearby;}}
namespace partypos {bool EngagedByParty(Player*,Unit* target){return target->engaged;}}
namespace delrissa {bool assigned=false;
    Creature* Leader(Unit* target){return target->scripted?static_cast<Creature*>(target):nullptr;}
    bool ReleasedFocus(Player*,Unit*){return false;}
    bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return assigned;}}
namespace malacrass {bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}
    bool IsActor(Unit*){return false;}bool Reserved(Player*,Unit*){return false;}}
namespace magtheridon {bool AssignedBanish(Player*,Unit*,Unit*,SpellEntry const*){return false;}}
namespace wizardofoz {bool assigned=false;
    bool AssignedFear(Player*,Unit*,SpellEntry const*,Unit*){return assigned;}
    bool ReleaseLion(Player*,Unit*){return false;}bool ReservedLion(Player*,Unit*){return false;}}
struct PullStrategy {static PullStrategy* Get(PlayerbotAI*){return nullptr;}
    bool IsManualPullTarget(Unit*){return false;}};
// Learned hard-control IDs are engine facts; the real skill eligibility gate follows.
std::vector<uint32> StarControlSpells(Player* player){return {player->known.begin(),player->known.end()};}
bool CanControlStarWith(Player*,Unit*,uint32);
struct PossibleAttackTargetsValue {
    Player* bot;PlayerbotAI* ai;
    inline static unsigned ignoreReads=0;
    PossibleAttackTargetsValue(Player* bot,PlayerbotAI* ai):bot(bot),ai(ai){}
    static int PriorityRankOf(Unit* target){return target->rank;}
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* target){++ignoreReads;return targetpolicy::IgnoreMode(target->ignore);}
    static bool AllowsTargetWithoutControl(Unit* target,Player*,bool=false){return target->allowed;}
    static bool IsSkullMarked(Unit* target,Player*){return target->skull;}
    static bool HasIgnoreCCRti(Unit* target,Player*){return target->skull;}
    static bool HasBreakableCC(Unit* target,Player*){return target->breakable;}
    static bool HasUnBreakableCC(Unit*,Player*);
    static bool IsCcTarget(Unit*,Player*);
    static bool IsCcMarked(Unit* target,Player*){return target->marked;}
    static bool IsTapped(Unit*,Player*){return true;}
    static bool AllowsIdleTarget(Unit*,Player*){return false;}
    static bool IsValid(Unit*,Player*,float,bool,bool);
    static bool IsPossibleTarget(Unit*,Player*,float,bool,bool=false);
    bool IsInstanceTankGateActive()const{return false;}
    bool IsAllowedForNonTank(Unit*)const{return true;}
    void RemoveNonThreating(std::list<ObjectGuid>&,bool);
    static bool ProtectStar(Unit*,Player*);
    static bool IsImmuneToDamage(Unit*,Player*);
    static bool IsControlEligible(Unit*,Player*,bool=false);
    static bool CanStartCrowdControl(Unit*,Player*,Unit* =nullptr);
    static bool ShouldProtectCrowdControl(Unit*,Player*);
    static bool ShouldKeepCrowdControlDistance(Unit*,Player*);
    static bool ProtectBreakableCC(Unit*,Player*);
    static bool AllowsTarget(Unit*,Player*,bool=false);
    static bool AllowsDamageTarget(Unit*,Player*,bool=false);
};
''')
    parts.append('namespace vexallus {\n' + '\n'.join(line for line in read('playerbot/encounters/vexallus/vexallus.h').splitlines()
        if 'constexpr uint32 MapId =' in line or 'constexpr uint32 PureEnergy =' in line) + '\n}')
    party_source = read(party)
    manifest.append({'file': party, 'marker': 'complete header',
                     'sha256': hashlib.sha256(party_source.encode()).hexdigest()})
    parts.append('\n'.join(line for line in party_source.splitlines()
                           if not line.startswith(('#include', '#pragma'))))
    parts.append('namespace partycontrol=ai::partycontrol;')
    for marker in ['bool PossibleAttackTargetsValue::IsImmuneToDamage(',
                   'bool PossibleAttackTargetsValue::IsControlEligible(',
                   '    bool CanControlStarWith(',
                   '    bool MechanicControlActor(',
                   '    bool StarControlled(',
                   '    Unit* ControlKillTarget(',
                   'bool PossibleAttackTargetsValue::CanStartCrowdControl(',
                   'bool PossibleAttackTargetsValue::ShouldProtectCrowdControl(',
                   'bool PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(',
                   'bool PossibleAttackTargetsValue::ProtectStar(',
                   'bool PossibleAttackTargetsValue::ProtectBreakableCC(',
                   'bool PossibleAttackTargetsValue::AllowsTarget(',
                   'bool PossibleAttackTargetsValue::AllowsDamageTarget(',
                   'bool PossibleAttackTargetsValue::HasUnBreakableCC(',
                   'bool PossibleAttackTargetsValue::IsCcTarget(',
                   'bool PossibleAttackTargetsValue::IsPossibleTarget(',
                   'bool PossibleAttackTargetsValue::IsValid(',
                   'void PossibleAttackTargetsValue::RemoveNonThreating(']:
        parts.append(block(possible, marker))
    parts.append(block('playerbot/TargetCastAdmission.h', '    inline bool AssignedControl('))
    parts.append(block('playerbot/TargetCastAdmission.h', '    inline bool IsEmergencyFear('))
    parts.append(block('playerbot/TargetCastAdmission.h', '    inline bool AllowsUtility('))
    parts.append(block('playerbot/TargetCastAdmission.h', '    inline bool AllowsPriorityControl('))
    parts.append(block('playerbot/TargetCastAdmission.h', '    inline bool AllowsLongControl('))
    startup_gate = block('playerbot/BossBurstControl.h', '        if (target && !IsPositiveSpell(spell, bot, target)')
    parts.append('bool IsPositiveSpell(SpellEntry const*, Player*, Unit*){return false;}\n'
                 'bool StartupTargetGate(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target){\n'
                 + startup_gate.replace('targetadmission::', '') + '\nreturn true;\n}')
    parts.append('bool NativeLongControlGate(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, bool direct=true){\n'
                 + 'if (!AllowsUtility(bot,spell,target,EFFECT_MASK_ALL)) return false;\n'
                 + 'if (!AllowsPriorityControl(bot,caster,spell,target,EFFECT_MASK_ALL)) return false;\n'
                 + native_gate + '\nreturn true;\n}')
    exemption_start = admission.index('        if (star || assignedControl ||')
    exemption_end = admission.index('return true;', exemption_start) + len('return true;')
    parts.append('bool NativeControlThreatExemption(Player* bot,Unit* target,SpellEntry const* spell,'
                 'bool star,bool assignedControl,bool emergencyFear,bool longControl,bool damage,bool interrupt){'
                 'uint8 mask=EFFECT_MASK_ALL;\n' + admission[exemption_start:exemption_end] + '\nreturn false;\n}')
    assert admission.index('if (!targetpolicy::Allows(ignore,') < exemption_start
    assert admission.index('if (damage && PossibleAttackTargetsValue::ProtectBreakableCC') < exemption_start
    parts.append(r'''
int main(){
    int checks=0,failures=0;
    auto check=[&](bool result,char const* name){++checks;if(!result){++failures;std::cerr<<"FAIL "<<name<<'\n';}};
    Player bot,mage,teammate;PlayerbotAI ai;ai.bot=&bot;bot.ai=mage.ai=&ai;bot.guid=101;mage.guid=102;teammate.guid=103;
    GroupReference first{&bot},second{&mage},third{&teammate};first.following=&second;second.following=&third;
    Group group;group.first=&first;bot.group=mage.group=teammate.group=&group;
    Creature kill,a,b;kill.guid=1;kill.rank=5;a.guid=2;a.rank=4;b.guid=3;b.rank=3;
    SpellEntry sheep;sheep.Mechanic=MECHANIC_POLYMORPH;sheep.Effect[0]=SPELL_EFFECT_APPLY_AURA;sheep.EffectApplyAuraName[0]=SPELL_AURA_MOD_CONFUSE;
    sheep.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
    SpellEntry banish;banish.Mechanic=MECHANIC_BANISH;banish.Effect[0]=SPELL_EFFECT_APPLY_AURA;
    SpellEntry stun;stun.Mechanic=MECHANIC_STUN;stun.Effect[0]=SPELL_EFFECT_APPLY_AURA;stun.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
    SpellEntry counter;counter.Mechanic=MECHANIC_INTERRUPT;counter.Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;
    sheep.Id=118;
    ai.units={{a.guid,&a},{b.guid,&b},{kill.guid,&kill},{teammate.guid,&teammate}};
    PossibleAttackTargetsValue candidateValue{&bot,&ai};
    SpellAuraHolder sheepAura{&sheep},stunAura{&stun},counterAura{&counter},deletedSheep{&sheep,false,true},missingInfo{nullptr};
    // A star authorizes every configured rank; removing it restores 3/4 only.
    for(int rank=0;rank<=5;++rank){
        a.rank=rank;a.marked=false;
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)==(rank==3||rank==4),"unmarked rank 0..5 keeps only rank 3/4 eligible");
        a.marked=true;
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot),"star explicitly authorizes control eligibility at every rank 0..5");
        a.marked=false;
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)==(rank==3||rank==4),"removing star restores unmarked rank eligibility");
    }
    // [2026-12-12] The cc opt-out only forbids new long control: it no longer
    // removes the target from control selection (stuns/roots stay usable) and
    // the per-spell utility gate still rejects sheep.
    nearby={&kill,&a};
    for(int rank=0;rank<=5;++rank)for(bool marked:{false,true})for(unsigned mask:{256U,288U,320U,384U,511U}){
        a.rank=rank;a.marked=marked;a.ignore=int(mask);
        PossibleAttackTargetsValue::ignoreReads=0;
        bool const ignoresAll = (mask & 3u) == 3u;
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)==(!ignoresAll&&(marked||rank==3||rank==4)),
            "cc opt-out no longer removes eligible targets from control selection");
        check(PossibleAttackTargetsValue::ignoreReads==1,"eligible control selection resolves ignore once");
        check(NativeLongControlGate(&bot,&bot,&stun,&a),"cc opt-out leaves ordinary stun available");
        check(!NativeLongControlGate(&bot,&bot,&sheep,&a),"cc opt-out still rejects new long control");
        check(a.rank==rank&&a.marked==marked&&a.ignore==int(mask),"cc queries never rewrite priority, mark or another ignore bit");
    }
    a.marked=false;
    for(int rank:{3,4})for(unsigned mask:{0U,64U,128U,192U}){
        a.rank=rank;a.ignore=int(mask);
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)
            &&PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)
            &&NativeLongControlGate(&bot,&bot,&sheep,&a),"prio3/4 without cc retain original automatic control including decur64");
    }
    a.ignore=0;a.rank=4;kill.skull=true;kill.ignore=320;
    check(kill.rank==5&&ControlKillTarget(&bot,nullptr)==&kill
        &&PossibleAttackTargetsValue::AllowsDamageTarget(&kill,&bot),"skull priority five remains the live damage target under independent cc and decur flags");
    kill.skull=false;kill.ignore=0;
    // Forbidding a new application never cancels an already applied aura or
    // changes its established damage protection or spacing contract.
    a.marked=true;a.cc=a.breakable=true;a.auras={{1,&sheepAura}};
    for(unsigned mask:{0U,256U,320U}){
        a.ignore=int(mask);
        check(partycontrol::HasLongControl(&a)&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot)
            &&PossibleAttackTargetsValue::ProtectBreakableCC(&a,&bot)
            &&!PossibleAttackTargetsValue::AllowsDamageTarget(&a,&bot)
            &&PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&a,&bot),"existing sheep stays protected and separated after forbidding new controls");
        check(a.auras==std::map<uint32,SpellAuraHolder*>{{1,&sheepAura}}&&a.cc&&a.breakable,"cc policy does not remove an existing native aura");
    }
    SpellEntry root;root.Effect[0]=SPELL_EFFECT_APPLY_AURA;root.EffectApplyAuraName[0]=SPELL_AURA_MOD_ROOT;
    SpellAuraHolder rootAura{&root};a.breakable=false;
    for(bool rooted:{false,true})for(unsigned mask:{0U,256U,320U}){
        a.stunned=!rooted;a.rooted=rooted;a.auras={{1,rooted?&rootAura:&stunAura}};a.ignore=int(mask);
        check(PossibleAttackTargetsValue::ProtectStar(&a,&bot)&&PossibleAttackTargetsValue::IsCcTarget(&a,&bot)
            &&!PossibleAttackTargetsValue::AllowsDamageTarget(&a,&bot),"already rooted or stunned star retains its established protection under cc");
        check(!PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(&a,&bot),"ordinary root or stun does not gain long-control spacing from cc bit");
        if(mask&256)check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)
            &&NativeLongControlGate(&bot,&bot,rooted?&root:&stun,&a),"cc opt-out now permits fresh root or stun");
    }
    a.ignore=0;a.marked=false;a.cc=a.stunned=a.rooted=false;a.auras.clear();nearby.clear();
    // Actual selection remains 3/4-or-star. The final priority gate only adds
    // its narrower breakable-long-control condition; existing aura protection
    // is still determined by the production ordering functions above.
    {
        int const before=checks;a.rank=0;nearby={&kill,&a};
        check(!PossibleAttackTargetsValue::IsControlEligible(&a,&bot)
            &&!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"unmarked rank-zero enemy remains outside automatic control selection");
        check(!AllowsPriorityControl(&bot,&bot,&sheep,&a,EFFECT_MASK_ALL)
            &&!NativeLongControlGate(&bot,&bot,&sheep,&a),"breakable sheep cannot reach unmarked rank-zero enemy through final native gate");
        a.marked=true;
        check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)
            &&PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)
            &&NativeLongControlGate(&bot,&bot,&sheep,&a),"explicit rank-zero star passes actual selection and final control admission");
        a.marked=false;
        for(int rank=1;rank<=5;++rank){a.rank=rank;
            check(AllowsPriorityControl(&bot,&bot,&sheep,&a,EFFECT_MASK_ALL),"rank one through five are not rejected by the new priority gate");
            check(PossibleAttackTargetsValue::IsControlEligible(&a,&bot)==(rank==3||rank==4),"priority-gate admission does not expand automatic control selection beyond three and four");
        }
        a.rank=0;
        for(uint32 mechanic:{MECHANIC_POLYMORPH,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,MECHANIC_SHACKLE}){
            SpellEntry longControl;longControl.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
            longControl.Effect[0]=SPELL_EFFECT_APPLY_AURA;longControl.EffectMechanic[0]=mechanic;
            check(partycontrol::IsLongControl(&longControl)&&!AllowsPriorityControl(&bot,&bot,&longControl,&a,EFFECT_MASK_ALL),"real breakable long-control mechanics obey prio0 gate");
        }
        SpellEntry incapacitate=stun;incapacitate.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
        check(partycontrol::IsBreakableIncapacitation(&incapacitate)
            &&!AllowsPriorityControl(&bot,&bot,&incapacitate,&a,EFFECT_MASK_ALL),"damage-breaking native STUN incapacitation keeps existing long-control classification");
        check(!partycontrol::IsLongControl(&stun)&&NativeLongControlGate(&bot,&bot,&stun,&a),"ordinary stun is not prohibited by prio0");
        check(!partycontrol::IsLongControl(&root)&&NativeLongControlGate(&bot,&bot,&root,&a),"ordinary root is not prohibited by prio0");
        check(NativeLongControlGate(&bot,&bot,&counter,&a),"ordinary interrupt remains outside prio0 long-control gate");
        check(AllowsPriorityControl(&bot,&bot,&banish,&a,EFFECT_MASK_ALL)
            &&!NativeLongControlGate(&bot,&bot,&banish,&a),"nonbreaking Banish bypasses new gate while preserving existing automatic-selection requirements");
        for(bool* assigned:{&delrissa::assigned,&wizardofoz::assigned}){
            *assigned=true;check(NativeLongControlGate(&bot,&bot,&sheep,&a),"explicit encounter control assignment may authorize prio0");
            for(int ignore:{256,320}){a.ignore=ignore;check(!NativeLongControlGate(&bot,&bot,&sheep,&a),"explicit assignment never bypasses independent ignore cc");}
            a.ignore=0;*assigned=false;
        }
        for(uint32 id:{6789u,27223u,5484u,17928u,8122u,10890u,5246u}){
            SpellEntry rescue=sheep;rescue.Id=id;rescue.Mechanic=0;rescue.EffectApplyAuraName[0]=SPELL_AURA_MOD_FEAR;
            check(IsEmergencyFear(&rescue)&&!NativeLongControlGate(&bot,&bot,&rescue,&a),"breakable emergency fear remains subject to prio0 admission");
            a.marked=true;check(NativeLongControlGate(&bot,&bot,&rescue,&a),"star may explicitly authorize rank-zero emergency fear");a.marked=false;
            rescue.AuraInterruptFlags=0;check(NativeLongControlGate(&bot,&bot,&rescue,&a),"nonbreaking emergency fear stays outside new priority restriction");
        }
        a.rank=4;std::cout<<(checks-before)<<" prio0 selection/long-control boundary checks\n";
    }
    a.marked=true;a.rank=0;nearby={&kill,&a};bot.known={sheep.Id};spellBook[sheep.Id]=&sheep;
    check(ControlKillTarget(&bot,nullptr)==&kill,"rank-zero star leaves rank-five enemy as kill target");
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"rank-zero star enters real CanStart control gate");
    check(!PossibleAttackTargetsValue::ProtectStar(&a,&bot),"rank-zero star planning alone is not executed control");
    check(NativeLongControlGate(&bot,&bot,&sheep,&a),"rank-zero star passes extracted final long-control gate");
    a.rank=5;a.health=100;kill.health=75;
    check(kill.guid<a.guid&&ControlKillTarget(&bot,nullptr)==&kill,"two rank-five enemies keep lower-health kill target with deterministic lower GUID");
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&NativeLongControlGate(&bot,&bot,&sheep,&a),"rank-five star permits control without fabricating executed protection");
    a.marked=false;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&!NativeLongControlGate(&bot,&bot,&sheep,&a),"removing rank-five star revokes all general control authorization");
    a.marked=true;a.rank=0;kill.health=100;
    auto unsafe=[&](char const* name){
        check(!PossibleAttackTargetsValue::IsControlEligible(&a,&bot)
            &&!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)
            &&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
            &&!NativeLongControlGate(&bot,&bot,&sheep,&a),name);
    };
    a.world=false;unsafe("star cannot bypass departed-world target gates");a.world=true;
    a.alive=false;unsafe("star cannot bypass dead-target gates");a.alive=true;
    a.map=2;unsafe("star cannot bypass different-map gates");a.map=1;
    a.instance=2;unsafe("star cannot bypass different-instance gates");a.instance=1;
    a.combat.evade=true;unsafe("star cannot bypass evade gates");a.combat.evade=false;
    a.ignore=int(targetpolicy::IgnoreMode::All);unsafe("star cannot bypass ignore-all gates");a.ignore=0;
    a.attackable=false;unsafe("star cannot bypass native cannot-attack gates");a.attackable=true;
    a.spellImmune=true;
    check(!CanControlStarWith(&bot,&a,sheep.Id)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot),"star cannot protect with a spell rejected by native immunity fact");a.spellImmune=false;
    a.creatureTypeAllowed=false;
    check(!CanControlStarWith(&bot,&a,sheep.Id)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot),"star cannot protect with native creature-type mismatch");a.creatureTypeAllowed=true;
    bot.known.clear();
    check(!CanControlStarWith(&bot,&a,sheep.Id)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot),"star cannot invent an unlearned control spell");bot.known={sheep.Id};
    a.info.SchoolImmuneMask=SPELL_SCHOOL_MASK_ALL;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&!NativeLongControlGate(&bot,&bot,&sheep,&a),"star cannot bypass full damage-immunity control safety gate");a.info.SchoolImmuneMask=0;
    a.health=49;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&!NativeLongControlGate(&bot,&bot,&sheep,&a),"star cannot bypass configured minimum health");a.health=100;
    nearby={&a};
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&!NativeLongControlGate(&bot,&bot,&sheep,&a),"last remaining enemy cannot be newly controlled through star");nearby={&kill,&a};
    teammate.victim=&a;
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)
        &&NativeLongControlGate(&bot,&bot,&sheep,&a),"star controls a marked group victim");teammate.victim=nullptr;
    a.rank=5;a.health=60;kill.health=90;
    check(ControlKillTarget(&bot,nullptr)==&a&&!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)
        &&!PossibleAttackTargetsValue::ProtectStar(&a,&bot)&&!NativeLongControlGate(&bot,&bot,&sheep,&a),"rank-five star does not override actual health-based kill ordering");
    a.rank=0;a.health=kill.health=100;a.skull=true;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!NativeLongControlGate(&bot,&bot,&sheep,&a),"star cannot authorize new control on a skull target");a.skull=false;
    a.scripted=true;perceptions=0;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&!NativeLongControlGate(&bot,&bot,&sheep,&a)
        &&perceptions==0,"star does not make a Delrissa actor enter ordinary control planning");a.scripted=false;
    // Restore every original fact before executing the pre-existing checks.
    a.marked=false;a.rank=4;bot.known.clear();spellBook.clear();nearby.clear();
    check(!partycontrol::IsLongControl(&stun),"ordinary Hammer of Justice is not long control");
    check(!partycontrol::IsLongControl(&counter),"Counterspell is not long control");
    check(partycontrol::IsLongControl(&sheep),"polymorph is long control");
    check(partycontrol::IsLongControl(&banish),"mechanic-only banish is long control");
    check(!partycontrol::HasLongControl(nullptr),"null target has no long control");
    a.auras={{1,nullptr},{2,&deletedSheep},{3,&missingInfo}};
    check(!partycontrol::HasLongControl(&a),"null deleted and missing-prototype holders do not reserve queue");
    a.auras[4]=&sheepAura;check(partycontrol::HasLongControl(&a),"live native sheep aura reserves long-control queue");
    a.auras={{1,&stunAura},{2,&counterAura}};a.cc=true;
    check(!partycontrol::HasLongControl(&a),"active HoJ and silence never become long control");a.auras.clear();a.cc=false;
    std::set<uint32> longMechanics={MECHANIC_POLYMORPH,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,MECHANIC_BANISH,MECHANIC_SHACKLE};
    for(uint32 mechanic=MECHANIC_CHARM;mechanic<=MECHANIC_SAPPED;++mechanic){
        SpellEntry data;data.Mechanic=mechanic;
        check(partycontrol::IsLongControl(&data)==(longMechanics.count(mechanic)!=0),"native main mechanic bit classification");
        data.Mechanic=0;data.EffectMechanic[1]=mechanic;
        check(partycontrol::IsLongControl(&data)==(longMechanics.count(mechanic)!=0),"native effect mechanic bit classification");
    }
    nearby={&kill,&a,&b};
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"priority-four off target can be controlled");
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&b,&bot),"priority-three off target can be controlled");
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&kill,&bot),"priority-five is retained as kill target");
    a.health=49.99f;check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"below configured health threshold rejects new control");
    a.health=50;check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"exact threshold retains strict-less-than semantics");
    a.health=50.01f;check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"above threshold allows other legal control");a.health=100;
    teammate.victim=&a;check(PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"explicit mark may control a group member's victim");teammate.victim=nullptr;
    a.skull=true;check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"skull target is not newly controlled");a.skull=false;
    teammate.hasCharmer=teammate.charmed=teammate.team=true;teammate.health=1;teammate.rank=0;
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&teammate,&bot),"charmed group member bypasses creature health and kill queue");
    check(PossibleAttackTargetsValue::ShouldProtectCrowdControl(&teammate,&bot),"charmed group member remains protected");
    check(!PossibleAttackTargetsValue::AllowsDamageTarget(&teammate,&bot),"charmed group member remains immune to friendly damage selection");
    a.scripted=true;perceptions=0;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot)&&perceptions==0,"scripted Delrissa actor does not re-enter ordinary kill queue");a.scripted=false;
    a.map=vexallus::MapId;a.entry=vexallus::PureEnergy;perceptions=0;
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot)&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot)&&perceptions==0,"Vexallus actor does not re-enter ordinary kill queue");a.map=a.entry=1;
    Spell pending;pending.m_spellInfo=&sheep;pending.m_targets.guid=a.guid;bot.casts[0]=&pending;
    check(partycontrol::PendingLongControl(&mage,&mage,&a),"native first cast reserves target for second bot");
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&mage),"second bot cannot duplicate pending control");
    check(PossibleAttackTargetsValue::CanStartCrowdControl(&b,&mage),"second bot may control a different off target while kill target lives");
    nearby={&a,&b};
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&b,&mage),"pending first control preserves final free enemy for damage");
    check(!partycontrol::PendingLongControl(&bot,&bot,&a),"actor's own cast is excluded from reservation");
    a.health=1;
    check(!NativeLongControlGate(&bot,&bot,&sheep,&a),"a cast probe cannot resume a now-ineligible control");
    pending.executing=true;
    check(NativeLongControlGate(&bot,&bot,&sheep,&a),"an admitted cast finishes on its original target after its health changes");
    check(StartupTargetGate(&bot,&bot,&sheep,&a),"CheckCast also allows this same cast to finish");
    check(!StartupTargetGate(&mage,&mage,&sheep,&a),"CheckCast rejects a duplicate control");
    check(!NativeLongControlGate(&bot,&bot,&sheep,&a,false),"secondary target checks never reuse the cast reservation");
    check(!NativeLongControlGate(&mage,&mage,&sheep,&a),"another caster cannot reuse a pending reservation");
    pending.castTime=0;
    check(!NativeLongControlGate(&bot,&bot,&sheep,&a),"an instant cast still performs startup admission");
    pending.castTime=1500;pending.executing=false;a.health=100;
    pending.state=SPELL_STATE_FINISHED;
    check(!partycontrol::PendingLongControl(&mage,&mage,&a),"finished native cast releases reservation immediately");
    pending.state=SPELL_STATE_CASTING;pending.m_spellInfo=&stun;
    check(!partycontrol::PendingLongControl(&mage,&mage,&a),"pending instant stun does not reserve long-control queue");
    pending.m_spellInfo=&counter;
    check(!partycontrol::PendingLongControl(&mage,&mage,&a),"pending Counterspell does not reserve long-control queue");
    pending.m_spellInfo=&sheep;Pet pet;bot.casts[0]=nullptr;bot.pet=&pet;pet.casts[0]=&pending;
    check(partycontrol::PendingLongControl(&mage,&mage,&a),"pet's native long control also reserves target");
    pet.instance=2;check(!partycontrol::PendingLongControl(&mage,&mage,&a),"pet in another instance does not reserve");bot.pet=nullptr;
    partycontrol::executiondetail::Records().clear();
    nearby={&a};a.cc=a.breakable=true;
    check(!PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot),"last breakable target is released from protection");
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"last released target cannot receive new long control");
    check(PossibleAttackTargetsValue::AllowsDamageTarget(&a,&bot),"last breakable target admits damage to break control");
    SpellAuraHolder held{&banish};a.auras[1]=&held;a.cc=true;a.breakable=false;
    check(!PossibleAttackTargetsValue::AllowsDamageTarget(&a,&bot),"last banished target remains unavailable for damage");
    check(!PossibleAttackTargetsValue::CanStartCrowdControl(&a,&bot),"last banished target is not refreshed");a.auras.clear();
    a.cc=a.breakable=true;b.cc=b.breakable=true;a.rank=b.rank=4;a.health=b.health=100;
    nearby={&b,&a};
    for(int i=0;i<8;++i){nearby.reverse();
        check(!PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot)&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&b,&bot),"all-controlled release is stable across perception order");
        check(!PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&mage)&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&b,&mage),"all party members agree on one released target");}
    b.rank=5;check(ControlKillTarget(&bot,nullptr)==&b,"all-controlled release preserves priority order");
    b.rank=4;b.skull=true;check(ControlKillTarget(&bot,nullptr)==&b,"equal-priority release respects skull");b.skull=false;
    b.health=90;check(ControlKillTarget(&bot,nullptr)==&b,"equal-priority equal-mark release finishes lower health target");
    b.health=100;a.rank=4;b.rank=3;b.cc=b.breakable=false;
    check(ControlKillTarget(&bot,nullptr)==&b&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot),"live free target is retained before releasing existing control");
    a.cc=a.breakable=false;check(ControlKillTarget(&bot,nullptr)==&a,"free target priority order remains intact");
    a.cc=a.breakable=true;a.auras={{1,&sheepAura}};b.cc=b.stunned=true;b.auras={{1,&stunAura}};
    nearby={&a,&b};bot.victim=&b;
    check(ControlKillTarget(&bot,nullptr)==&b&&PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot),"HoJ on current kill target does not release higher-priority sheep");
    check(PossibleAttackTargetsValue::IsPossibleTarget(&b,&bot,60,false)&&!PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,false),"actual possible-target gate retains HoJ target and protects sheep");
    std::list<ObjectGuid> candidates={a.guid,b.guid};candidateValue.RemoveNonThreating(candidates,false);
    check(candidates==std::list<ObjectGuid>{b.guid},"actual candidate removal retains stunned kill target");bot.victim=nullptr;
    b.cc=b.stunned=false;b.auras.clear();nearby={&a};
    check(PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,false),"last sheep passes actual possible-target CC filter");
    candidates={a.guid};candidateValue.RemoveNonThreating(candidates,false);
    check(candidates==std::list<ObjectGuid>{a.guid},"last sheep survives actual candidate removal");
    candidates={a.guid};candidateValue.RemoveNonThreating(candidates,true);
    check(candidates==std::list<ObjectGuid>{a.guid},"last sheep survives get-one candidate removal");
    a.marked=true;
    check(!PossibleAttackTargetsValue::IsCcTarget(&a,&bot)&&!PossibleAttackTargetsValue::ProtectStar(&a,&bot),"last controlled star is released by real CC-target and star gates");
    check(PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,false),"last controlled star passes actual possible-target filter");
    candidates={a.guid};candidateValue.RemoveNonThreating(candidates,false);
    check(candidates==std::list<ObjectGuid>{a.guid},"last controlled star survives actual candidate removal");
    nearby={&kill,&a};
    check(PossibleAttackTargetsValue::IsCcTarget(&a,&bot)&&PossibleAttackTargetsValue::ProtectStar(&a,&bot),"controlled star stays protected while a free kill target remains");
    check(!PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,false),"protected controlled star stays outside actual possible-target candidates");
    candidates={a.guid,kill.guid};candidateValue.RemoveNonThreating(candidates,false);
    check(candidates==std::list<ObjectGuid>{kill.guid},"actual candidate removal preserves controlled star until last");a.marked=false;nearby={&a};
    a.auras={{1,&held}};a.breakable=false;
    check(!PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,false)&&!PossibleAttackTargetsValue::IsPossibleTarget(&a,&bot,60,true),"actual possible-target gate rejects last banish even ignoring CC");
    candidates={a.guid};candidateValue.RemoveNonThreating(candidates,false);
    check(candidates.empty(),"actual candidate removal still rejects last banish");a.auras.clear();a.cc=a.breakable=false;
    a.engaged=false;check(PossibleAttackTargetsValue::ShouldProtectCrowdControl(&a,&bot),"unengaged control remains protected");a.engaged=true;
    nearby={&kill,&a};a.health=1;
    check(!NativeLongControlGate(&bot,&bot,&sheep,&a),"native final admission rejects late low-health long control");
    check(NativeLongControlGate(&bot,&bot,&stun,&a),"native long-control gate leaves ordinary HoJ to interrupt rules");
    check(NativeLongControlGate(&bot,&bot,&counter,&a),"native long-control gate leaves Counterspell to interrupt rules");
    delrissa::assigned=true;check(NativeLongControlGate(&bot,&bot,&sheep,&a),"Delrissa assigned control retains script authority");delrissa::assigned=false;
    wizardofoz::assigned=true;check(NativeLongControlGate(&bot,&bot,&sheep,&a),"Oz assigned fear retains script authority");wizardofoz::assigned=false;
    a.health=100;a.rank=2;a.skull=true;bot.victim=&a;mage.victim=&a;nearby={&a};
    SpellEntry fear=sheep;fear.Id=5782;fear.EffectApplyAuraName[0]=SPELL_AURA_MOD_FEAR;fear.Mechanic=0;
    check(!IsEmergencyFear(&fear)&&!NativeLongControlGate(&bot,&bot,&fear,&a),"ordinary Fear still requires a spare kill target");
    for(uint32 id:{6789u,27223u,5484u,17928u,8122u,10890u,5246u}){
        SpellEntry rescue=fear;rescue.Id=id;
        check(IsEmergencyFear(&rescue),"emergency fear ranks use their native chain root");
        check(partycontrol::IsLongControl(&rescue),"emergency fear retains applied-aura protection");
        check(NativeLongControlGate(&bot,&bot,&rescue,&a),"rescue fear may stop the engaged focus target");
        a.engaged=false;check(!NativeLongControlGate(&bot,&bot,&rescue,&a),"rescue fear must not pull an idle enemy");a.engaged=true;
        a.breakable=true;check(!NativeLongControlGate(&bot,&bot,&rescue,&a),"rescue fear preserves existing breakable control");a.breakable=false;
        check(NativeControlThreatExemption(&bot,&a,&rescue,false,false,true,true,true,false),"admitted rescue is not held behind damage threat");
    }
    a.skull=false;bot.victim=mage.victim=nullptr;a.rank=4;nearby={&kill,&a};
    check(NativeLongControlGate(&bot,&bot,&banish,&a),"ordinary Banish keeps prio4 spare-target admission");
    check(NativeControlThreatExemption(&bot,&a,&banish,false,false,false,true,false,false),"admitted Banish is not a damage filler");
    check(!NativeControlThreatExemption(&bot,&a,&stun,false,false,false,false,true,false),"ordinary damage retains the threat gate");
    std::cout<<checks<<" crowd-control policy checks, "<<failures<<" failures; extracted production; controlled world, not gameplay\n";
    return failures?1:0;
}
''')
    fixture = output / 'crowd_control_order_fixture.cpp'
    fixture.write_text('\n'.join(parts))
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2))
    binary = output / 'crowd_control_order_fixture'
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-no-pie', '-fsanitize=address,undefined',
                            '-I' + str(module), str(fixture), '-o', str(binary)],
                           capture_output=True, text=True, timeout=60)
    (output / 'compile.log').write_text(build.stdout + build.stderr)
    if build.returncode:
        print(build.stderr)
        raise SystemExit(build.returncode)
    result = subprocess.run([str(binary)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout)
    print(result.stdout, end='')
    result.check_returncode()


if __name__ == '__main__':
    main()
