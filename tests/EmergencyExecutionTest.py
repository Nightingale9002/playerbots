#!/usr/bin/env python3
"""Compile real emergency selectors/executor against explicit world/DBC stubs.

This checks native admission wiring and preemption, not real spell hits or maps.
"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path, default=module / 'playerbot/strategy/DpsFsm.cpp')
parser.add_argument('--ai-source', type=Path, default=module / 'playerbot/PlayerbotAI.cpp')
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--negative-controls', action='store_true')
args = parser.parse_args()
fsm = args.source.read_text(encoding='utf-8-sig')
ai_source = args.ai_source.read_text(encoding='utf-8-sig')


def extract(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


mock = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "playerbot/strategy/EmergencyFsmPolicy.h"
namespace policy=ai::dpsfsm::policy;
using uint32=uint32_t; using uint8=uint8_t;
using AuraType=int; using SpellEffectIndex=int; using CurrentSpellTypes=int;
using SpellCastResult=int;
constexpr int MAX_EFFECT_INDEX=3, TYPEID_PLAYER=1, TYPEID_UNIT=2,
    SPELL_AURA_MOD_ROOT=1, SPELL_AURA_MOD_FEAR=2, SPELL_AURA_MOD_STUN=3,
    SPELL_AURA_MOD_CONFUSE=4, SPELL_AURA_MOD_SILENCE=5,
    SPELL_AURA_PERIODIC_DAMAGE=6, SPELL_AURA_PERIODIC_DAMAGE_PERCENT=7,
    SPELL_AURA_PERIODIC_LEECH=8, SPELL_EFFECT_APPLY_AURA=6,
    SPELL_EFFECT_INTERRUPT_CAST=2, EFFECT_INDEX_0=0, EFFECT_INDEX_2=2,
    UNIT_STAT_MELEE_ATTACKING=1, SPELLMOD_RADIUS=1, EFFECT_MASK_ALL=7, CHASE_MOTION_TYPE=1,
    CURRENT_GENERIC_SPELL=0, CURRENT_CHANNELED_SPELL=1, TRIGGERED_NONE=0,
    SPELL_EFFECT_HEAL=10, SPELL_AURA_PERIODIC_HEAL=8, SPELL_EFFECT_APPLY_AREA_AURA_PARTY=35,
    SPELL_EFFECT_HEAL_MAX_HEALTH=67, SPELL_EFFECT_HEAL_MECHANICAL=75, SPELL_EFFECT_HEAL_PCT=136,
    SPELL_EFFECT_APPLY_AREA_AURA_FRIEND=128, SPELL_EFFECT_APPLY_AREA_AURA_PET=119,
    SPELLFAMILY_PALADIN=10,
    SPELL_EFFECT_SCHOOL_DAMAGE=4, SPELL_EFFECT_WEAPON_DAMAGE=5,
    SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL=6, SPELL_EFFECT_NORMALIZED_WEAPON_DMG=7,
    SPELL_EFFECT_WEAPON_PERCENT_DAMAGE=8, DIST_CALC_NONE=0, CLASS_PALADIN=2,CLASS_DRUID=11,
    TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE=1, TARGET_UNIT_FRIEND_CHAIN_HEAL=2,
    TARGET_UNIT_CASTER=3, TARGET_UNIT_FRIEND=4,
    SPELL_CAST_OK=0, SPELL_FAILED_SPELL_IN_PROGRESS=1, SPELL_FAILED_NOT_READY=2,
    SPELL_STATE_CASTING=1, SPELL_STATE_CHANNELING=6, POWER_MANA=0, SPELL_AURA_MOD_SHAPESHIFT=10,SPELL_AURA_MOD_PACIFY_SILENCE=11;
struct SpellEntry {
    uint32 Id=1, EffectRadiusIndex[3]={10,0,0}, Effect[3]={SPELL_EFFECT_APPLY_AURA,0,0},
        EffectApplyAuraName[3]={SPELL_AURA_MOD_ROOT,0,0};
    uint32 EffectImplicitTargetA[3]={TARGET_UNIT_FRIEND,0,0};
    bool channel=false, heal=false, forbidden=false,area=false;
    uint32 castMs=0,rangeIndex=1,cost=0,SpellFamilyName=0,SpellIconID=0; int check=SPELL_CAST_OK;
};
struct Unit; struct Player; struct Spell; struct PlayerbotAI;
struct Targets {
    Unit* target=nullptr;
    void setUnitTarget(Unit* value){target=value;}
    Unit* getUnitTarget(){return target;}
};
struct Spell {
    SpellEntry const* m_spellInfo; Targets m_targets; bool interruptible=true;uint32 remaining=2000;
    Spell(Player*,SpellEntry const* entry,bool):m_spellInfo(entry){}
    bool CanBeInterrupted(){return interruptible;}
    int getState(){return SPELL_STATE_CASTING;}
    uint32 GetCastedTime(){return remaining;}
    int CheckCast(bool){return m_spellInfo->check;}
    static uint32 CalculatePowerCost(SpellEntry const* entry,Player*){return entry->cost;}
};
struct Unit {
    uint32 GetEntry(){return 0;}
    uint32 GetMapId(){return map;}
    int type=TYPEID_UNIT, map=1; bool alive=true, world=true, friendly=false,
        melee=true, casting=false, evade=false, immune=false, effectImmune=false,
        rooted=false, cc=false, dots=false, engaged=true, los=true, interruptible=true,threatHold=false,chasing=true,
        elite=false,rankedCeiling=false,admitted=true;
    float distance=1; Unit* victim=nullptr; std::set<Unit*> attackers;
    struct Combat {bool evade; bool IsInEvadeMode(){return evade;}};
    int GetTypeId(){return type;} bool IsAlive(){return alive;} bool IsInWorld(){return world;}
    bool IsInMap(Unit* u){return map==u->map;} Unit* GetVictim(){return victim;}
    std::set<Unit*>& getAttackers(){return attackers;}
    bool CanAttack(Unit* other){return !other->friendly;}
    bool hasUnitState(int){return melee;}
    bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){return casting;}
    bool IsInterruptible(){return interruptible;}
    Combat GetCombatManager(){return {evade};}
    Unit* GetMotionMaster(){return this;}int GetCurrentMovementGeneratorType(){return chasing?CHASE_MOTION_TYPE:0;}
    bool CanReachWithMeleeAttack(Unit*){return distance<=5;}
    bool IsWithinDistInMap(Unit* other,float radius){return other->distance<=radius;}
    bool IsWithinLOSInMap(Unit* other,bool){return other->los;}
    bool HasAuraType(int aura){return aura==SPELL_AURA_MOD_ROOT ? rooted : dots;}
    bool IsImmuneToSpell(SpellEntry const*,bool,int,Unit*){return immune;}
    bool IsImmuneToSpellEffect(SpellEntry const*,int,bool){return effectImmune;}
    bool HasBreakableByDamageCrowdControlAura(){return cc;}
    uint32 GetGUIDLow(){return 1;}
    const char* GetName(){return "fixture";}
    float GetDistance(float,float,float,int){return distance*distance;}
    float GetCombatReach(){return 0;}float GetCollisionHeight(){return 1;}
    bool IsWithinLOS(float,float,float,bool){return los;}
};
struct GroupReference {Player* player=nullptr;GroupReference* after=nullptr;Player* getSource(){return player;}GroupReference* next(){return after;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
using Pet=Unit;
struct Player : Unit {
    Player(){type=TYPEID_PLAYER;friendly=true;}
    Group* group=nullptr;Pet* pet=nullptr;Spell* casts[2]={};
    bool ready=true,gcd=false,moving=false,aura=false;int cancels=0,spline=77,classId=8,form=0;
    uint32 mana=1000;
    Group* GetGroup(){return group;}Pet* GetPet(){return pet;}
    template<class T>void ApplySpellMod(uint32,int,T&,bool){}
    bool HasGCD(SpellEntry const*){return gcd;}bool IsMoving(){return moving;}
    Spell* GetCurrentSpell(int slot){return casts[slot];}
    void InterruptNonMeleeSpells(bool){++cancels;casts[0]=casts[1]=nullptr;casting=false;}
    void InterruptSpell(int slot,bool){++cancels;casts[slot]=nullptr;casting=false;}
    float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
    int getClass(){return classId;}uint32 GetPower(int){return mana;}
    bool HasAura(uint32){return aura;}int GetShapeshiftForm(){return form;}
    void RemoveSpellsCausingAura(int){form=0;}
    PlayerbotAI* GetPlayerbotAI();
    const char* GetName(){return "fixture";}int GetObjectGuid(){return 1;}
};
struct Event {};
struct Action {Unit* target=nullptr;bool useful=true,possible=true;bool* issued=nullptr;
    Unit* GetTarget(){return target;}bool isUseful(){return useful;}bool isPossible(){return possible;}
    bool Execute(Event&){*issued=true;return true;}};
struct Value {uint32 id=1;uint32 Get(){return id;}};
struct Context {Action action;Value value;
    Action* GetAction(char const*){return &action;}
    template<class T>Value* GetValue(char const*,std::string const&){return &value;}};
struct PlayerbotAI {
    static bool PullAdmissionTraceEnabled(){return false;}
    Player* bot;Context context;Context* aiObjectContext=&context;
    bool issued=false,canCast=true;int castCheck=SPELL_CAST_OK;
    Player* GetBot(){return bot;}bool SkillIssuedThisTick(){return issued;}
    Context* GetAiObjectContext(){return &context;}
    bool CanCastSpell(uint32,Unit*,int,bool,void*,bool,bool,bool,int* result){*result=castCheck;return canCast;}
    bool IsInterruptableSpellCasting(Unit*,std::string);
    bool IsInterruptableSpellCasting(Unit*,uint32,uint8=EFFECT_MASK_ALL);
    static PlayerbotAI* active;static void RecordSpellCast(int,uint32){active->issued=true;}
    static bool IsHealSpell(SpellEntry const*);
    static bool IsTank(Player*){return false;}
    static bool IsHeal(Player*){return true;}
    bool HasAura(char const*,Player* target){return target->aura;}
};
PlayerbotAI* PlayerbotAI::active=nullptr;
PlayerbotAI* Player::GetPlayerbotAI(){return PlayerbotAI::active;}
struct Snapshot {Player* bot;bool casting=false;};
enum class State {Emergency,Raid};
enum class TickResult {Acted,Decline};
enum class Spec {Unknown,Restoration,Holy};
struct BotMem {int castCount=0;uint32 lastCastId=0;std::map<uint32,time_t> lastOk;
    bool castThisTick=false;uint32 channelCheckAt=0,hotNsUsed=0,hotTgt=0;
    Spec spec=Spec::Unknown;
    State state=State::Emergency;
    struct Pending {bool active=true,opening=true;}healPending;};
struct WorldTimer {static uint32 getMSTime(){return 5000;}
    static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Facade {std::map<uint32,SpellEntry> entries;
    SpellEntry const* LookupSpellInfo(uint32 id){auto i=entries.find(id);return i==entries.end()?nullptr:&i->second;}}sServerFacade;
struct RadiusStore {float LookupEntry(uint32 radius){return float(radius);}}sSpellRadiusStore;
struct RangeStore {float LookupEntry(uint32){return 40;}}sSpellRangeStore;
float GetSpellMaxRange(float range){return range;}
float GetSpellRadius(float radius){return radius;}
uint32 GetSpellCastTime(SpellEntry const* entry,Player*,Spell*){return entry->castMs;}
bool IsChanneledSpell(SpellEntry const* entry){return entry->channel;}
bool Ready(Player* bot,uint32 id){return id && bot->ready;}
bool selfCastResult=true;
std::vector<std::string> selfCastAttempts;
bool TryCastSelf(PlayerbotAI* ai,BotMem* memory,Snapshot&,char const* name){
    selfCastAttempts.push_back(name);
    if(selfCastResult){ai->issued=true;memory->castThisTick=true;}
    return selfCastResult;
}
uint32 SpellId(PlayerbotAI* ai,Player*,BotMem*,char const* name,bool){
    if(std::string(name)=="shield")return 3;
    if(std::string(name)=="flash")return 4;
    if(std::string(name)=="ns")return sServerFacade.entries.count(5)?5:0;
    if(std::string(name)=="divine favor")return 6;
    return ai->context.value.id;}
bool areaAllowed=true,healAllowed=true,healingPaused=false,interruptAllowed=true,reservationAllowed=true;
int nativeResult=SPELL_CAST_OK,nativeCasts=0;
struct Config {bool simMode=false;}sPlayerbotAIConfig;
SpellCastResult FsmCast(Player*,char const*,Unit*,uint32,uint32){++nativeCasts;return nativeResult;}
struct Log {template<class... T>void outError(const char*,T...){}}sLog;
namespace ai {
namespace targetadmission {
bool Allows(Unit*,SpellEntry const*,Unit* target,uint8,bool,Unit* =nullptr){return target->admitted;}}
namespace interrupts {bool AllowsSpellUse(PlayerbotAI*,uint32,Unit*){return reservationAllowed;}}
namespace janalai {bool DamageTargetCollected(Player*,Unit*){return true;}}
namespace akilzon {bool ProtectedGauntletAoe(Player*,Unit*){return false;}}
namespace nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace dpsfsm {bool CanStartDamageArea(Player*,SpellEntry const*,Unit*){return areaAllowed;}
bool IsForbiddenRankOneHeal(uint32 id){return sServerFacade.LookupSpellInfo(id)->forbidden;}
bool SkipEngine(uint32){return false;}}
namespace bosshealing {bool Allows(Player*,Player*,Unit*,SpellEntry const*,int){return healAllowed;}}
namespace spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit* u){return !u->immune;}}
namespace encountertactics {bool InterruptAllowed(Unit*){return interruptAllowed;}
bool InterruptWindowOpen(Unit*){return interruptAllowed;}
bool InterruptPriorityAllowed(Unit*){return true;}}
// Native party arbitration and rank selection are exercised by InterruptCoordinationTest.py.
namespace partycontrol {enum {StopsCast=1};
uint32 Effects(SpellEntry const*){return StopsCast;}
bool Pending(Player*,Unit*,Unit*,uint32){return false;}}
}
namespace encountertactics=ai::encountertactics;
namespace dpsfsm=ai::dpsfsm;
namespace janalai=ai::janalai;
using ai::dpsfsm::IsForbiddenRankOneHeal;
namespace healingpause {bool RestoresHealth(SpellEntry const* s){return s->heal;}bool Active(PlayerbotAI*){return healingPaused;}}
namespace kaelthas {bool MovingForCast(Player* bot){return bot->moving;}}
bool hazardActive=false,castCoverActive=false;
namespace partypos {bool EngagedByParty(Player*,Unit* unit){return unit->engaged;}
bool SafeFromHazards(Player*,float,float){return true;}
bool CastCoverActive(Player*){return castCoverActive;}}
namespace aurahazard {bool Active(Player*){return hazardActive;}}
bool pendingEmergency=true;
bool HasPendingEmergencyHeal(PlayerbotAI*){return pendingEmergency;}
bool partyCombat=true;
bool PartyInCombat(Player*,bool){return partyCombat;}
// Shadow periodic-damage timing is covered by ShadowDotTimingTest.py.
bool ShadowChannelDotDue(PlayerbotAI*,BotMem*,Player*,Spell*){return false;}
// Mage replacement is covered with the actual footprint by GlobalAreaThreatFsmTest.py.
bool UpgradeBlizzardChannel(PlayerbotAI*,BotMem*,Player*,Spell*){return false;}
// Encounter readiness and threat classification remain explicit fixture seams.
constexpr uint32 NPC_HATCHLING=23598;
bool JanalaiAoeReady(Player*){return true;}
bool JanalaiDamageReady(Player*,Unit*){return true;}
struct AttackAction {
    static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* u,SpellEntry const*){return u->threatHold;}
    static bool IsEliteThreatTarget(Unit* u){return u->elite;}
    static bool UsesRankedTankCeiling(Unit* u,Player*){return u->rankedCeiling;}
    static bool IsDamageArea(SpellEntry const* spell){return spell->area&&!spell->heal;}
};
namespace creaturecombat {struct Rule {bool Enabled(){return false;}};Rule GetThreatRule(uint32,uint32){return {};}}
namespace targetpolicy {bool IgnoresAoe(int mode){return mode!=0;}}
struct PossibleAttackTargetsValue {static bool AllowsTarget(Unit*,Player*){return true;}static int IgnoreModeOf(Unit*){return 0;}};
bool AdmittedAreaCast(Player*,Spell*,Unit*){return areaAllowed;}
struct SpellTargetMgr {static float GetJumpRadius(uint32){return 10;}};
struct SpellManager {uint32 GetFirstSpellInChain(uint32 id){
    return id==8918||id==9862||id==9863||id==26983?740:id;
}}sSpellMgr;
bool IsPositiveSpell(uint32){return false;}
bool IsAreaOfEffectSpell(SpellEntry const* s){return s->area;}
bool HasPersistentAuraEffect(SpellEntry const*){return false;}
bool IsSpellHaveEffect(SpellEntry const* s,int effect){return std::find(s->Effect,s->Effect+3,uint32(effect))!=s->Effect+3;}
namespace ai::targetadmission {bool IsReservedOpening(Player*,Player*,SpellEntry const*,Unit*){return false;}}
using UnitList=std::list<Unit*>;
namespace ai::healcast {
std::list<Unit*> party;
float lastRadius=0;
float PartyRadius(Player*,SpellEntry const*,int){return 30;}
void PartyTargets(Player*,SpellEntry const*,float radius,UnitList& out){lastRadius=radius;out=party;}
void ChainTargets(Player*,SpellEntry const*,int,Unit* first,UnitList& out){out.push_back(first);}
}
namespace encounterposition {namespace mechanics {constexpr uint32 ZulAmanMapId=568;}}
struct HealTgt {Unit* u=nullptr;float hpPct=100;uint32 hp=1000;float rate=0;
    uint32 maxHp=1000;bool tank=false;bool priorityTank=false;
    float emergencyHp=35;bool rescuePriority=false;};
struct HealCfg {char const* shield="shield";char const* flashHeal="flash";
    char const* instantHeal=nullptr;char const* finisher=nullptr;char const* bigCdHeal=nullptr;
    char const* filler=nullptr;char const* hotFill=nullptr;char const* bigHeal=nullptr;
    char const* bigCdInstant=nullptr;char const* groupChannel=nullptr;int formId=0;bool hotModel=false;};
double TP(BotMem*,char const*,double value){return value;}
Unit* rescued=nullptr;std::string rescueSpell;
bool HealCastNamed(PlayerbotAI* ai,BotMem*,Snapshot&,char const* name,HealTgt const& patient,State){
    rescued=patient.u;rescueSpell=name;ai->issued=true;return true;}
int channelAuraLeft=0;
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const*,Player*){return channelAuraLeft;}
namespace MaNGOS {
struct AnyUnitInObjectRangeCheck{AnyUnitInObjectRangeCheck(Player*,float){}};
template<class T>struct UnitListSearcher {std::list<Unit*>& units;UnitListSearcher(std::list<Unit*>& u,T&):units(u){}};
}
std::vector<Unit*> nearby;
namespace Cell {template<class T>void VisitAllObjects(Player*,T& out,float){out.units.insert(out.units.end(),nearby.begin(),nearby.end());}}
'''
functions = ''.join(extract(fsm, marker) for marker in (
    '    static unsigned HealTriagePriority(',
    '    static float EmergencyRadius(', '    static bool EmergencyPartyMember(',
    '    static std::set<Unit*> EmergencyEnemies(', '    static bool EmergencyMeleePursuit(',
    '    static bool EmergencyControlAffects(', '    static bool EmergencyNovaPressure(',
    '    bool FsmAreaCanAffect(',
    '    static bool EmergencySpellReady(', '    static bool EmergencyCast(',
    '    static bool HealEmergencyCooldown(',
    '    static bool EmergencyFearSafe(', '    static bool HealCastCovers(',
    '    static bool HealRescueOther(', '    static bool TickChannelReeval(',
    '    static bool PrepareHealingChannel(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 id, bool& acted)\n'))
interrupt = extract(ai_source, 'bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, std::string')
interrupt += extract(ai_source, 'bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, uint32')
classification = extract(ai_source, 'bool PlayerbotAI::IsHealSpell(const SpellEntry* spell)')
candidate = extract(fsm, '            if (cfg->groupChannel && PartyInCombat(bot, false))')
candidate = '''TickResult TranquilityCandidate(PlayerbotAI* ai,BotMem* m,Snapshot& s,HealCfg const* cfg,
    std::vector<HealTgt> const& sorted,double raidPct){
    Player* bot=s.bot;
    HealTgt const* lowest=sorted.empty()?nullptr:&sorted.front();
''' + candidate + '\nreturn TickResult::Decline;\n}\n'
driver = r'''
int main(){
    Player bot,ally;Unit enemy,pet;PlayerbotAI ai;ai.bot=&bot;PlayerbotAI::active=&ai;
    ai.context.action.issued=&ai.issued;ai.context.action.target=&bot;
    GroupReference ref{&ally,nullptr};Group group{&ref};bot.group=&group;ally.pet=&pet;
    enemy.victim=&ally;ally.attackers.insert(&enemy);
    sServerFacade.entries[1]=SpellEntry{};
    auto& nova=sServerFacade.entries[1];
    assert(EmergencyNovaPressure(&bot,&nova)); // Healthy mage saves ally from melee pursuit.
    enemy.distance=10.01f;assert(!EmergencyNovaPressure(&bot,&nova));
    enemy.distance=10;assert(EmergencyNovaPressure(&bot,&nova));
    enemy.effectImmune=true;assert(!EmergencyNovaPressure(&bot,&nova));enemy.effectImmune=false;
    enemy.immune=true;assert(!EmergencyNovaPressure(&bot,&nova));enemy.immune=false;
    enemy.rooted=true;assert(!EmergencyNovaPressure(&bot,&nova));enemy.rooted=false;
    enemy.los=false;assert(!EmergencyNovaPressure(&bot,&nova));enemy.los=true;
    enemy.casting=true;assert(!EmergencyNovaPressure(&bot,&nova));enemy.casting=false;
    enemy.melee=false;assert(!EmergencyNovaPressure(&bot,&nova));enemy.melee=true;
    enemy.chasing=false;assert(!EmergencyNovaPressure(&bot,&nova));enemy.distance=4;
    assert(EmergencyNovaPressure(&bot,&nova));enemy.chasing=true;enemy.distance=10;
    enemy.map=2;assert(!EmergencyNovaPressure(&bot,&nova));enemy.map=1;
    enemy.alive=false;assert(!EmergencyNovaPressure(&bot,&nova));enemy.alive=true;
    enemy.victim=&pet;assert(EmergencyNovaPressure(&bot,&nova));
    Unit outsider;enemy.victim=&outsider;assert(!EmergencyNovaPressure(&bot,&nova));enemy.victim=&ally;
    nova.area=true;nova.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;nearby={&enemy};enemy.threatHold=true;
    assert(!FsmAreaCanAffect(&bot,&nova,0,0,0));
    assert(FsmAreaCanAffect(&bot,&nova,0,0,0,true,nullptr,true)); // One pursuer, ignore tank threat.
    enemy.threatHold=false;assert(!FsmAreaCanAffect(&bot,&nova,0,0,0)); // Ordinary AoE still needs a pack.
    enemy.cc=true;assert(!FsmAreaCanAffect(&bot,&nova,0,0,0,true,nullptr,true));enemy.cc=false;
    Unit untouched;untouched.engaged=false;untouched.victim=nullptr;nearby.push_back(&untouched);
    assert(!FsmAreaCanAffect(&bot,&nova,0,0,0,true,nullptr,true));nearby={&enemy};
    nova.area=false;nova.Effect[0]=SPELL_EFFECT_APPLY_AURA;

    SpellEntry fear=nova;fear.EffectApplyAuraName[0]=SPELL_AURA_MOD_FEAR;
    sServerFacade.entries[2]=fear;ai.context.value.id=2;
    enemy.casting=true;
    assert(ai.IsInterruptableSpellCasting(&enemy,"psychic scream"));
    enemy.effectImmune=true;assert(!ai.IsInterruptableSpellCasting(&enemy,"psychic scream"));enemy.effectImmune=false;
    interruptAllowed=false;assert(!ai.IsInterruptableSpellCasting(&enemy,"psychic scream"));interruptAllowed=true;
    nearby={&enemy};enemy.admitted=false;
    assert(!EmergencyFearSafe(&ai,&bot,&fear,"psychic scream"));enemy.admitted=true;
    enemy.dots=true;
    assert(EmergencyFearSafe(&ai,&bot,&fear,"psychic scream")); // DoT does not hide an interrupt.
    enemy.casting=false;assert(!EmergencyFearSafe(&ai,&bot,&fear,"psychic scream"));enemy.dots=false;
    assert(EmergencyFearSafe(&ai,&bot,&fear,"psychic scream"));
    Unit idle;idle.engaged=false;nearby.push_back(&idle);
    assert(!EmergencyFearSafe(&ai,&bot,&fear,"psychic scream"));nearby={&enemy};
    enemy.cc=true;assert(!EmergencyFearSafe(&ai,&bot,&fear,"psychic scream"));enemy.cc=false;

    BotMem memory;Snapshot snapshot{&bot};ai.context.value.id=1;
    Spell current(&bot,&nova,false);bot.casts[0]=&current;bot.casting=true;bot.moving=true;
    bot.ready=false;assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    bot.ready=true;bot.gcd=true;assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    bot.gcd=false;areaAllowed=false;assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    areaAllowed=true;nova.check=SPELL_FAILED_NOT_READY;
    assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    nova.check=SPELL_CAST_OK;current.interruptible=false;
    assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    current.interruptible=true;bot.admitted=false;
    assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    bot.admitted=true;reservationAllowed=false;
    assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(bot.cancels==0);
    reservationAllowed=true;
    assert(EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));
    assert(bot.cancels==1 && bot.moving && bot.spline==77 && nativeCasts==1);
    assert(ai.issued && memory.castThisTick && !memory.healPending.active);
    assert(!EmergencyCast(&ai,&memory,snapshot,"frost nova",&bot,true,true));assert(nativeCasts==1);
    ai.issued=false;nova.castMs=1500;
    assert(!EmergencySpellReady(&ai,&bot,1,&enemy,true));
    assert(!EmergencySpellReady(&ai,&bot,1,&enemy,false)); // Moving hard cast cannot steal escape movement.
    bot.moving=false;assert(EmergencySpellReady(&ai,&bot,1,&enemy,false));nova.castMs=0;
    nova.heal=true;healAllowed=false;assert(!EmergencySpellReady(&ai,&bot,1,&ally,true));healAllowed=true;
    healingPaused=true;assert(!EmergencySpellReady(&ai,&bot,1,&ally,true));healingPaused=false;
    nova.forbidden=true;assert(!EmergencySpellReady(&ai,&bot,1,&ally,true));nova.forbidden=false;
    SpellEntry shield;shield.heal=true;shield.EffectApplyAuraName[0]=0;
    sServerFacade.entries[3]=shield;auto flash=shield;flash.castMs=1500;sServerFacade.entries[4]=flash;
    SpellEntry direct=shield;direct.Effect[0]=SPELL_EFFECT_HEAL;
    Spell slow(&bot,&direct,false);slow.m_targets.setUnitTarget(&bot);
    bot.casts[0]=&slow;bot.casting=true;bot.ready=true;bot.moving=false;
    std::vector<HealTgt> patients={{&bot,80,8000,100},{&ally,10,1000,1000}};
    HealCfg config;
    int const cancelledBefore=bot.cancels;
    assert(HealRescueOther(&ai,&memory,snapshot,&config,patients));
    assert(bot.cancels==cancelledBefore+1 && rescued==&ally && rescueSpell=="shield");
    ai.issued=false;bot.casts[0]=&slow;bot.casting=true;rescued=nullptr;
    slow.m_targets.setUnitTarget(&ally);
    assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients)); // Already healing the dying ally.
    slow.m_targets.setUnitTarget(&bot);slow.remaining=100;
    assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients)); // Useful heal is about to land.
    slow.remaining=2000;bot.ready=false;
    assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients)); // No ready replacement: never cancel.
    bot.ready=true;patients[0].hp=500;patients[0].hpPct=5;patients[0].rate=1000;
    assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients)); // Current patient is more endangered.
    patients[0]={&bot,80,8000,100};direct.EffectImplicitTargetA[0]=TARGET_ENUM_UNITS_PARTY_WITHIN_CASTER_RANGE;
    ai::healcast::party={&bot,&ally};
    assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients)); // Group cast already covers the ally.
    bot.casts[0]=nullptr;bot.casts[1]=&slow;bot.casting=true;memory.channelCheckAt=0;
    assert(!TickChannelReeval(&ai,&memory)); // A low recipient cannot cancel an existing healing channel.
    direct.heal=false;direct.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;memory.channelCheckAt=0;
    assert(TickChannelReeval(&ai,&memory)); // Offensive channel still yields to an emergency heal.
    bot.casts[1]=&slow;memory.channelCheckAt=0;pendingEmergency=false;
    assert(!TickChannelReeval(&ai,&memory));
    // Real Tranquility parent effects: party aura plus periodic trigger, not a direct heal.
    int tranquilityChecks=0;
    auto resetChannel=[&](Spell& channel){bot.casts[0]=nullptr;bot.casts[1]=&channel;bot.casting=true;
        memory.channelCheckAt=0;pendingEmergency=true;hazardActive=castCoverActive=false;ai.issued=false;};
    for(uint32 id:{740u,8918u,9862u,9863u,26983u}){
        SpellEntry tranquility;tranquility.Id=id;tranquility.channel=true;tranquility.SpellFamilyName=7;
        tranquility.Effect[0]=SPELL_EFFECT_APPLY_AREA_AURA_PARTY;
        tranquility.Effect[1]=SPELL_EFFECT_APPLY_AURA;
        tranquility.EffectApplyAuraName[0]=4;tranquility.EffectApplyAuraName[1]=23;
        tranquility.EffectRadiusIndex[0]=30;
        Spell channel(&bot,&tranquility,false);channel.m_targets.setUnitTarget(&bot);
        ai::healcast::party={&bot,&ally};resetChannel(channel);
        assert(!PlayerbotAI::IsHealSpell(&tranquility));++tranquilityChecks;
        assert(HealCastCovers(&bot,&channel,&bot)&&HealCastCovers(&bot,&channel,&ally));++tranquilityChecks;
        assert(!TickChannelReeval(&ai,&memory)&&bot.casts[1]==&channel);++tranquilityChecks;
        assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients));++tranquilityChecks;
        resetChannel(channel);hazardActive=true;
        assert(TickChannelReeval(&ai,&memory)&&!bot.casts[1]);++tranquilityChecks;
        resetChannel(channel);castCoverActive=true;
        assert(TickChannelReeval(&ai,&memory)&&!bot.casts[1]);++tranquilityChecks;
        resetChannel(channel);bot.alive=false;
        assert(TickChannelReeval(&ai,&memory)&&!bot.casts[1]);++tranquilityChecks;bot.alive=true;
        resetChannel(channel);ai::healcast::party={&bot};bot.ready=false;
        assert(!HealRescueOther(&ai,&memory,snapshot,&config,patients));++tranquilityChecks;
        bot.ready=true;rescued=nullptr;
        assert(HealRescueOther(&ai,&memory,snapshot,&config,patients)&&rescued==&ally);++tranquilityChecks;
    }
    std::cout<<"Tranquility real classification/channel coverage: checks="<<tranquilityChecks<<" failures=0\n";
    int protectionChecks=0;
    bot.classId=CLASS_DRUID;memory.spec=Spec::Restoration;bot.aura=false;bot.ready=true;
    for(uint32 id:{740u,8918u,9862u,9863u,26983u}){
        bool acted=true;selfCastAttempts.clear();selfCastResult=true;ai.issued=false;memory.castThisTick=false;
        assert(!PrepareHealingChannel(&ai,&memory,snapshot,id,acted));++protectionChecks;
        assert(acted&&ai.issued&&memory.castThisTick&&selfCastAttempts==std::vector<std::string>{"barkskin"});++protectionChecks;
        // The native aura acknowledgement, rather than an attempted cast, unlocks the channel.
        bot.aura=true;acted=true;selfCastAttempts.clear();
        assert(PrepareHealingChannel(&ai,&memory,snapshot,id,acted)&&!acted&&selfCastAttempts.empty());++protectionChecks;
        bot.aura=false;selfCastResult=false;acted=true;ai.issued=false;memory.castThisTick=false;
        assert(!PrepareHealingChannel(&ai,&memory,snapshot,id,acted)&&!acted&&!ai.issued&&!memory.castThisTick);++protectionChecks;
        bot.ready=false;acted=true;selfCastAttempts.clear();selfCastResult=true;
        assert(!PrepareHealingChannel(&ai,&memory,snapshot,id,acted)&&!acted&&selfCastAttempts.empty());++protectionChecks;
        bot.ready=true;
    }
    bool acted=true;selfCastAttempts.clear();
    assert(PrepareHealingChannel(&ai,&memory,snapshot,4,acted)&&!acted&&selfCastAttempts.empty());++protectionChecks;
    memory.spec=Spec::Holy;acted=true;
    assert(PrepareHealingChannel(&ai,&memory,snapshot,740,acted)&&!acted&&selfCastAttempts.empty());++protectionChecks;
    memory.spec=Spec::Restoration;bot.classId=8;acted=true;
    assert(PrepareHealingChannel(&ai,&memory,snapshot,740,acted)&&!acted&&selfCastAttempts.empty());++protectionChecks;
    std::cout<<"Tranquility Barkskin prerequisite: checks="<<protectionChecks<<" failures=0\n";
    int candidateChecks=0;
    Player extraA,extraB,extraC;
    std::vector<HealTgt> candidates={{&bot,50},{&ally,50},{&extraA,50},{&extraB,50},{&extraC,50}};
    HealCfg candidateCfg;candidateCfg.groupChannel="tranquility";candidateCfg.formId=2;
    SpellEntry learned;learned.Id=740;learned.Effect[0]=SPELL_EFFECT_APPLY_AREA_AURA_PARTY;
    learned.EffectRadiusIndex[0]=30;sServerFacade.entries[740]=learned;ai.context.value.id=740;
    bot.form=2;partyCombat=false;ai::healcast::party={&bot,&ally,&extraA,&extraB,&extraC};rescued=nullptr;
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    partyCombat=true;ai::healcast::party={&bot,&ally,&extraA};
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    ai::healcast::party={&bot,&ally,&extraA,&extraB};
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Acted&&rescued);++candidateChecks;
    assert(ai::healcast::lastRadius==30);++candidateChecks;
    rescued=nullptr;candidates[3].hpPct=75;
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    candidates[3].hpPct=50;bot.form=0;
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    bot.form=2;channelAuraLeft=1;
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    channelAuraLeft=0;ai.context.value.id=999;
    assert(TranquilityCandidate(&ai,&memory,snapshot,&candidateCfg,candidates,80)==TickResult::Decline&&!rescued);++candidateChecks;
    ai.context.value.id=1;
    std::cout<<"Tranquility production candidate block: checks="<<candidateChecks<<" failures=0\n";
    bot.casts[0]=bot.casts[1]=nullptr;bot.casting=false;ai.issued=false;bot.moving=true;
    config.bigCdInstant="ns";config.bigCdHeal="flash";config.formId=2;bot.form=2;
    assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true)); // Unlearned NS preserves tree form.
    sServerFacade.entries[5]=SpellEntry{};sServerFacade.entries[6]=SpellEntry{};
    sServerFacade.entries[4].cost=250;bot.mana=10;
    assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true)); // Unaffordable heal preserves tree form.
    bot.mana=1000;slow.interruptible=false;bot.casts[0]=&slow;bot.casting=true;
    assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    slow.interruptible=true;
    partyCombat=false;
    int const recoveryCancels=bot.cancels;
    for(bool instantOnly:{false,true})
        assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],instantOnly));
    assert(bot.form==2 && bot.cancels==recoveryCancels && !ai.issued);
    partyCombat=true;
    assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    patients[1].tank=true; // NS combinations are reserved for tank rescue.
    assert(HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    assert(bot.form==0 && bot.moving && bot.spline==77 && !memory.healPending.active);
    assert(HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    assert(memory.lastCastId==5 && ai.issued && bot.moving); // The ready NS buff preempts without stealing movement.
    bot.aura=true;ai.issued=false;rescued=nullptr;config.hotModel=true;
    assert(HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    assert(rescued==&ally && rescueSpell=="flash");
    assert(memory.hotNsUsed==1 && memory.hotTgt==ally.GetGUIDLow());
    bot.classId=CLASS_PALADIN;bot.aura=false;ai.issued=false;
    config.bigCdInstant=nullptr;config.instantHeal="shield";
    partyCombat=false;
    for(bool instantOnly:{false,true})
        assert(!HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],instantOnly));
    assert(!ai.issued);
    partyCombat=true;
    assert(HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    assert(memory.lastCastId==6 && bot.moving); // Divine Favor requires a ready follow-up heal.
    bot.aura=true;ai.issued=false;rescued=nullptr;
    assert(HealEmergencyCooldown(&ai,&memory,snapshot,&config,patients[1],true));
    assert(rescued==&ally && rescueSpell=="shield");
    ai.issued=false;bot.casts[0]=bot.casts[1]=nullptr;bot.casting=false;bot.moving=false;
    nativeResult=SPELL_FAILED_NOT_READY;BotMem rejectedMemory;Snapshot rejectedSnapshot{&bot};ai.context.value.id=1;
    assert(!EmergencyCast(&ai,&rejectedMemory,rejectedSnapshot,"frost nova",&bot,true,true));
    assert(!ai.issued&&!rejectedMemory.castThisTick&&rejectedMemory.castCount==0&&rejectedMemory.lastOk.empty());
    nativeResult=SPELL_CAST_OK;
    std::cout<<"Emergency native-source fixture: pursuit, immunity, ally/pet rescue, fear interrupts, preemption, movement and cross-target healing passed\n";
}
'''
def run_fixture(output, production, channel_candidate=candidate):
    output.mkdir(parents=True, exist_ok=True)
    source = output / 'fixture.cpp'
    source.write_text(mock + classification + interrupt + production + channel_candidate + driver, encoding='utf-8')
    exe = output / 'fixture'
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
               '-fsanitize=address,undefined', '-fno-pie', '-no-pie', f'-I{module}', str(source), '-o', str(exe)]
    built = subprocess.run(command, text=True, capture_output=True, timeout=90)
    (output / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    if built.returncode:
        return {'compiled': False, 'returncode': built.returncode, 'output': built.stdout + built.stderr}
    ran = subprocess.run([str(exe)], text=True, capture_output=True, timeout=20)
    (output / 'result.log').write_text(ran.stdout + ran.stderr, encoding='utf-8')
    return {'compiled': True, 'returncode': ran.returncode, 'output': ran.stdout + ran.stderr}


def run(output):
    report = {'source': str(args.source), 'source_sha256': hashlib.sha256(fsm.encode()).hexdigest(),
              'ai_source': str(args.ai_source), 'ai_source_sha256': hashlib.sha256(ai_source.encode()).hexdigest(),
              'baseline': run_fixture(output / 'baseline', functions), 'negative_controls': {},
              'limits': ['Complete production IsHealSpell, HealCastCovers, HealRescueOther, TickChannelReeval and PrepareHealingChannel execute.',
                         'The production Tranquility candidate conditional block executes inside an explicit thin wrapper; the rest of TickHealHot is outside that wrapper.',
                         'Party membership/coverage list, native world/spell readiness and emergency-patient state are explicit seams.',
                         'ShadowChannelDotDue is explicitly false here; ShadowDotTimingTest covers its production behavior.',
                         'No game server, native spell hits, first tick or navigation simulation.']}
    if args.negative_controls and report['baseline']['returncode'] == 0:
        old = '            && !HealCastCovers(bot, ch, bot)\n'
        assert functions.count(old) == 1
        result = run_fixture(output / 'old_tranquility_channel_break', functions.replace(old, '', 1))
        result['rejected'] = result['compiled'] and result['returncode'] != 0
        report['negative_controls']['old_tranquility_channel_break'] = result
        old = 'if (IsChanneledSpell(entry) && sSpellMgr.GetFirstSpellInChain(entry->Id) == 740)'
        assert functions.count(old) == 1
        result = run_fixture(output / 'missing_tranquility_coverage', functions.replace(old, 'if (false)', 1))
        result['rejected'] = result['compiled'] and result['returncode'] != 0
        report['negative_controls']['missing_tranquility_coverage'] = result
        helper = extract(functions, '    static bool PrepareHealingChannel(')
        old = '        return false;'
        assert helper.count(old) == 1
        changed = functions.replace(helper, helper.replace(old, '        return true;', 1), 1)
        result = run_fixture(output / 'channel_without_barkskin_acknowledgement', changed)
        result['rejected'] = result['compiled'] and result['returncode'] != 0
        report['negative_controls']['channel_without_barkskin_acknowledgement'] = result
        old = 'cfg->groupChannel && PartyInCombat(bot, false)'
        assert candidate.count(old) == 1
        result = run_fixture(output / 'old_noncombat_tranquility_candidate', functions,
                             candidate.replace(old, 'cfg->groupChannel', 1))
        result['rejected'] = result['compiled'] and result['returncode'] != 0
        report['negative_controls']['old_noncombat_tranquility_candidate'] = result
        old = '&& std::find(recipients.begin(), recipients.end(), h.u) != recipients.end()'
        assert candidate.count(old) == 1
        result = run_fixture(output / 'old_whole_raid_tranquility_count', functions, candidate.replace(old, '', 1))
        result['rejected'] = result['compiled'] and result['returncode'] != 0
        report['negative_controls']['old_whole_raid_tranquility_count'] = result
    checked = extract(fsm, '    bool CastChecked(') if '    bool CastChecked(' in fsm else extract(fsm, '    static bool CastChecked(')
    named = extract(fsm, '    static bool HealCastNamed(')
    support = extract(fsm, '    static bool TryVexallusOverloadSupport(')
    report['static_checks'] = {
        'ordinary_cast_uses_protection': 'PrepareHealingChannel(ai, m, s, id,' in checked,
        'named_heal_protects_before_pending': named.index('PrepareHealingChannel(') < named.index('HealPending& p'),
        'vexallus_support_uses_protection': 'PrepareHealingChannel(ai, m, preparation, id,' in support,
    }
    report['sources_unchanged'] = (fsm == args.source.read_text(encoding='utf-8-sig')
                                  and ai_source == args.ai_source.read_text(encoding='utf-8-sig'))
    report['passed'] = (report['baseline']['returncode'] == 0 and report['sources_unchanged'] and all(report['static_checks'].values())
                        and all(item['rejected'] for item in report['negative_controls'].values()))
    (output / 'results.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'passed': report['passed'], 'baseline': report['baseline']['output'].strip(),
                      'negative_controls': {name: item['rejected'] for name,item in report['negative_controls'].items()},
                      'report': str(output / 'results.json')}, indent=2))
    return 0 if report['passed'] else 1


if args.output_dir:
    raise SystemExit(run(args.output_dir))
with tempfile.TemporaryDirectory(prefix='emergency-execution-') as temporary:
    raise SystemExit(run(Path(temporary)))
