#!/usr/bin/env python3
"""Run extracted manual-opening gates and native resolved-target propagation.

Controlled world/navigation/encounter interfaces replace the engine. CheckCast
uses selected verbatim startup, LOS, creature-type, range and power branches;
this is not a complete server build or a native spell/DBC replay.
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
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='manual-opening-admission-'))
    out.mkdir(parents=True, exist_ok=True)
    manifest = []

    def read(path):
        return (root / path).read_text(encoding='utf-8-sig')

    def take(path, marker):
        value = block(read(path), marker)
        manifest.append({'file': path, 'symbol': marker, 'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    core = '../../game/'
    admission_path = 'playerbot/TargetCastAdmission.h'
    fsm_path = 'playerbot/strategy/DpsFsm.cpp'
    native = read(core + 'Spells/Spell.cpp')
    cast = block(native, 'SpellCastResult Spell::CheckCast(bool strict)')
    assert cast.index('BotCastGateProvider()') < cast.index('IsSpellReady(') < cast.index('HasGCD(')
    assert cast.index('BotCastGateProvider()') < cast.index('CheckRange(strict)') < cast.index('CheckPower(strict)')
    assert 'IsManualOpening' not in cast
    assert 'Spell::BotTargetGateProvider() = &ai::targetadmission::Allows;' in read('playerbot/PlayerbotAI.cpp')
    assert 'bool (*)(Unit*, SpellEntry const*, Unit*, uint8, bool, Unit*)' in read(core + 'Spells/Spell.h')
    assert 'CanExecutePreparedPull' not in take(admission_path, '    inline bool IsManualOpening(')

    enums = '\n'.join(take(path, marker) + ';' for path, marker in [
        (core + 'Spells/SpellEffectDefines.h', 'enum SpellEffects'),
        (core + 'Spells/SpellAuraDefines.h', 'enum AuraType'),
        (core + 'Spells/SpellTargetDefines.h', 'enum SpellTarget\n'),
        (core + 'Spells/SpellTargetDefines.h', 'enum SpellCastTargetFlags'),
        (core + 'Spells/SpellDefines.h', 'enum SpellAttributes\n'),
        (core + 'Spells/SpellDefines.h', 'enum SpellCastResult : uint32')])

    fixture = r'''
#include <algorithm>
#include <any>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint8=uint8_t;using uint32=uint32_t;using uint64=uint64_t;using int32=int32_t;
/* NATIVE_ENUMS */
constexpr int MAX_EFFECT_INDEX=3,EFFECT_MASK_ALL=7,TYPEID_UNIT=3,TYPEID_PLAYER=4;
constexpr int CLASS_PALADIN=2,CLASS_HUNTER=3,CLASS_MAGE=8,CLASS_WARLOCK=9;
constexpr int CURRENT_GENERIC_SPELL=0,CURRENT_CHANNELED_SPELL=1,SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2;
constexpr int NPC_AKILZON=23574,NPC_JANALAI=23578,NPC_HATCHLING=23598,DIST_CALC_NONE=0,SPELLMOD_RADIUS=0;
constexpr int PUSH_DEST_CENTER=0,SPELL_TARGETS_AOE_ATTACKABLE=0;
using CurrentSpellTypes=int;using SpellEffectIndex=int;
struct Unit;struct Player;struct PlayerbotAI;struct Spell;struct Item;
using WorldObject=Unit;
struct ObjectGuid {int value=0;bool operator==(ObjectGuid rhs)const{return value==rhs.value;}bool IsEmpty()const{return !value;}};
time_t clockNow=100;time_t ManualTime(time_t*){return clockNow;}
#define time ManualTime
struct SpellEntry {uint32 Id=31935,Category=0,StartRecoveryCategory=133,StartRecoveryTime=1500,TargetCreatureType=0,Targets=0;
 uint32 Effect[3]{},EffectApplyAuraName[3]{},EffectChainTarget[3]{},EffectImplicitTargetA[3]{},EffectRadiusIndex[3]{};
 bool positive=false,area=false,offensive=false;float speed=0;
 bool HasAttribute(uint32)const{return false;}};
std::map<uint32,SpellEntry> spellBook;
struct Map {std::map<int,Unit*> units;Unit* GetUnit(ObjectGuid guid){return units.count(guid.value)?units.at(guid.value):nullptr;}};
Map world;
struct Motion {bool locked=false;bool IsBotMovementLocked(){return locked;}};
struct FixtureAura {int GetAuraDuration(){return 0;}};
struct Unit {int id=2,type=TYPEID_UNIT,entry=1,map=585,instance=6,cls=0;uint32 creatureMask=1;
 std::map<uint32,FixtureAura*> GetSpellAuraHolderMap(){return {};}
 float x=0,y=0,z=0;bool alive=true,worldState=true,attackable=true,engaged=true,cc=false,policy=true,threat=false,evade=false,friendUnit=false;
  bool spellImmune=false,schoolImmune=false,los=true,ready=true,gcd=false,interruptible=true,casting=false,elite=true;
 Player* owner=nullptr;Unit* victim=nullptr;Motion motion;
 virtual ~Unit()=default;Player const* GetControllingPlayer(){return owner;}Player* GetSpellModOwner(){return owner;}
 int GetTypeId(){return type;}uint32 GetGUIDLow(){return id;}ObjectGuid GetObjectGuid(){return {id};}
 uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}uint32 GetEntry(){return entry;}
 uint32 GetCreatureTypeMask(){return creatureMask;}bool IsAlive(){return alive;}bool IsInWorld(){return worldState;}
 bool IsInMap(Unit* other){return map==other->map&&instance==other->instance;}
 bool IsFriend(Unit* other){return other==this||other->friendUnit;}
 bool CanAttack(Unit* other){return !IsFriend(other);}bool CanAttackSpell(Unit* other){return other->attackable;}bool IsInCombat(){return engaged;}
 bool HasBreakableByDamageCrowdControlAura(){return cc;}float GetCombatReach(){return 0;}
 float GetDistance(float a,float b,float c,int=0){return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}
 float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}float GetCollisionHeight(){return 2;}
 bool IsWithinLOSInMap(Unit* other,bool){return other->los;}bool IsWithinLOS(float,float,float,bool){return los;}
 bool IgnoreLosWhenCastingOnMe(){return false;}
 bool IsImmuneToSpell(SpellEntry const*,bool,uint8,Unit*){return spellImmune;}
 bool IsImmuneToDamage(int){return schoolImmune;}
 bool IsInterruptible(){return interruptible;}bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){return casting;}
 Spell* GetCurrentSpell(int){return nullptr;}Unit* GetVictim(){return victim;}
 Motion* GetMotionMaster(){return &motion;}Map* GetMap(){return &world;}
 bool IsSpellReady(SpellEntry const&,void*){return ready;}bool HasGCD(SpellEntry const*){return gcd;}
 int getClass(){return cls;}void ApplySpellMod(uint32,int,float&,bool=false){}
 struct Combat {bool evade;bool IsInEvadeMode(){return evade;}};
 Combat GetCombatManager(){return {evade};}
};
struct Player:Unit {PlayerbotAI* ai=nullptr;bool tank=true;Player(){type=TYPEID_PLAYER;id=1;owner=this;cls=CLASS_PALADIN;}
 PlayerbotAI* GetPlayerbotAI(){return ai;}};
struct Creature:Unit{};struct Item{void* GetProto(){return nullptr;}};
struct WorldTimer {static uint32 getMSTime(){return 1;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Config {bool simMode=false;}sPlayerbotAIConfig;
struct WorldLocation {float coord_x=0,coord_y=0,coord_z=0;};
template<class T>struct Value {T value{};T Get(){return value;}};
struct Context {Value<uint32> spellId;Value<WorldLocation> aoe;
 template<class T>Value<T>* GetValue(std::string,std::string=""){
  if constexpr(std::is_same_v<T,uint32>)return &spellId;else return &aoe;}};
struct PlayerbotAI {Player* bot;Context context;PlayerbotAI(Player* b):bot(b){b->ai=this;}
 static bool PullAdmissionTraceEnabled(){return false;}
 Context* GetAiObjectContext(){return &context;}Player* GetBot(){return bot;}static bool IsTank(Player* p){return p->tank;}
 bool IsInterruptableSpellCasting(Unit*,uint32,uint8){return false;}};
struct PullStrategy {static PullStrategy* current;PlayerbotAI* ai=nullptr;Unit* target=nullptr;bool pendingToStart=true,started=false;
 ObjectGuid manualPullTarget{10},manualPullRequester{100};time_t manualPullAt=100;
 static PullStrategy* Get(PlayerbotAI* actor){return current&&current->ai==actor?current:nullptr;}Unit* GetTarget()const{return target;}
 bool IsManualPullTarget(Unit*)const;char const* GetManualPullFailure()const;
 bool HasPendingManualPull()const;static uint8 GetMaxPullTime();
 bool IsPullPendingToStart(){return pendingToStart;}bool HasPullStarted(){return started;}std::string GetSpellName(){return "avenger's shield";}};
PullStrategy* PullStrategy::current=nullptr;
bool IsPositiveSpell(SpellEntry const* s,Unit* =nullptr,Unit* =nullptr){return s->positive;}
bool IsPositiveSpell(uint32 id){return spellBook.at(id).positive;}
bool IsPositiveEffect(SpellEntry const* s,int,Unit*,Unit*){return s->positive;}
bool IsSpellEffectDamage(SpellEntry const& s,int i){return s.Effect[i]==SPELL_EFFECT_SCHOOL_DAMAGE;}
bool IsAreaOfEffectSpell(SpellEntry const* s){return s->area;}bool IsChanneledSpell(SpellEntry const*){return false;}
bool IsAutoRepeatRangedSpell(SpellEntry const*){return false;}int GetSpellCastTime(SpellEntry const*,Unit*){return 0;}
int GetSpellSchoolMask(SpellEntry const*){return 2;}bool HasPersistentAuraEffect(SpellEntry const*){return false;}
float GetSpellRadius(int){return 10;}
struct RadiusStore {int LookupEntry(uint32){return 0;}}sSpellRadiusStore;
struct SpellTargetMgr {static float GetJumpRadius(uint32){return 10;}};
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
// These threat-veto cases use elite targets, whose current threat is a hard gate.
struct AttackAction {static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* u,SpellEntry const* =nullptr){return u->threat;}
 static bool IsDamageArea(SpellEntry const* s){return s->area||s->EffectChainTarget[0]>1;}
 static bool IsEliteThreatTarget(Unit* u){return u->elite;}static bool UsesRankedTankCeiling(Unit*,Player*){return false;}};
struct WaitForAttackStrategy {static bool ShouldWait(PlayerbotAI*,SpellEntry const*,Unit*,bool){return false;}};
bool JanalaiDamageReady(Player*,Unit*){return true;}
bool JanalaiAoeReady(Player*){return true;}
struct PossibleAttackTargetsValue {static bool AllowsTarget(Unit* u,Player*){return u->policy&&!u->cc;}
 static bool ProtectBreakableCC(Unit* u,Player*){return u->cc;}static bool ProtectStar(Unit*,Player*){return false;}
 static bool CanStartCrowdControl(Unit*,Player*,Unit*){return true;}
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit*){return ai::targetpolicy::IgnoreMode::None;}};
namespace ai {
namespace combatcooldowns {bool AllowCast(Player*,SpellEntry const*,bool,Unit*){return true;}}
namespace zuljin {bool AllowsEagleSpell(Player*,SpellEntry const*){return true;}}
namespace dispelpolicy {bool AllowsCast(Player*,SpellEntry const*,Unit*){return true;}}
namespace dpsfsm {bool prepared=true;int preparedCalls=0;bool CanExecutePreparedPull(PlayerbotAI*,Unit*){++preparedCalls;return prepared;}
 bool WaitingForPreparation(PlayerbotAI*,Unit*){return false;}bool SkipEngine(uint32){return false;}}
namespace partycontrol {bool Pending(Player*,Unit*,Unit*,int){return false;}
 bool PendingLongControl(Player*,Unit*,Unit*){return false;}
 int Effects(SpellEntry const*,uint8){return 0;}bool IsLongControl(SpellEntry const*){return false;}}
namespace interrupts {bool IsInterruptSpell(Player*,uint32){return false;}bool IsPlanningProbe(Unit*,SpellEntry const*,Unit*){return false;}}
namespace encountertactics {bool InterruptWindowOpen(Unit*){return true;}bool InterruptAllowed(Unit*){return true;}}
namespace partypos {bool EngagedByParty(Player*,Unit* u){return u->engaged;}}
namespace kaelthas {bool AllowsTarget(Player*,Unit*){return true;}bool MayFocusPhoenix(Player*,Unit*){return true;}}
namespace delrissa {bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}bool Reserved(Player*,Unit*){return false;}bool AllowsDamage(Player*,Unit*){return true;}}
namespace malacrass {bool Reserved(Player*,Unit*){return false;}bool AllowsDamage(Player*,Unit*){return true;}}
// Manual opener cases have no assigned encounter control or Banish precast.
namespace targetadmission {bool AssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}
 bool RefreshesAssignedControl(Player*,Unit*,SpellEntry const*,Unit*){return false;}
 bool CanPrecastBanish(Player*,Unit*,SpellEntry const*,Unit*){return false;}
 // No ignore-AOE primary flag is configured by this manual-command fixture.
 bool AllowsAoePrimary(Player*,SpellEntry const*,Unit*){return true;}}
namespace nalorakk {bool DeferPickup(Player*,Unit*){return false;}Creature* ActiveBoss(Player*){return nullptr;}bool AllowsDamage(Player*,Unit*){return true;}}
namespace vexallus {bool AllowsHealing(Player*,Unit*){return true;}bool AllowsTarget(Unit*,Player*){return true;}
 bool EnergyThreatIrrelevant(Unit*){return false;}Creature* OverloadBoss(Player*){return nullptr;}}
namespace akilzon {constexpr uint32 Eagle=24858,SeedExplosion=27285;bool OpeningHeld(Player*,Unit*){return false;}Player* MainTank(Player*){return nullptr;}
 bool GauntletDamageHeld(Player*,Unit*){return false;}bool ProtectedGauntletAoe(Player*,Unit*){return false;}
 bool GauntletAoeTargetAllowed(Player*,Unit*){return true;}}
namespace creaturecombat {struct Rule {bool Enabled(){return false;}};Rule GetThreatRule(uint32,uint32){return {};}}
namespace janalai {bool AllowsTarget(Player*,Unit*){return true;}bool IsHatcher(Unit*){return false;}bool ActiveInstance(Player*){return false;}
 bool AllowsFriendlyDispel(Player*,SpellEntry const*,Unit*){return true;}
 bool DamageTargetCollected(Player*,Unit*){return true;}
 struct Tanks{Player* main=nullptr;};Tanks AssignTanks(Player*){return {};}}
namespace dpsfsm {bool DungeonFrostNovaAllowed(Player*,SpellEntry const*){return true;}}
namespace kargath {bool AllowsTarget(Player*,Unit*){return true;}}
namespace bosshealing {bool Allows(Player*,Unit*,Unit*,SpellEntry const*,uint8){return true;}}
namespace wizardofoz {bool AssignedFear(Player*,Unit*,SpellEntry const*,Unit*){return false;}bool ReservedLion(Player*,Unit*){return false;}}
namespace operalovers {bool AllowsDamage(Player*,Unit*){return true;}}
namespace spread {struct Rule {uint32 mapId,entry,spell;};Rule const* InterruptTimingRules(size_t& n){n=0;return nullptr;}}
namespace bossburst {bool LongBurstAllowed(Player*,SpellEntry const*,bool){return true;}
 bool encounterAllows=false;bool OffensiveSpell(SpellEntry const* s,bool){return s->offensive;}
 int ForEncounter(Player*){return 0;}bool Allows(int,bool){return encounterAllows;}}
}
struct Log {template<class...T>void outError(char const*,T...){}}sLog;
std::list<Unit*> nearby;
namespace MaNGOS {struct AnyUnitInObjectRangeCheck {AnyUnitInObjectRangeCheck(Unit*,float){}};
 template<class T>struct UnitListSearcher {std::list<Unit*>& units;UnitListSearcher(std::list<Unit*>& u,T&):units(u){}};}
struct Cell {template<class T>static void VisitAllObjects(Unit*,T& search,float){search.units=nearby;}};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;};int* Mem(uint32){return nullptr;}
uint32 SpellId(PlayerbotAI*,Player*,int*,char const*,bool){return 0;}bool EmergencyNovaPressure(Player*,SpellEntry const*){return false;}
bool WarlockSeedThreatSafe(PlayerbotAI*,int*,Snapshot&){return false;}
using namespace ai;
struct Spell {Unit* m_caster;Unit* m_trueCaster;SpellEntry const* m_spellInfo;Item* m_CastItem=nullptr;uint32 m_botItemId=0;
 bool m_IsTriggeredSpell=false,m_botNewTriggeredAction=false,m_ignoreHitResult=false,m_ignoreAIImmunity=false;
 bool m_ignoreCooldowns=false,m_ignoreGCD=false,m_ignoreCosts=false;uint32 m_param1=0;
 SpellEntry const* m_triggeredByAuraSpell=nullptr;SpellEntry const* m_triggeredBySpellInfo=nullptr;
 struct Targets {Unit* primary=nullptr;Unit* getUnitTarget(){return primary;}ObjectGuid getUnitTargetGuid(){return primary?primary->GetObjectGuid():ObjectGuid{};}}m_targets;
 struct Hit {ObjectGuid targetGUID;uint8 effectMask;};std::vector<Hit> m_UniqueTargetInfo;
 using BotCastGate=bool(*)(Unit*,SpellEntry const*,Item*,Unit*,uint32);
 using BotTargetGate=bool(*)(Unit*,SpellEntry const*,Unit*,uint8,bool,Unit*);
 static BotCastGate& BotCastGateProvider(){static BotCastGate g=nullptr;return g;}
 static BotTargetGate& BotTargetGateProvider(){static BotTargetGate g=nullptr;return g;}
 bool resource=true,inRange=true,legal=true;int rangeChecks=0,powerChecks=0;
 Spell(Unit* c,SpellEntry const* s,Unit* p):m_caster(c),m_trueCaster(c),m_spellInfo(s){m_targets.primary=p;}
 bool CheckBotTargets();static bool CheckTargetCreatureType(Unit*,SpellEntry const*);SpellCastResult CheckCast(bool);
 SpellCastResult CheckRange(bool){++rangeChecks;return !legal?SPELL_FAILED_BAD_TARGETS:inRange?SPELL_CAST_OK:SPELL_FAILED_OUT_OF_RANGE;}
 SpellCastResult CheckPower(bool){++powerChecks;return resource?SPELL_CAST_OK:SPELL_FAILED_NO_POWER;}
 SpellCastResult CheckCasterAuras(uint32&){return SPELL_CAST_OK;}
 uint32 GetCastedTime(){return 0;}int getState(){return 0;}
 void FillAreaTargets(std::list<Unit*>& targets,float,float,int,int){targets=nearby;}
};
using UnitList=std::list<Unit*>;
int checks=0,failures=0;void check(bool okay,char const* name){++checks;if(!okay){++failures;std::cerr<<"FAIL "<<name<<'\n';}}
'''.replace('/* NATIVE_ENUMS */', enums)
    parts = [fixture]
    pull_path = 'playerbot/strategy/generic/PullStrategy.cpp'
    pull_header = 'playerbot/strategy/generic/PullStrategy.h'
    parts += [take(pull_path, 'bool PullStrategy::IsManualPullTarget('),
              take(pull_path, 'char const* PullStrategy::GetManualPullFailure() const'),
              take(pull_header, '        bool HasPendingManualPull() const').replace('bool HasPendingManualPull()', 'bool PullStrategy::HasPendingManualPull()'),
              take(pull_header, '        static uint8 GetMaxPullTime()').replace('static uint8 GetMaxPullTime()', 'uint8 PullStrategy::GetMaxPullTime()')]
    parts += [take(core + 'Spells/SpellMgr.h', 'inline bool IsSpellHaveEffect(')]
    parts += ['namespace ai::spelladmission {', take('playerbot/SpellTargetAdmission.h', '    inline bool CanAffect('), '}']
    parts += ['namespace ai::targetadmission {']
    for marker in ['    inline Player* Controller(', '    inline bool IsReservedOpening(',
                   '    inline bool IsManualOpening(', '    inline bool AllowsVexallusSpell(',
                   '    inline bool AllowsUtility(', '    inline bool Allows(']:
        parts += [take(admission_path, marker)]
    parts += ['}', 'namespace ai::bossburst {', take('playerbot/BossBurstControl.h', '    inline bool AllowCast('), '}']
    parts += [take(fsm_path, '    bool FsmAreaCanAffect('), 'namespace ai::dpsfsm {',
              take(fsm_path, '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, Unit* target)'), '}']
    parts += [take(core + 'Spells/Spell.cpp', 'bool Spell::CheckBotTargets()'),
              take(core + 'Spells/Spell.cpp', 'bool Spell::CheckTargetCreatureType(')]
    # Preserve native early gate / cooldown / GCD branches, and its later
    # ordinary LOS, creature-type, range and power error propagation. Engine
    # methods at those boundaries are controlled facts, not replacement policy.
    startup = cast[:cast.index('\n    if (m_caster)\n    {')]
    los_start = cast.index('                    if (!target->IgnoreLosWhenCastingOnMe()')
    los_end = cast.index(';', los_start) + 1
    range_start = cast.index('    if (!m_IsTriggeredSpell)\n    {\n        SpellCastResult castResult;')
    range_end = cast.index('\n    if (m_channelOnly)', range_start)
    type_start = cast.index('                if (!CheckTargetCreatureType(target, m_spellInfo))')
    type_branch = block(cast, cast[type_start:cast.index('\n', type_start)])
    parts += [startup, 'Unit* target=m_targets.getUnitTarget();if(target){', cast[los_start:los_end], type_branch,
              '}', cast[range_start:range_end], 'return SPELL_CAST_OK;\n}']
    manifest.append({'file': core + 'Spells/Spell.cpp', 'symbol': 'CheckCast selected native branches',
                     'sha256': hashlib.sha256(('\n'.join(parts[-7:])).encode()).hexdigest()})
    parts += [r'''
int main(){
 Player bot;PlayerbotAI ai(&bot);Unit primary,other,collateral;primary.id=10;other.id=11;collateral.id=12;
 primary.x=5;other.x=6;collateral.x=7;world.units={{10,&primary},{11,&other},{12,&collateral}};
 PullStrategy pull;PullStrategy::current=&pull;pull.ai=&ai;pull.target=&primary;ai.context.spellId.value=31935;
 SpellEntry shield;shield.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;shield.EffectChainTarget[0]=3;shield.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;
 spellBook[shield.Id]=shield;
 auto manual=[&](Unit* c,SpellEntry const* s,Unit* p){return targetadmission::IsManualOpening(&bot,c,s,p);};
 check(manual(&bot,&shield,&primary),"exact pending manual opener recognized");
 check(dpsfsm::preparedCalls==0,"manual recognition does not recurse into preparation or CheckCast");
 check(!targetadmission::IsManualOpening(nullptr,&bot,&shield,&primary),"null bot denied");
 check(!manual(&bot,nullptr,&primary)&&!manual(&bot,&shield,nullptr),"missing spell or primary denied");
 check(!manual(&bot,&shield,&other),"different primary denied");
 SpellEntry wrong=shield;wrong.Id=1001;spellBook[wrong.Id]=wrong;
 check(!manual(&bot,&wrong,&primary),"different spell denied");
 Unit pet;pet.owner=&bot;check(!manual(&pet,&shield,&primary),"pet cannot borrow owner manual command");
 Player different;PlayerbotAI differentAi(&different);differentAi.context.spellId.value=31935;
 check(!targetadmission::IsManualOpening(&bot,&different,&shield,&primary),"different caster denied");
 check(!targetadmission::IsManualOpening(&different,&different,&shield,&primary),"different bot cannot borrow another AI's manual order");
 pull.manualPullTarget={};check(!manual(&bot,&shield,&primary),"automatic opener never counts as manual");pull.manualPullTarget={10};
 primary.evade=true;check(!manual(&bot,&shield,&primary),"failed manual command denied");primary.evade=false;
 pull.pendingToStart=false;check(!manual(&bot,&shield,&primary),"expired lifecycle denied");
 pull.started=true;check(manual(&bot,&shield,&primary),"started cast-time opener survives pending clear");
 pull.target=nullptr;check(!manual(&bot,&shield,&primary),"cleared command revokes started permission");pull.target=&primary;pull.pendingToStart=true;pull.started=false;
 bot.tank=false;check(!manual(&bot,&shield,&primary),"native manual-target predicate requires tank actor");bot.tank=true;
 primary.alive=false;check(!manual(&bot,&shield,&primary),"dead manual primary is invalid");primary.alive=true;
 primary.worldState=false;check(!manual(&bot,&shield,&primary),"departed manual primary is invalid");primary.worldState=true;
 primary.instance=7;check(!manual(&bot,&shield,&primary),"different-instance manual primary is invalid");primary.instance=6;
 pull.pendingToStart=false;pull.started=true;clockNow=116;
 check(!manual(&bot,&shield,&primary),"native started-opener authorization expires with original manual target window");clockNow=100;pull.pendingToStart=true;pull.started=false;
 auto allows=[&](Unit* c,SpellEntry const& s,Unit* actual,bool direct,Unit* original){return targetadmission::Allows(c,&s,actual,7,direct,original);};
 collateral.cc=true;collateral.threat=true;nearby={&primary,&collateral};
 check(dpsfsm::CanStartDamageArea(&bot,&shield,&primary),"manual flying shield bypasses collateral CC/threat preview");
 check(allows(&bot,shield,&primary,true,&primary)&&allows(&bot,shield,&collateral,false,&primary),"manual direct and real chain targets admitted together");
 dpsfsm::prepared=false;check(!allows(&bot,shield,&collateral,false,&primary),"pending emission retains actual preparation veto");
 check(bossburst::AllowCast(&bot,&shield,nullptr,&primary),"startup policy recognition does not recurse into preparation");dpsfsm::prepared=true;
 check(!allows(&bot,shield,&collateral,false,nullptr),"missing original primary cannot authorize collateral");
 check(!allows(&bot,shield,&collateral,false,&other),"wrong original primary cannot authorize collateral");
 check(!allows(&bot,wrong,&collateral,false,&primary),"different skill cannot authorize collateral");
 check(!allows(&pet,shield,&collateral,false,&primary),"pet emission cannot borrow manual shield authorization");
 SpellEntry nonchain=shield;nonchain.EffectChainTarget[0]=1;
 check(!allows(&bot,nonchain,&collateral,false,&primary),"same-ID nonchain effect cannot borrow collateral permission");
 pull.manualPullTarget={};check(!dpsfsm::CanStartDamageArea(&bot,&shield,&primary),"automatic shield still blocked by CC preview");
 check(!allows(&bot,shield,&collateral,false,&primary),"automatic collateral still blocked by CC");
 collateral.cc=false;check(!dpsfsm::CanStartDamageArea(&bot,&shield,&primary),"automatic preview still blocked by threat");
 check(!allows(&bot,shield,&collateral,false,&primary),"automatic real collateral still blocked by threat");
 collateral.threat=false;collateral.engaged=true;
 check(dpsfsm::CanStartDamageArea(&bot,&shield,&primary)&&allows(&bot,shield,&collateral,false,&primary),"safe automatic path remains usable");
 pull.manualPullTarget={10};collateral.cc=true;collateral.threat=true;
 primary.policy=false;check(bossburst::AllowCast(&bot,&shield,nullptr,&primary),"manual startup ignores automatic primary policy");
 pull.manualPullTarget={};check(!bossburst::AllowCast(&bot,&shield,nullptr,&primary),"automatic startup retains primary policy");pull.manualPullTarget={10};primary.policy=true;
 Item item;primary.policy=false;check(!bossburst::AllowCast(&bot,&shield,&item,&primary),"item cannot borrow selected spell command");primary.policy=true;
 shield.offensive=true;spellBook[shield.Id]=shield;
 check(bossburst::AllowCast(&bot,&shield,nullptr,&primary),"manual opener does not inherit automatic burst hold");
 pull.manualPullTarget={};check(!bossburst::AllowCast(&bot,&shield,nullptr,&primary),"automatic offensive action keeps burst hold");pull.manualPullTarget={10};
 Spell::BotCastGateProvider()=&bossburst::AllowCast;Spell::BotTargetGateProvider()=&targetadmission::Allows;
 Spell cast(&bot,&shield,&primary);cast.m_UniqueTargetInfo={{{10},7},{{12},7}};
 check(cast.CheckCast(true)==SPELL_CAST_OK&&cast.CheckBotTargets(),"native target loop propagates exact primary for manual chain emission");
 pull.pendingToStart=false;pull.started=true;dpsfsm::prepared=false;
 check(cast.CheckCast(true)==SPELL_CAST_OK&&cast.CheckBotTargets(),"cast-time emission remains admitted after OnPullStarted clears pending");
 pull.target=nullptr;check(!cast.CheckBotTargets(),"canceled native emission is rejected even after startup passed");pull.target=&primary;
 pull.started=false;pull.pendingToStart=true;dpsfsm::prepared=true;
 cast.m_targets.primary=&other;check(!cast.CheckBotTargets(),"core propagates changed primary instead of stale manual command");cast.m_targets.primary=&primary;
 Spell::BotTargetGateProvider()=nullptr;check(cast.CheckBotTargets(),"core preserves absent-provider native behavior");Spell::BotTargetGateProvider()=&targetadmission::Allows;
 cast.m_IsTriggeredSpell=true;cast.m_triggeredBySpellInfo=nullptr;check(cast.CheckBotTargets(),"core preserves existing old-trigger exception");cast.m_IsTriggeredSpell=false;
 SpellEntry ground=shield;ground.Effect[1]=SPELL_EFFECT_PERSISTENT_AREA_AURA;ground.EffectRadiusIndex[1]=1;
 Spell groundCast(&bot,&ground,&primary);check(groundCast.CheckBotTargets(),"native ground preview also receives exact primary");
 ground.EffectChainTarget[0]=1;check(!groundCast.CheckBotTargets(),"ground-only effect is not globally authorized by manual direct command");
 bot.ready=false;check(cast.CheckCast(true)==SPELL_FAILED_NOT_READY,"manual command cannot bypass native spell cooldown");bot.ready=true;
 bot.gcd=true;check(cast.CheckCast(true)==SPELL_FAILED_NOT_READY,"manual command cannot bypass native GCD");bot.gcd=false;
 cast.resource=false;check(cast.CheckCast(true)==SPELL_FAILED_NO_POWER,"manual command cannot bypass native power veto");cast.resource=true;
 cast.inRange=false;check(cast.CheckCast(true)==SPELL_FAILED_OUT_OF_RANGE,"manual command cannot bypass native range veto");cast.inRange=true;
 primary.los=false;check(cast.CheckCast(true)==SPELL_FAILED_LINE_OF_SIGHT,"manual command cannot bypass native LOS veto");primary.los=true;
 cast.legal=false;check(cast.CheckCast(true)==SPELL_FAILED_BAD_TARGETS,"manual command cannot bypass native target validity veto");cast.legal=true;
 shield.TargetCreatureType=2;primary.creatureMask=1;check(cast.CheckCast(true)==SPELL_FAILED_BAD_TARGETS,"native creature-type restriction remains after manual startup gate");shield.TargetCreatureType=0;
 check(cast.CheckCast(true)==SPELL_CAST_OK&&cast.CheckBotTargets(),"ordinary native startup and manual chain emission still succeed after veto clears");
 std::cout<<checks<<" manual-opening admission checks, "<<failures<<" failures; extracted production / native target loop, controlled engine facts\n";
 return failures?1:0;
}
''']
    source = out / 'manual_opening_admission_fixture.cpp'
    source.write_text('\n'.join(parts))
    (out / 'source_manifest.json').write_text(json.dumps(manifest, indent=2))
    binary = out / 'manual_opening_admission_fixture'
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-no-pie', '-fsanitize=address,undefined',
                            '-I' + str(root), str(source), '-o', str(binary)], capture_output=True, text=True, timeout=60)
    (out / 'compile.log').write_text(build.stdout + build.stderr)
    if build.returncode:
        print(build.stderr)
        raise SystemExit(build.returncode)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (out / 'result.log').write_text(result.stdout + result.stderr)
    print(result.stdout + result.stderr, end='')
    result.check_returncode()
    print('wiring=passed: six-argument native provider, startup cooldown/GCD/range/power ordering, nonrecursive manual recognition')


if __name__ == '__main__':
    main()
