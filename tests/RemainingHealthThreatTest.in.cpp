#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <tuple>
using uint32 = std::uint32_t;
using int32 = std::int32_t;
constexpr uint32 TYPEID_UNIT=1, TYPEID_PLAYER=2, MAX_EFFECT_INDEX=3;
// ACTUAL_UNIT_STATE
enum SpellSchoolMask { SPELL_SCHOOL_MASK_NONE=0, SPELL_SCHOOL_MASK_NORMAL=1,
    SPELL_SCHOOL_MASK_FIRE=4, SPELL_SCHOOL_MASK_SHADOW=32 };
using SpellSchools=unsigned;
SpellSchools GetFirstSchoolInMask(SpellSchoolMask mask) {
    unsigned school=0;while (!(unsigned(mask)&(1u<<school)))++school;return school;
}
enum SpellModOp { SPELLMOD_THREAT, SPELLMOD_CASTING_TIME, SPELLMOD_COST, SPELLMOD_RANGE, SPELLMOD_RADIUS, SPELLMOD_CRIT_DAMAGE_BONUS };
enum SpellModType { SPELLMOD_FLAT, SPELLMOD_PCT };
constexpr int IN_MILLISECONDS=1000;
constexpr uint32 SPELL_ATTR_EX_NO_THREAT=1, SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS=2;
constexpr uint32 SPELL_ATTR_EX2_CANT_CRIT=4,SPELL_AURA_MOD_CRIT_DAMAGE_BONUS=12,SPELL_AURA_MOD_CRIT_PERCENT_VERSUS=13;
enum DamageEffectType {DOT,SPELL_DIRECT_DAMAGE};
enum SpellDmgClass {SPELL_DAMAGE_CLASS_NONE=0,SPELL_DAMAGE_CLASS_MAGIC=1,SPELL_DAMAGE_CLASS_MELEE=2,SPELL_DAMAGE_CLASS_RANGED=3};
constexpr uint32 SPELL_AURA_MOD_THREAT=10, SPELL_AURA_MOD_CRITICAL_THREAT=11;
constexpr uint32 SPELL_AURA_ADD_FLAT_MODIFIER=107,SPELL_AURA_ADD_PCT_MODIFIER=108;
constexpr uint32 SPELL_EFFECT_SCHOOL_DAMAGE=2, SPELL_EFFECT_ENVIRONMENTAL_DAMAGE=7,
    SPELL_EFFECT_HEALTH_LEECH=9, SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL=17,
    SPELL_EFFECT_PERSISTENT_AREA_AURA=27,
    SPELL_EFFECT_WEAPON_PERCENT_DAMAGE=31, SPELL_EFFECT_WEAPON_DAMAGE=58,
    SPELL_EFFECT_POWER_BURN=62, SPELL_EFFECT_THREAT=63, SPELL_EFFECT_THREAT_ALL=91,
    SPELL_EFFECT_NORMALIZED_WEAPON_DMG=121, SPELL_EFFECT_TRIGGER_SPELL=64,
    SPELL_EFFECT_DUMMY=3,SPELL_EFFECT_SCRIPT_EFFECT=77;
constexpr uint32 SPELL_AURA_PERIODIC_DAMAGE=3, SPELL_AURA_PROC_TRIGGER_DAMAGE=43,
    SPELL_AURA_PERIODIC_LEECH=53, SPELL_AURA_PERIODIC_DAMAGE_PERCENT=89,
    SPELL_AURA_POWER_BURN_MANA=162, SPELL_AURA_PERIODIC_TRIGGER_SPELL=23;
constexpr uint32 DIST_CALC_NONE=0,TARGET_FLAG_DEST_LOCATION=64;
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
// ACTUAL_SPELL_STATE
enum SpellEffectIndex {EFFECT_INDEX_0,EFFECT_INDEX_1,EFFECT_INDEX_2};
namespace BotState {constexpr uint32 BOT_STATE_COMBAT=0;}
constexpr unsigned PLAYERSPELL_REMOVED=3;
// ACTUAL_SPELL_TARGETS
// ACTUAL_AREA_TARGET
struct SpellEntry {
    uint32 Id=0, SpellFamilyName=1, attrs=0,DmgClass=SPELL_DAMAGE_CLASS_MAGIC,AttributesEx2=0,AttributesEx3=0;
    uint32 Effect[3]={}, EffectApplyAuraName[3]={}, EffectTriggerSpell[3]={};
    uint32 EffectImplicitTargetA[3]={}, EffectImplicitTargetB[3]={}, EffectChainTarget[3]={};
    uint32 EffectBaseDice[3]={},EffectAmplitude[3]={},EffectRadiusIndex[3]={};
    int32 EffectBasePoints[3]={},EffectDieSides[3]={};
    float EffectPointsPerComboPoint[3]={};
    uint32 DurationIndex=0,CastingTimeIndex=0,StartRecoveryTime=0,rangeIndex=0,AttributesEx=0;
    SpellSchoolMask school=SPELL_SCHOOL_MASK_FIRE;
    bool HasAttribute(uint32 attr)const{
        if(attr==SPELL_ATTR_EX2_CANT_CRIT)return (attrs&attr)||(AttributesEx2&0x20000000u);
        if(attr==SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS)return (attrs&attr)||(AttributesEx3&0x20000000u);
        if(attr==SPELL_ATTR_EX_NO_THREAT)return (attrs&attr)||(AttributesEx&0x400u);
        return (attrs&attr)!=0;
    }
};
SpellSchoolMask GetSpellSchoolMask(SpellEntry const* spell){return spell->school;}
std::map<uint32,SpellEntry> spells;
std::map<uint32,int32> durations,castTimes;
struct RadiusEntry {float radius=0;};struct RangeEntry {float range=0;};
struct RadiusStore {std::map<uint32,RadiusEntry> data;RadiusEntry const* LookupEntry(uint32 id)const{auto p=data.find(id);return p==data.end()?nullptr:&p->second;}}sSpellRadiusStore;
struct RangeStore {std::map<uint32,RangeEntry> data;RangeEntry const* LookupEntry(uint32 id)const{auto p=data.find(id);return p==data.end()?nullptr:&p->second;}}sSpellRangeStore;
float GetSpellRadius(RadiusEntry const* entry){return entry?entry->radius:0;}
float GetSpellMaxRange(RangeEntry const* entry){return entry?entry->range:0;}
int32 GetSpellDuration(SpellEntry const* spell){return durations[spell->DurationIndex];}
uint32 GetSpellCastTime(SpellEntry const* spell,void*){return uint32(std::max(0,castTimes[spell->CastingTimeIndex]));}
bool IsChanneledSpell(SpellEntry const* spell){return (spell->AttributesEx&0x44)!=0;}
struct SpellTargetMgr {static float GetJumpRadius(uint32){return 10.0f;}};

struct SpellTemplate {
    template<class T> T const* LookupEntry(uint32 id)const {
        auto found=spells.find(id);return found==spells.end()?nullptr:&found->second;
    }
}sSpellTemplate;
struct ServerFacade {
    SpellEntry const* LookupSpellInfo(uint32 id)const{return sSpellTemplate.LookupEntry<SpellEntry>(id);}
    bool IsAlive(struct Player*)const;
}sServerFacade;
struct SpellThreatEntry{unsigned threat=0;float multiplier=1,ap_bonus=0;};
struct SpellMgr {
    std::map<uint32,SpellThreatEntry> entries;
    std::map<uint32,uint32> roots;
    uint32 GetFirstSpellInChain(uint32 id)const{auto p=roots.find(id);return p==roots.end()?id:p->second;}
    SpellThreatEntry const* GetSpellThreatEntry(uint32 id)const {
        auto found=entries.find(id);return found==entries.end()?nullptr:&found->second;
    }
    float GetSpellThreatMultiplier(SpellEntry const* spell)const{
        if(!spell)return 1.0f;
        auto entry=GetSpellThreatEntry(spell->Id);return entry?entry->multiplier:1.0f;
    }
}sSpellMgr;
struct Player;
struct Aura;
struct Group;
struct PlayerbotAI;
struct Spell;
struct SpellAuraHolder;
struct Map {
    bool dungeon=true,continent=false;
    bool IsDungeon()const{return dungeon;}bool IsContinent()const{return continent;}
};
Map worldMap;
struct ThreatManager{
    float mine=0;Player* victim=nullptr;
    float getThreat(Player*)const{return mine;}
    Player* getCurrentVictim()const{return victim;}
};
struct Unit {
    uint32 type=TYPEID_UNIT,health=100,maxHealth=100,map=1,entry=1,guid=1,level=70,unitState=0;
    bool world=true,alive=true,inMap=true,attackable=true,ranked=false,rule=false;
    bool inCombat=true,ordered=false,teleporting=false,ignoresMisdirection=false;
    bool ignoresThreat=false,noThreatWait=false;
    bool noThreat=false,supportOnly=false,hasThreatAura=false;
    float x=0,y=0,z=0,reach=0;bool los=true,immuneSchool=false,immuneEffect=false,evade=false;
    std::multimap<uint32,SpellAuraHolder*> holders;
    struct CombatManager{bool evade=false;bool IsInEvadeMode()const{return evade;}} combat;
    CombatManager& GetCombatManager(){combat.evade=evade;return combat;}
    bool IsImmuneToSpellEffect(SpellEntry const*,SpellEffectIndex,bool){return immuneEffect;}
    std::multimap<uint32,SpellAuraHolder*> const& GetSpellAuraHolderMap()const{return holders;}
    bool HasAura(uint32 spell)const{return holders.count(spell)!=0;}
    uint32 GetObjectGuid()const{return guid;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetDistance(float a,float b,float c,uint32)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}
    float GetCombatReach()const{return reach;}float GetCollisionHeight()const{return 1;}
    bool IsWithinLOS(float,float,float,bool)const{return los;}
    bool IsWithinLOSInMap(Unit* target,bool)const{return los&&target->los;}
    bool IsWithinDistInMap(Unit* target,float radius)const{return GetDistance(target->x,target->y,target->z,0)<=radius*radius;}
    float tank=0,criticalThreat=1,m_threatModifier[7]={1,1,1,1,1,1,1};
    float damageDone=1,damageTaken=1,critTaken=1;unsigned previewCalls=0;
    uint32 GetCreatureTypeMask()const{return 1;}
    float GetTotalAuraModifierByMiscMask(uint32, uint32)const{return 0;}
    float GetCritTakenMultiplier(SpellSchoolMask,SpellDmgClass,float,bool)const{return critTaken;}
    int32 CalculateSpellEffectValue(Unit const*,SpellEntry const* spell,SpellEffectIndex e,int32 const*,bool maximum,bool finalUse){
        if(!maximum||finalUse)std::abort();
        ++previewCalls;
        return spell->EffectBasePoints[e]+std::max(int32(spell->EffectBaseDice[e]),spell->EffectDieSides[e]);
    }
    uint32 SpellDamageBonusDone(Unit*,SpellSchoolMask,SpellEntry const*,SpellEffectIndex,uint32 damage,DamageEffectType,uint32,bool finalUse){
        if(finalUse)std::abort();
        return uint32(damage*damageDone);
    }
    uint32 SpellDamageBonusTaken(Unit*,SpellSchoolMask,SpellEntry const*,SpellEffectIndex,uint32 damage,DamageEffectType,uint32,bool finalUse){
        if(finalUse)std::abort();
        return uint32(damage*damageTaken);
    }
    ThreatManager manager;
    std::vector<Aura*> flatAuras,pctAuras;
    std::vector<Aura*> const& GetAurasByType(uint32 type)const{
        return type==SPELL_AURA_ADD_FLAT_MODIFIER?flatAuras:pctAuras;
    }
    bool IsInWorld()const{return world;}bool IsAlive()const{return alive;}
    bool IsInMap(Unit* target)const{return inMap&&target->inMap;}uint32 GetTypeId()const{return type;}
    uint32 GetMapId()const{return map;}uint32 GetEntry()const{return entry;}
    uint32 GetGUIDLow()const{return guid;}uint32 GetLevel()const{return level;}
    uint32 GetLevelForTarget(Player*)const{return level;}Map const* GetMap()const{return &worldMap;}
    bool IsInCombat()const{return inCombat;}bool IsBeingTeleported()const{return teleporting;}
    bool hasUnitState(uint32 flags)const{return (unitState&flags)!=0;}
    bool IsIgnoringMisdirection()const{return ignoresMisdirection;}
    uint32 GetHealth()const{return health;}ThreatManager& getThreatManager(){return manager;}
    float GetHealthPercent()const{return maxHealth?100.0f*health/maxHealth:0.0f;}
    bool GetNoThreatState()const{return noThreat;}bool IsSupportThreatOnly()const{return supportOnly;}
    bool HasAuraType(uint32)const{return hasThreatAura;}
    float GetTotalAuraMultiplierByMiscMask(uint32,SpellSchoolMask)const{return criticalThreat;}
    Player* GetSpellModOwner();float ApplyTotalThreatModifier(float,SpellSchoolMask);
};
struct Creature:Unit {
    bool elite=false,routeBoss=false,immune=false,worldBoss=false;
    bool IsElite()const{return elite;}
    bool IsWorldBoss()const{return worldBoss;}
};
struct PlayerSpell{unsigned state=0;bool disabled=false;};
using PlayerSpellMap=std::unordered_map<uint32,PlayerSpell>;
using SpellModifierPair=std::pair<uint32,uint32>;
struct SpellModifier {
    SpellModOp op=SPELLMOD_THREAT;SpellModType type=SPELLMOD_PCT;
    int value=0,charges=2;bool isFinite=true;uint32 spellId=1,modId=1,appliesTo=0;
};
struct Aura{SpellModifier* mod=nullptr;SpellModifier* GetSpellModifier(){return mod;}};
struct Player:Unit {
    bool tankRole=false,healRole=false,melee=false;PlayerSpellMap learned;Group* group=nullptr;
    PlayerbotAI* ai=nullptr;Spell* casts[2]={};
    Spell* GetCurrentSpell(CurrentSpellTypes slot)const{return casts[slot];}
    PlayerbotAI* GetPlayerbotAI()const{return ai;}
    std::vector<SpellModifier*> m_spellMods[6];
    std::set<SpellModifierPair>* m_consumedMods=nullptr;int removedCharges=0;
    Player(){type=TYPEID_PLAYER;}
    Group* GetGroup()const{return group;}
    bool CanAttack(Unit* target)const{return target->attackable;}
    PlayerSpellMap const& GetSpellMap()const{return learned;}
    unsigned GetSpellClass()const{return 1;}
    bool IsAffectedBySpellmod(SpellEntry const* spell,SpellModifier* mod,std::set<SpellModifierPair>*){
        return !mod->appliesTo||mod->appliesTo==spell->Id;
    }
    void RemoveAuraCharge(uint32){++removedCharges;}
    template<class T>void ApplySpellMod(uint32,SpellModOp,T&,bool finalUse=true);
};
bool ServerFacade::IsAlive(Player* player)const{return player->IsAlive();}
struct SpellAuraHolder {
    SpellEntry const* spell=nullptr;uint32 caster=0;
    SpellEntry const* GetSpellProto()const{return spell;}uint32 GetCasterGuid()const{return caster;}
};
struct Spell {
    SpellEntry const* m_spellInfo=nullptr;SpellState state=SPELL_STATE_CASTING;
    struct Targets {
        Unit* unit=nullptr;uint32 m_targetMask=TARGET_FLAG_DEST_LOCATION;float x=0,y=0,z=0;
        Unit* getUnitTarget()const{return unit;}
        uint32 getUnitTargetGuid()const{return unit?unit->GetObjectGuid():0;}
        void getDestination(float& a,float& b,float& c)const{a=x;b=y;c=z;}
    }m_targets;
    SpellState getState()const{return state;}
};

struct ObjectAccessor {
    inline static std::map<uint32,Unit*> units;
    static Unit* GetUnit(Player&,uint32 guid){auto p=units.find(guid);return p==units.end()?nullptr:p->second;}
};
struct GroupReference {
    Player* player=nullptr;GroupReference* following=nullptr;
    Player* getSource(){return player;}GroupReference* next(){return following;}
};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
Player* Unit::GetSpellModOwner(){return type==TYPEID_PLAYER?static_cast<Player*>(this):nullptr;}
struct PlayerbotAI {
    static bool trace;static bool PullAdmissionTraceEnabled(){return trace;}
    bool aoe=true;bool HasStrategy(char const*,uint32)const{return aoe;}
    static bool IsTank(Player* bot){return bot->tankRole;}
    static bool IsHeal(Player* bot){return bot->healRole;}
};
bool PlayerbotAI::trace=false;
namespace creaturecombat {
struct ThreatRule{bool enabled=false;float dpsPct=120;bool Enabled()const{return enabled;}};
bool ruleEnabled=false;
ThreatRule GetThreatRule(uint32,uint32){return {ruleEnabled};}
}
namespace ai {
namespace spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit* target){return !target->immuneSchool;}}
namespace dpsfsm::policy {
constexpr uint32 kSeedLearnedSpell=27243,kSeedExplosionSpell=27285;
// ACTUAL_THREAT_POLICY
}
namespace kaelthas {
// ACTUAL_KAEL_PHASE_TWO
}
// Unrelated encounter helpers are explicit stubs. Keep the fixture's original
// noThreat switch through RandomThreat so existing regressions retain meaning.
namespace delrissa {bool RandomThreat(Unit* target){return target&&target->noThreat;}}
namespace vexallus {bool EnergyThreatIrrelevant(Unit*){return false;}}
namespace gruul {bool ThreatHold(Player*,Unit*,bool&,bool* =nullptr){return false;}}
// The actual collection latch/classifier is exercised by NightbaneAirSpreadTest.
// This explicit phase input checks its connection to every public threat gate.
namespace nightbane {
bool collected=false;
bool IgnoresThreat(Player*,Unit* target){return collected&&target&&target->GetMapId()==532&&target->GetEntry()==17261;}
}
namespace spread {
struct CombatRule {uint32 mapId=0,entry=0,priorityAdd=0;bool ignoreThreat=false;};
CombatRule const* CombatRules(size_t& count){count=0;return nullptr;}
}
namespace curatorburst {bool IsCuratorBoss(uint32 entry){return entry==15691;}}
namespace curator {bool IsBoss(Unit* target){return target && target->GetEntry()==15691;}
bool BurnPhase(Player*,Unit*){return false;}}
namespace targetpolicy {bool IgnoresThreat(bool value){return value;}}
struct PossibleAttackTargetsValue {
    static bool IgnoreModeOf(Unit* target){return target&&target->ignoresThreat;}
    static bool NoThreatWait(Unit* target){return target&&target->noThreatWait;}
    static bool IsOrderedFocus(Unit* target,Player*){return target->ordered;}
};
namespace partypos {constexpr unsigned ROLE_MELEE=1;
unsigned RoleOf(Player* bot,Unit*){return bot->melee?ROLE_MELEE:0;}}
namespace combatmovement {
struct BotState{uint32 threatHolds=0,threatLogAt=0;uint32 threatGateTarget=0;bool threatGateHolding=false;};BotState state;
BotState& StateOf(Player*){return state;}
}
namespace combatcontrol {bool IsImmuneToTaunt(Creature* creature){return creature->immune;}}
struct ThreatValue {static float GetTankThreat(PlayerbotAI*,Unit* target,uint32=0){return target->tank;}};
struct AttackAction {
    static bool UsesRankedTankCeiling(Unit* target,Player*){return target->ranked;}
    static bool RedirectingThreatToTank(Player*){return false;}
    static bool ShouldControlThreat(PlayerbotAI*,Player*,Unit*,bool strictEliteArea=false);
    static bool IsEliteThreatTarget(Unit const*);
    static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit*);
    static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit*,SpellEntry const*,unsigned seedExplosions=1);
    static bool IsDamageArea(SpellEntry const*);
    static float AreaDamageWeight(SpellEntry const*);
    static float AreaDamageShare(Player*,Unit*,SpellEntry const*);
    static bool AreaCastCanHit(Player*,Unit*,Spell*);
    static float AreaDamageThreat(Player*,Unit*,SpellEntry const*,unsigned seedExplosions=1);
    static bool CanFinishWithinTankThreat(PlayerbotAI*,Player*,Unit*,SpellEntry const* = nullptr);
    static float DamageThreat(Player*,Unit*,SpellEntry const*,float,bool critical=false);
};
}
// This generic budget suite has no encounter-assigned tank owner.
namespace encountergroup {
bool assigned=false;
bool HasAssignedOwner(Player*,Unit*){return assigned;}
bool IsOwner(Player*,Unit*){return false;}
Player* Owner(Player*,Unit*){return nullptr;}
}
namespace encountertactics {
// ACTUAL_ENCOUNTER_IGNORE_THREAT
}
namespace MaNGOS::XP {
bool IsTrivialLevelDifference(uint32 own,uint32 target){return own>target+10;}
}
struct PlayerbotAIConfig {
    // [2026-12-11 站长口径] 停手/继续同为 100%；旧 90% 中间带作废，
    // 生产默认值也是 100，夹具这里显式跟生产默认一致。
    uint32 waitForAttackThreatHoldPercent=100,waitForAttackThreatResumePercent=100;
    uint32 waitForAttackThreatLead=1500,waitForAttackThreatLeadBoss=1500,waitForAttackThreatLeadImmune=3000;
}sPlayerbotAIConfig;
struct WorldTimer {
    static uint32 getMSTime(){return 1;}
    static uint32 getMSTimeDiff(uint32 before,uint32 after){return after-before;}
};
struct Log {unsigned hpAllows=0;template<class...Args>void outError(char const* format,Args...){if(std::string(format).find("[AOE-HP-ALLOW]")==0)++hpAllows;}}sLog;
struct ThreatCalcHelper {static float CalcThreat(Unit*,Unit*,float,bool,SpellSchoolMask,SpellEntry const*,bool);};
// ACTUAL_SPELL_MOD
// ACTUAL_TOTAL_MODIFIER
// ACTUAL_THREAT_CALC
using namespace ai;
// ACTUAL_DAMAGE_THREAT
// ACTUAL_DAMAGE_EFFECT
// ACTUAL_DAMAGE_AREA
// ACTUAL_AREA_SHARE
// ACTUAL_AREA_THREAT
// ACTUAL_TAIL_WINDOW
// ACTUAL_ELITE_TARGET
// ACTUAL_CONTROL_THREAT
// ACTUAL_AREA_OVERDRAW
// ACTUAL_WAIT_THREAT
// ACTUAL_WAIT_SPELL_THREAT

// ACTUAL_AREA_DATA

int main(){
    int checks=0,failed=0;
    auto check=[&](bool result,char const* name){++checks;if(!result){++failed;std::cout<<"FAIL "<<name<<"\n";}};
    {
        Player tank, peer; Creature target; PlayerbotAI ai;
        tank.tankRole=peer.tankRole=true;
        GroupReference peerRef{&peer,nullptr}; Group group{&peerRef};
        tank.group=peer.group=&group;
        encountergroup::assigned=true;
        target.elite=true;
        target.manager.victim=&peer;
        check(!AttackAction::WaitingForTankThreat(&ai,&tank,&target),"assigned peer holding a normal elite does not make a tank hold");
        target.worldBoss=true;
        check(!AttackAction::WaitingForTankThreat(&ai,&tank,&target),"assigned peer holding a world boss does not establish an off-tank duty");
        encountergroup::assigned=false;
    }
    {
        Player openerBot,openerTank;Creature mob;PlayerbotAI openerAi;
        openerTank.tankRole=true;GroupReference tankRef{&openerTank,nullptr};Group group{&tankRef};
        openerBot.group=&group;mob.health=100000;worldMap=Map();
        auto const originalConfig=sPlayerbotAIConfig;
        auto holds=[&]{return AttackAction::WaitingForTankThreat(&openerAi,&openerBot,&mob);};
        for(bool elite:{false,true}){
            mob.elite=elite;uint32 const lead=elite?500u:200u;
            mob.manager.mine=0;mob.tank=0;
            check(holds(),"trash opening still waits for positive tank threat");
            mob.tank=float(lead);check(holds(),"trash opening equality retains hold");
            mob.tank=float(lead+1);check(!holds(),elite?"elite opens above 500":"ordinary opens above 200");
            mob.manager.mine=100;mob.tank=100;
            check(holds(),"trash 100 percent equality holds after damage");
            mob.tank=float(100+lead);
            check(!holds(),"trash opening lead no longer holds once damage has started");
            mob.manager.mine=10000;mob.tank=10000;
            check(holds(),"ranged 100 percent equality holds after damage");
            mob.tank=12001;check(!holds(),"ranged percentage releases above the 100 percent line");
            openerBot.melee=true;mob.tank=10000;
            check(holds(),"melee 100 percent equality still holds");
            mob.tank=10001;check(!holds(),"melee uses the same 100 percent line");
            openerBot.melee=false;mob.manager.mine=0;
            sPlayerbotAIConfig.waitForAttackThreatLead=100;mob.tank=100;
            check(holds(),"smaller configured opening lead retains equality hold");
            mob.tank=101;check(!holds(),"trash cap never raises a smaller configured lead");
            sPlayerbotAIConfig=originalConfig;
            creaturecombat::ruleEnabled=true;mob.tank=1500;
            check(holds(),"explicit threat rule retains configured 1500 lead");
            mob.tank=1501;check(!holds(),"explicit threat rule releases above configured lead");
            creaturecombat::ruleEnabled=false;
            mob.immune=true;mob.tank=3000;
            check(holds(),"taunt immune trash retains configured 3000 lead");
            mob.tank=3001;check(!holds(),"taunt immune trash releases above configured lead");
            mob.immune=false;
        }
        mob.elite=true;mob.worldBoss=true;mob.tank=1500;
        check(holds(),"unlisted world boss retains original 1500 lead");
        mob.tank=1501;check(!holds(),"world boss releases above original lead");
        mob.worldBoss=false;
        mob.immune=true;mob.tank=3000;
        check(holds(),"taunt immune boss retains 3000 precedence");
        mob.tank=3001;check(!holds(),"taunt immune boss releases above configured lead");
        sPlayerbotAIConfig=originalConfig;
    }
    Player bot;Creature target;PlayerbotAI ai;
    target.tank=1100;target.manager.mine=1000;
    auto allowed=[&]{return AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target);};
    auto learn=[&](uint32 id,uint32 effect=SPELL_EFFECT_SCHOOL_DAMAGE){
        SpellEntry spell;spell.Id=id;spell.Effect[0]=effect;spells[id]=spell;bot.learned[id]={};
    };
    check(allowed(),"equal remaining HP damage budget releases");
    target.elite=true;check(allowed(),"legacy non-area elite HP proof remains unchanged");target.elite=false;
    target.tank=1099;check(!allowed(),"below HP budget holds");
    target.tank=1101;check(allowed(),"above HP budget releases");
    target.tank=0;target.manager.mine=0;check(!allowed(),"zero tank threat preserves opening");
    target.tank=100;target.manager.mine=100;check(!allowed(),"no positive threat room holds");
    target.tank=1100;target.manager.mine=1000;
    creaturecombat::ruleEnabled=true;check(!allowed(),"explicit threat mechanism retained");
    creaturecombat::ruleEnabled=false;target.ranked=true;check(!allowed(),"Nth tank ceiling retained");
    target.ranked=false;target.health=0;check(!allowed(),"zero health rejected");target.health=100;
    target.tank=INFINITY;check(!allowed(),"infinite tank rejected");target.tank=1100;
    target.manager.mine=NAN;check(!allowed(),"NaN self rejected");target.manager.mine=1000;
    check(!AttackAction::CanFinishWithinTankThreat(nullptr,&bot,&target),"missing AI rejected");
    target.inMap=false;check(!allowed(),"other map rejected");target.inMap=true;
    bot.tankRole=true;check(!allowed(),"tank role excluded");bot.tankRole=false;
    bot.healRole=true;check(!allowed(),"healer role excluded");bot.healRole=false;

    bot.hasThreatAura=true;for(float& rate:bot.m_threatModifier)rate=0.7f;
    target.tank=1070;check(allowed(),"active Salvation applies to white damage budget");
    target.tank=1069;check(!allowed(),"Salvation budget boundary");
    learn(100);sSpellMgr.entries[100].multiplier=2;
    target.tank=1140;check(allowed(),"actual spell threat multiplier plus Salvation");
    target.tank=1139;check(!allowed(),"high threat spell dominates white damage");
    SpellModifier modifier;modifier.isFinite=false;modifier.value=-20;modifier.appliesTo=100;bot.m_spellMods[SPELLMOD_THREAT].push_back(&modifier);
    target.tank=1113;check(allowed(),"actual spell mod reduces damage threat");
    target.tank=1111;check(!allowed(),"spell mod budget remains bounded");
    check(modifier.charges==2&&bot.removedCharges==0,"prediction never consumes finite modifiers");
    modifier.isFinite=true;Aura finiteAura;finiteAura.mod=&modifier;bot.pctAuras.push_back(&finiteAura);
    target.tank=2000;check(!allowed(),"finite threat modifier cannot prove whole-HP bound");
    check(AttackAction::DamageThreat(&bot,&target,&spells[100],100,false)>0,
        "single-damage prediction supports finite modifiers");
    check(modifier.charges==2&&bot.removedCharges==0,"single-damage prediction preserves finite charges");
    bot.pctAuras.clear();modifier.isFinite=false;
    modifier.type=SPELLMOD_FLAT;modifier.value=10;target.tank=2000;
    check(!allowed(),"positive flat spell mod rejects unsupported bound");
    modifier.value=-10;check(allowed(),"negative flat mod safely ignored in upper bound");
    bot.m_spellMods[SPELLMOD_THREAT].clear();
    sSpellMgr.entries[100].threat=1;check(!allowed(),"additional spell threat rejects bound");
    sSpellMgr.entries[100].threat=0;sSpellMgr.entries[100].ap_bonus=0.1f;
    check(!allowed(),"AP bonus threat rejects bound");sSpellMgr.entries[100].ap_bonus=0;
    spells[100].Effect[1]=SPELL_EFFECT_THREAT;check(!allowed(),"additional threat effect rejects bound");
    spells[100].Effect[1]=0;
    bot.criticalThreat=2;target.tank=1280;check(allowed(),"core critical threat modifier included");
    target.tank=1279;check(!allowed(),"critical threat upper bound enforced");bot.criticalThreat=1;
    spells[100].Effect[0]=0;spells[100].EffectTriggerSpell[0]=101;learn(101);
    bot.learned.erase(101);sSpellMgr.entries[101].multiplier=3;
    target.tank=1210;check(allowed(),"trigger child damage included");
    target.tank=1209;check(!allowed(),"trigger child can dominate learned parent");
    spells[101].EffectTriggerSpell[0]=100;target.tank=1300;check(allowed(),"trigger cycles terminate");
    bot.learned.clear();learn(27243);learn(27285);bot.learned.erase(27285);
    sSpellMgr.entries[27285].multiplier=4;target.tank=1280;
    check(allowed(),"scripted Seed explosion included");target.tank=1279;
    check(!allowed(),"Seed explosion is not guessed from learned aura");
    bot.learned[27243].disabled=true;target.tank=1070;
    check(allowed(),"disabled spell excluded");
    bot.learned[27243].disabled=false;bot.learned[27243].state=PLAYERSPELL_REMOVED;
    check(allowed(),"removed spell excluded");
    bot.learned.clear();learn(300);sSpellMgr.entries[300].multiplier=0;
    target.tank=1070;check(allowed(),"zero spell multiplier retained");
    sSpellMgr.entries[300].multiplier=NAN;check(!allowed(),"invalid spell multiplier holds");
    bot.learned.clear();bot.learned[999]={};target.tank=1001;
    check(!allowed(),"cheap white-hit rejection precedes unknown spellbook");
    target.tank=2000;check(!allowed(),"missing spell data cannot prove bound");

    bot=Player();target=Creature();spells.clear();sSpellMgr.entries.clear();
    ai::combatmovement::state={};   // 仇恨门锁存：每个场景重新起算
    Player tank;tank.tankRole=true;GroupReference tankRef{&tank,nullptr};Group group{&tankRef};
    bot.group=&group;worldMap=Map();
    target.tank=1050;target.manager.mine=1000;
    learn(400);spells[400].EffectImplicitTargetA[0]=TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC;
    sSpellMgr.entries[400].multiplier=0.5f;
    learn(401);sSpellMgr.entries[401].threat=1;
    auto spellAllowed=[&](uint32 id){return AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells.at(id));};
    auto wait=[&](uint32 id){return AttackAction::WaitingForTankThreat(&ai,&bot,&target,&spells.at(id));};
    check(AttackAction::IsDamageArea(&spells[400]),"direct area damage recognized");
    check(!allowed(),"legacy proof still includes white hits and unrelated spellbook");
    check(!spellAllowed(400)&&!wait(400),"non-elite area releases below 100 percent even when the HP margin proof rejects");
    target.tank=1055;
    check(spellAllowed(400),"spell proof includes margin but ignores white hits and unrelated extra threat spell");
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target),"opening lead no longer holds a single-target fight at 95 percent");
    uint32 holds=ai::combatmovement::state.threatHolds;
    check(!wait(400),"area cast releases below the 100 percent line");
    check(ai::combatmovement::state.threatHolds==holds,"released area cast does not count a threat hold");
    target.tank=1000;check(wait(400),"area cast holds at the 100 percent line");target.tank=1055;
    learn(402);sSpellMgr.entries[402].multiplier=0.1f;
    check(spellAllowed(402),"isolated single target damage fits arithmetic bound");
    check(!AttackAction::IsDamageArea(&spells[402])&&!wait(402),"single target cast releases below the 100 percent line");
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target,nullptr),"null spell shares the 100 percent line");
    sSpellMgr.entries[400].threat=1;target.elite=true;
    check(wait(400),"elite area fixed extra threat keeps the conservative hold");
    sSpellMgr.entries[400].threat=0;sSpellMgr.entries[400].ap_bonus=0.1f;
    check(wait(400),"elite area AP bonus threat keeps the conservative hold");sSpellMgr.entries[400].ap_bonus=0;
    spells[400].Effect[1]=SPELL_EFFECT_THREAT_ALL;
    check(wait(400),"elite area additional threat effect keeps the conservative hold");
    spells[400].Effect[1]=0;target.elite=false;
    creaturecombat::ruleEnabled=true;
    check(!spellAllowed(400)&&!wait(400),"explicit rule rejects the HP proof while the 100 percent line still releases");
    creaturecombat::ruleEnabled=false;target.ranked=true;
    check(!spellAllowed(400)&&!wait(400),"ranked ceiling rejects the HP proof while the 100 percent line still releases");target.ranked=false;
    target.health=100000;target.tank=4000;
    check(!spellAllowed(400)&&!wait(400),"ordinary gate passing never requires new HP proof");
    target.tank=1201;
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target)&&!wait(400),"single target and area share the 100 percent line at 94 percent");
    target.tank=1000;check(wait(400),"area ranged 100 percent equality holds");
    target.tank=1320;check(!wait(400),"area 132 percent gate already released on the 100 percent line");
    target.tank=1321;check(!wait(400),"area keeps releasing above 132 percent");
    target.manager.mine=0;target.tank=201;
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target)&&wait(400),"area opening margin preserves the single target 200 lead");
    target.tank=220;check(wait(400),"area opening equality holds at 220");
    target.tank=221;check(!wait(400),"area opening releases immediately above 220");
    target.tank=0;target.manager.mine=0;
    worldMap.dungeon=false;worldMap.continent=true;
    check(!AttackAction::ShouldControlThreat(&ai,&bot,&target)&&!wait(400),"ordinary outdoor mob keeps exemption");
    target.elite=true;check(wait(400),"outdoor elite retains ordinary threat control");
    worldMap.continent=false;check(!wait(400),"unsupported non dungeon map keeps exemption");
    worldMap=Map();target.elite=false;target.health=100;
    check(wait(400),"dungeon mob still needs positive tank threat");
    learn(10,SPELL_EFFECT_PERSISTENT_AREA_AURA);spells[10].EffectApplyAuraName[0]=SPELL_AURA_PERIODIC_DAMAGE;
    learn(42208);spells[42208].EffectImplicitTargetB[0]=TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC;
    learn(42198);spells[42198].EffectImplicitTargetB[0]=TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC;
    learn(6141,SPELL_EFFECT_PERSISTENT_AREA_AURA);spells[6141].EffectApplyAuraName[0]=SPELL_AURA_PERIODIC_DAMAGE;
    check(!wait(10),"rank one Blizzard explicitly skips threat");
    check(!wait(42208),"rank one Blizzard damage trigger explicitly skips threat");
    check(wait(42198),"higher Blizzard damage trigger keeps threat gate");
    check(wait(6141),"higher Blizzard rank keeps threat gate");
    target.tank=1050;target.manager.mine=1000;
    check(AttackAction::IsDamageArea(&spells[10])&&AttackAction::IsDamageArea(&spells[6141]),"ground persistent area damage recognized");
    target.elite=true;
    gAreaOverdrawForTest=true;
    check(!spellAllowed(400)&&wait(400),"elite cannot borrow the HP tail window and holds on any overdraw");
    gAreaOverdrawForTest=false;
    check(!spellAllowed(400)&&!wait(400),"elite area releases when no target in the footprint overdraws");
    check(spellAllowed(402),"single-target elite HP proof remains unchanged");
    check(!wait(10)&&!wait(42208),"rank one Blizzard utility stays exempt even for elite AOE");
    target.health=1;gAreaOverdrawForTest=true;
    check(!spellAllowed(400)&&wait(400),"one HP elite cannot claim lethal HP exemption while the area overdraws");
    gAreaOverdrawForTest=false;target.health=100;
    target.tank=2501;spells[400].EffectBasePoints[0]=1999;spells[400].EffectBaseDice[0]=1;
    gAreaOverdrawForTest=true;
    check(wait(400),"elite area holds when any target overdraws even with a passing current lead");
    gAreaOverdrawForTest=false;
    check(AttackAction::AreaDamageThreat(&bot,&target,&spells[400])==1500,"full direct max-roll crit uses spell threat multiplier");
    target.tank=3301;check(!wait(400),"elite releases when no target in the footprint overdraws");
    target.tank=3300;gAreaOverdrawForTest=true;
    check(wait(400),"controlled per-target overdraw holds the elite cast");
    gAreaOverdrawForTest=false;check(!wait(400),"clear per-target footprint releases the elite cast");
    target.tank=NAN;check(!wait(400),"invalid tank threat no longer participates in the per-target area line");target.tank=3000;
    spells[400].Effect[0]=SPELL_EFFECT_WEAPON_DAMAGE;
    check(std::isnan(AttackAction::AreaDamageThreat(&bot,&target,&spells[400]))&&wait(400),
        "unmodeled weapon area damage holds elite without inventing a budget");
    spells[400].Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
    spells[400].Effect[1]=SPELL_EFFECT_SCRIPT_EFFECT;
    check(std::isnan(AttackAction::AreaDamageThreat(&bot,&target,&spells[400]))&&wait(400),
        "script-bearing elite damage AOE cannot receive invented zero extra threat");
    spells[400].Effect[1]=SPELL_EFFECT_DUMMY;
    check(std::isnan(AttackAction::AreaDamageThreat(&bot,&target,&spells[400])),"dummy damage branch remains unmodeled");
    spells[400].Effect[1]=0;
    modifier=SpellModifier();modifier.appliesTo=400;modifier.value=-50;finiteAura.mod=&modifier;
    bot.pctAuras.push_back(&finiteAura);bot.m_spellMods[SPELLMOD_THREAT].push_back(&modifier);
    target.tank=10000;
    check(wait(400)&&modifier.charges==2&&bot.removedCharges==0,"finite threat reduction cannot underprice elite full-cast budget or consume charges");
    bot.pctAuras.clear();bot.m_spellMods[SPELLMOD_THREAT].clear();target.tank=3000;
    target.ignoresThreat=true;target.noThreatWait=true;target.level=1;gAreaOverdrawForTest=true;
    check(wait(400),"DB ignore threat no-wait and grey elite cannot bypass AOE overdraw safety");
    target.ordered=true;target.inCombat=false;
    check(wait(400),"unengaged ordered elite cannot bypass AOE overdraw safety");
    gAreaOverdrawForTest=false;
    target.noThreat=true;check(!wait(400),"native threat-free encounter mechanic retained");target.noThreat=false;
    target.ignoresThreat=false;target.noThreatWait=false;target.level=70;target.ordered=false;target.inCombat=true;
    spells[400].EffectBasePoints[0]=0;spells[400].EffectBaseDice[0]=0;
    target.elite=false;target.tank=1055;
    learn(410,SPELL_EFFECT_PERSISTENT_AREA_AURA);spells[410].EffectTriggerSpell[0]=411;
    learn(411);bot.learned.erase(411);sSpellMgr.entries[411].multiplier=0.5f;
    check(AttackAction::IsDamageArea(&spells[410]),"ground area root inherits scope into damage child");
    check(spellAllowed(410),"trigger root HP proof includes child coefficient");
    sSpellMgr.entries[411].multiplier=0.51f;check(!spellAllowed(410),"trigger damage cannot exceed the remaining HP threat room");
    sSpellMgr.entries[411].multiplier=0.5f;sSpellMgr.entries[410].threat=1;
    check(!spellAllowed(410),"trigger-only root fixed threat cannot be hidden by the damage child");
    sSpellMgr.entries[410].threat=0;spells[411].EffectTriggerSpell[0]=410;
    check(spellAllowed(410),"area trigger cycle terminates with a valid HP proof");spells[411].EffectTriggerSpell[0]=0;
    learn(412,0);spells[412].EffectTriggerSpell[0]=400;
    check(AttackAction::IsDamageArea(&spells[412])&&!wait(412),"single target root can trigger area damage");
    learn(420);spells[420].Effect[1]=SPELL_EFFECT_PERSISTENT_AREA_AURA;
    check(!AttackAction::IsDamageArea(&spells[420])&&!wait(420),"unrelated area nondamage effect keeps the single-target 100 percent gate");
    learn(421,0);spells[421].EffectChainTarget[0]=3;
    check(!AttackAction::IsDamageArea(&spells[421]),"nondamage chain does not become damage area");
    learn(430);spells[430].EffectChainTarget[0]=3;sSpellMgr.entries[430].multiplier=0.5f;
    check(AttackAction::IsDamageArea(&spells[430])&&!wait(430),"chain damage shares specific spell HP release");
    spells[430].EffectChainTarget[0]=1;
    check(!AttackAction::IsDamageArea(&spells[430])&&!wait(430),"one target chain field keeps the single-target 100 percent gate");
    learn(450,0);spells[450].EffectTriggerSpell[0]=451;spells[450].EffectTriggerSpell[1]=452;
    learn(451,0);spells[451].EffectTriggerSpell[0]=453;
    learn(452,SPELL_EFFECT_PERSISTENT_AREA_AURA);spells[452].EffectTriggerSpell[0]=453;
    learn(453);sSpellMgr.entries[453].multiplier=0.5f;
    check(AttackAction::IsDamageArea(&spells[450])&&!wait(450),"shared child visited through single target and area paths");
    learn(27243,0);spells[27243].EffectApplyAuraName[0]=SPELL_AURA_PERIODIC_DAMAGE;
    learn(27285);bot.learned.erase(27285);
    spells[27285].EffectImplicitTargetA[0]=TARGET_ENUM_UNITS_ENEMY_AOE_AT_SRC_LOC;
    sSpellMgr.entries[27243].multiplier=0.1f;sSpellMgr.entries[27285].multiplier=0.5f;
    check(AttackAction::IsDamageArea(&spells[27243])&&!wait(27243),"scripted Seed explosion makes learned DoT an area cast");
    sSpellMgr.entries[27285].multiplier=0.51f;
    check(!spellAllowed(27243),"Seed explosion coefficient cannot exceed the remaining HP threat room");
    spells.erase(27285);check(!spellAllowed(27243),"missing Seed explosion cannot establish the HP release");
    modifier=SpellModifier();modifier.value=-50;modifier.appliesTo=400;
    bot.m_spellMods[SPELLMOD_THREAT].push_back(&modifier);finiteAura.mod=&modifier;bot.pctAuras.push_back(&finiteAura);
    check(!spellAllowed(400),"finite threat reduction cannot prove the area HP bound");
    check(modifier.charges==2&&bot.removedCharges==0,"area proof never consumes finite charges");
    bot.pctAuras.clear();modifier.isFinite=false;modifier.type=SPELLMOD_FLAT;modifier.value=1;
    check(!spellAllowed(400),"positive flat threat mod rejects the area HP bound");
    bot.m_spellMods[SPELLMOD_THREAT].clear();
    bot.hasThreatAura=true;for(float& rate:bot.m_threatModifier)rate=0.7f;
    target.tank=1039;check(spellAllowed(400),"area HP proof uses core Salvation school modifier with margin");
    target.tank=1038;check(!spellAllowed(400),"area Salvation margin boundary rejects the HP proof");
    bot.criticalThreat=2;target.tank=1077;
    check(spellAllowed(400),"area HP proof includes core critical threat multiplier");
    target.tank=1076;check(!spellAllowed(400),"area critical threat margin boundary rejects the HP proof");
    check(!AttackAction::IsDamageArea(nullptr),"missing spell cannot be an area cast");
    // Static weights come from actual repository spell_template rows; timing
    // and geometry stores come from x64_Debug DBC. No encounter simulation.
    bot=Player();target=Creature();spells.clear();sSpellMgr.entries.clear();sSpellMgr.roots.clear();
    ai::combatmovement::state={};   // 仇恨门锁存：每个场景重新起算
    LoadAreaData();ObjectAccessor::units[target.guid]=&target;
    auto near=[](float value,double expected){return std::fabs(double(value)-expected)<0.00001;};
    auto weight=[&](uint32 id){return AttackAction::AreaDamageWeight(&spells.at(id));};
    check(near(weight(27085),184.0),"actual rank seven Blizzard periodic-trigger weight");
    check(near(weight(6141),44.0),"actual rank two Blizzard periodic-trigger weight");
    check(near(weight(5740),21.0),"actual Rain of Fire four ticks over eight seconds");
    check(near(weight(27022),105.0),"actual Volley six ticks over six seconds");
    check(near(weight(27012),206.0),"actual Hurricane ten ticks over ten seconds");
    check(near(weight(27243),1122.0),"actual Seed full DoT plus one average explosion over cast time");
    check(weight(10)==0&&weight(42208)==0,"rank one Blizzard root and damage excluded from weights");
    check(weight(42198)==0,"durationless channel trigger requires its actual casting root");
    check(weight(27285)==0,"instant explosion without cast occupancy needs its actual root");
    check(near(AttackAction::AreaDamageShare(&bot,&target,&spells[27085]),1.0),"no other contributors keeps all HP");
    Player peer,third;peer.guid=2;third.guid=3;peer.ai=&ai;third.ai=&ai;
    GroupReference selfRef{&bot,nullptr},peerRef{&peer,&selfRef},thirdRef{&third,&peerRef};
    Group shareGroup{&peerRef};bot.group=&shareGroup;peer.group=&shareGroup;third.group=&shareGroup;
    Spell peerCast,thirdCast;peerCast.m_spellInfo=&spells[27085];peer.casts[CURRENT_CHANNELED_SPELL]=&peerCast;
    auto share=[&](uint32 id){return AttackAction::AreaDamageShare(&bot,&target,&spells.at(id));};
    check(AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"ground channel actual destination can hit monster");
    check(near(share(27085),0.5),"same skill two players split one skill-group share");
    peer.casts[CURRENT_GENERIC_SPELL]=&peerCast;
    check(near(share(27085),0.5),"one player in two spell slots counted once");peer.casts[CURRENT_GENERIC_SPELL]=nullptr;
    check(near(share(27243),1122.0/(1122.0+184.0)),"different skill groups normalize real static damage weights");
    thirdCast.m_spellInfo=&spells[27243];thirdCast.m_targets.unit=&target;
    third.casts[CURRENT_GENERIC_SPELL]=&thirdCast;shareGroup.first=&thirdRef;
    check(near(share(6141),114.0/(114.0+1122.0)/2),"ranks share one root group with average weight then split its people");
    check(near(share(27085),184.0/(184.0+1122.0)/2),"another same-rank member does not multiply skill-group weight");
    shareGroup.first=&peerRef;
    peerCast.m_targets.m_targetMask=0;check(share(27243)==1.0f,"ground cast without its destination excluded");peerCast.m_targets.m_targetMask=TARGET_FLAG_DEST_LOCATION;
    peerCast.m_targets.x=100;
    check(share(27243)==1.0f,"cast whose footprint misses monster excluded");peerCast.m_targets.x=0;
    target.x=9;target.reach=1;check(AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"ground radius includes monster combat reach");target.x=9.01f;check(!AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"ground radius beyond combat reach excludes monster");target.x=0;target.reach=0;
    target.los=false;check(share(27243)==1.0f,"blocked line of sight excluded");target.los=true;
    target.immuneSchool=true;check(share(27243)==1.0f,"school immune monster excludes cast");target.immuneSchool=false;
    target.immuneEffect=true;check(share(27243)==1.0f,"damage effect immunity excludes cast");target.immuneEffect=false;
    target.evade=true;check(share(27243)==1.0f,"evading monster excludes cast");target.evade=false;
    peer.inMap=false;check(share(27243)==1.0f,"other map player excluded");peer.inMap=true;
    peer.alive=false;check(share(27243)==1.0f,"dead player excluded");peer.alive=true;
    peer.world=false;check(share(27243)==1.0f,"out of world player excluded");peer.world=true;
    peer.teleporting=true;check(share(27243)==1.0f,"teleporting player excluded");peer.teleporting=false;
    peer.tankRole=true;check(share(27243)==1.0f,"tank excluded from allocation");peer.tankRole=false;
    peer.healRole=true;check(share(27243)==1.0f,"healer excluded from allocation");peer.healRole=false;
    ai.aoe=false;check(share(27243)==1.0f,"player without aoe strategy excluded");ai.aoe=true;
    peer.ai=nullptr;check(share(27243)==1.0f,"human without bot AI excluded");peer.ai=&ai;
    peerCast.state=SPELL_STATE_CHANNELING;check(near(share(27243),1122.0/(1122.0+184.0)),"real channeling state contributes to damage share");
    peerCast.state=SPELL_STATE_FINISHED;check(share(27243)==1.0f,"finished cast excluded");peerCast.state=SPELL_STATE_CASTING;
    peerCast.m_spellInfo=&spells[10];check(share(27243)==1.0f,"rank one Blizzard contributor excluded");
    check(share(10)==0&&share(42208)==0,"rank one utility budget is zero");
    peerCast.m_spellInfo=&spells[27085];bot.casts[CURRENT_CHANNELED_SPELL]=&peerCast;
    check(near(share(42198),0.5),"trigger damage normalizes to own current root channel");bot.casts[CURRENT_CHANNELED_SPELL]=nullptr;
    SpellEntry chainSpell;chainSpell.Id=90003;chainSpell.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
    chainSpell.EffectBasePoints[0]=99;chainSpell.EffectBaseDice[0]=1;chainSpell.StartRecoveryTime=1500;
    chainSpell.EffectChainTarget[0]=3;chainSpell.EffectImplicitTargetA[0]=TARGET_UNIT_ENEMY;chainSpell.rangeIndex=4;
    Spell chainCast;chainCast.m_spellInfo=&chainSpell;Creature opener;opener.guid=4;ObjectAccessor::units[opener.guid]=&opener;opener.x=5;chainCast.m_targets.unit=&opener;
    target.x=14;
    check(AttackAction::AreaCastCanHit(&peer,&target,&chainCast),"chain uses actual first jump anchor and radius");
    target.x=16;
    check(!AttackAction::AreaCastCanHit(&peer,&target,&chainCast),"unproven later chain jump excluded");target.x=0;
    peerCast.m_spellInfo=&spells[27243];peerCast.m_targets.unit=&target;
    check(AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"Seed cast uses actual target explosion center");

    peerCast.m_targets.unit=&opener;
    check(AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"Seed resolves live primary anchor by GUID");
    ObjectAccessor::units.erase(opener.guid);
    check(!AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"despawned primary GUID excludes Seed despite cached unit pointer");
    ObjectAccessor::units[opener.guid]=&opener;peerCast.m_targets.unit=&target;
    target.x=50;peerCast.m_targets.x=50;
    check(!AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"out of range Seed center excludes cast");target.x=0;
    peerCast.m_targets.unit=nullptr;
    check(!AttackAction::AreaCastCanHit(&peer,&target,&peerCast),"Seed without unit anchor excluded");peerCast.m_targets.unit=&target;
    SpellAuraHolder seedAura{&spells[27243],peer.guid};target.holders.emplace(27243,&seedAura);
    peer.casts[CURRENT_CHANNELED_SPELL]=nullptr;
    check(near(share(27243),0.5),"completed Seed aura remains a contributor on this monster");
    target.immuneEffect=true;check(share(27243)==1.0f,"Seed aura with ineffective explosion excluded");target.immuneEffect=false;
    peer.casts[CURRENT_GENERIC_SPELL]=&peerCast;
    check(near(share(27243),0.5),"Seed cast plus own aura counts that player once");peer.casts[CURRENT_GENERIC_SPELL]=nullptr;
    seedAura.caster=99;check(share(27243)==1.0f,"Seed aura from different player does not count peer");seedAura.caster=peer.guid;
    target.holders.clear();check(share(27243)==1.0f,"no Seed aura and no current cast cannot contribute");
    SpellEntry unknown=spells[27285];unknown.Id=90001;unknown.Effect[0]=SPELL_EFFECT_WEAPON_DAMAGE;spells[90001]=unknown;
    check(weight(90001)==0&&share(90001)==1.0f,"unknown static damage keeps own complete HP budget");
    peerCast.m_spellInfo=&spells[90001];peer.casts[CURRENT_GENERIC_SPELL]=&peerCast;
    check(share(27243)==1.0f,"unknown other-player damage excluded without invented weight");
    peer.casts[CURRENT_GENERIC_SPELL]=nullptr;
    uint32 saved=spells[27085].EffectTriggerSpell[1];spells[27085].EffectTriggerSpell[1]=90002;
    check(weight(27085)==0,"missing damage trigger cannot earn a share");spells[27085].EffectTriggerSpell[1]=saved;
    spells[27285].EffectTriggerSpell[1]=27243;spells[27285].Effect[1]=SPELL_EFFECT_TRIGGER_SPELL;
    check(weight(27243)==0,"cyclic Seed trigger data terminates without infinite explosions");
    spells[27285].EffectTriggerSpell[1]=0;spells[27285].Effect[1]=0;
    // GCD remains the minimum occupancy for a nonchanneled DoT, while a channel
    // occupies its full duration even if its initial cast is instant.
    spells[27243].CastingTimeIndex=1;
    check(near(weight(27243),2244.0/1.5),"instant DoT divides complete damage by real GCD");
    spells[27243].CastingTimeIndex=5;
    peerCast.m_spellInfo=&spells[27085];peer.casts[CURRENT_CHANNELED_SPELL]=&peerCast;
    peerCast.m_targets.x=0;peerCast.m_targets.unit=nullptr;
    target.health=100;target.manager.mine=1000;target.tank=1055;
    check(AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells[27085]),"AOE tail gate applies allocated half-HP damage budget");
    target.elite=true;
    check(!AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells[27085]),"active peer cannot allocate elite HP");
    check(near(AttackAction::AreaDamageThreat(&bot,&target,&spells[27085]),1472),"actual Blizzard projects all eight ticks");
    std::cout<<"preview Blizzard="<<AttackAction::AreaDamageThreat(&bot,&target,&spells[27085])
        <<" Seed2="<<AttackAction::AreaDamageThreat(&bot,&target,&spells[27285],2)<<"\n";
    check(near(AttackAction::AreaDamageThreat(&bot,&target,&spells[27285],2),3870),"Seed projects two maximum-roll critical explosions without HP truncation");
    bot.damageDone=2;target.damageTaken=1.5f;
    check(near(AttackAction::AreaDamageThreat(&bot,&target,&spells[27085]),4416),"area projection includes caster and victim damage bonuses");
    bot.damageDone=1;target.damageTaken=1;target.elite=false;
    target.tank=1054;
    check(!AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells[27085]),"allocated threat budget boundary retained");
    target.tank=1055;bot.hasThreatAura=true;for(float& rate:bot.m_threatModifier)rate=0.7f;
    target.tank=1039;
    check(AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells[27085]),"allocated HP still uses shared core Salvation coefficient");
    bot.criticalThreat=2;target.tank=1077;
    check(AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target,&spells[27085]),"allocated HP includes critical-threat multiplier without multiplying critical damage");
    selfRef.following=&tankRef;PlayerbotAI::trace=true;
    // [2026-12-11 站长口径] 停手线改成 100% 后，"hold 且剩余 HP 能收尾" 同时成立
    //   已经不可能（hold 要求 self >= tank，收尾要求 tank - self > 0），
    //   AOE-HP-ALLOW 打点因此不可达；这里改成负向断言证明它不会出现。
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target,&spells[27085])&&sLog.hpAllows==0,
        "100 percent hold and HP tail window are mutually exclusive: no HP allowance trace");
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target,&spells[27085])&&sLog.hpAllows==0,
        "HP allowance trace stays absent across repeated ticks");
    target.guid=99;
    check(!AttackAction::WaitingForTankThreat(&ai,&bot,&target,&spells[27085])&&sLog.hpAllows==0,
        "different target still receives no HP allowance trace");
    PlayerbotAI::trace=false;
    std::cout<<"weights Blizzard="<<weight(27085)<<" Rain="<<weight(5740)<<" Volley="<<weight(27022)
        <<" Hurricane="<<weight(27012)<<" Seed="<<weight(27243)<<"\n";

    // Real classifier and admission functions, with explicit world/group stubs.
    // Height changes represent flight/landed inputs, not a live encounter. The
    // Player aura holders stay empty: P2 admission cannot require a gravity aura.
    Player kaelBot,kaelTank;PlayerbotAI kaelAI;Creature kael;
    kael.map=kaelBot.map=kaelTank.map=585;kael.entry=24664;kael.elite=true;kael.worldBoss=true;
    kael.maxHealth=100000;kael.health=100000;kaelTank.tankRole=true;
    GroupReference kaelTankRef{&kaelTank,nullptr};Group kaelGroup{&kaelTankRef};
    kaelBot.group=&kaelGroup;
    SpellEntry const* kaelArea=&spells.at(27085);
    auto kaelHolds=[&]{
        return AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&kael)
            && AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&kael,true)
            && AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&kael)
            && AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&kael,kaelArea);
    };
    auto kaelReleases=[&]{
        return !AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&kael)
            && !AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&kael,true)
            && !AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&kael)
            && !AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&kael,kaelArea);
    };
    check(AttackAction::IsEliteThreatTarget(&kael)&&AttackAction::IsDamageArea(kaelArea),
        "Kael fixture exercises strict elite AOE admission");
    check(!kaelthas::PhaseTwo(nullptr)&&!encountertactics::IgnoresThreat(nullptr),
        "missing Kael target cannot receive encounter exemption");
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "Kael P1 normal and strict AOE still hold with zero tank threat");
    kael.health=50001;
    check(!kaelthas::PhaseTwo(&kael)&&kaelHolds(),"Kael just above 50 percent keeps threat gate");
    kael.health=50000;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "Kael exactly 50 percent keeps normal and strict AOE threat gates");
    kael.health=49999;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "Kael below 50 percent before successful P2 transition still holds threat");
    kael.unitState=UNIT_STAT_NO_COMBAT_MOVEMENT;
    check(kaelthas::PhaseTwo(&kael)&&encountertactics::IgnoresThreat(&kael)&&kaelReleases(),
        "Kael native P2 state releases both gates with no tank threat");
    kael.health=100000;
    check(kaelthas::PhaseTwo(&kael)&&kaelReleases(),"Kael native P2 state does not depend on current health");
    kael.health=49999;
    kael.manager.mine=100000000;
    check(kaelReleases(),"Kael P2 high personal threat cannot hold either production waiting path");
    kael.ranked=true;creaturecombat::ruleEnabled=true;
    check(kaelReleases(),"Kael P2 encounter exemption precedes configured and ranked ceilings");
    kael.ranked=false;creaturecombat::ruleEnabled=false;
    kael.z=kaelBot.z=20;
    check(kaelBot.holders.empty()&&kaelthas::PhaseTwo(&kael)&&kaelReleases(),
        "Kael P2 flight-height inputs release without a player gravity aura");
    kael.z=kaelBot.z=0;
    check(kaelBot.holders.empty()&&kaelthas::PhaseTwo(&kael)&&kaelReleases(),
        "Kael P2 landed feedback interval releases without a player gravity aura");
    // A reset clears the DPS's accumulated threat together with P2, so the
    // following P1 checks model a fresh pull rather than the high-threat probe.
    kael.manager.mine=0;kael.inCombat=false;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "Kael disengage clears P2 exemption even while health remains low");
    kael.unitState=0;kael.inCombat=true;
    check(!kaelthas::PhaseTwo(&kael)&&kaelHolds(),"Kael reset clears P2 state even before health restoration");
    kael.health=100000;
    check(!kaelthas::PhaseTwo(&kael)&&kaelHolds(),"Kael reset and new P1 pull retain threat control");
    kael.health=49999;
    kael.unitState=UNIT_STAT_NO_COMBAT_MOVEMENT;
    check(kaelthas::PhaseTwo(&kael)&&kaelReleases(),"Kael next P2 pull reacquires exemption without sticky state");
    kael.alive=false;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelReleases(),
        "dead Kael has no P2 exemption and existing stale-target guard releases waiting");
    kael.alive=true;kael.world=false;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelReleases(),
        "despawned Kael has no P2 exemption and existing stale-target guard releases waiting");
    kael.world=true;kael.map=kaelBot.map=584;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "Kael entry on another map cannot bypass normal or strict AOE threat");
    kael.map=kaelBot.map=585;kael.entry=24674;
    check(!kaelthas::PhaseTwo(&kael)&&!encountertactics::IgnoresThreat(&kael)&&kaelHolds(),
        "other creature on map 585 cannot borrow Kael P2 exemption");
    Player kaelImpostor;kaelImpostor.map=585;kaelImpostor.entry=24664;kaelImpostor.health=1;
    kaelImpostor.unitState=UNIT_STAT_NO_COMBAT_MOVEMENT;
    check(!kaelthas::PhaseTwo(&kaelImpostor)&&!encountertactics::IgnoresThreat(&kaelImpostor),
        "player carrying Kael map and entry values cannot receive P2 exemption");
    Creature zuljin;zuljin.entry=23863;zuljin.map=kaelBot.map=kaelTank.map=568;
    zuljin.health=990327;zuljin.maxHealth=1707300;zuljin.elite=true;zuljin.worldBoss=true;
    sPlayerbotAIConfig.waitForAttackThreatLead=3000;
    zuljin.tank=1435.5f;zuljin.manager.mine=0;
    SpellEntry eagleForm;eagleForm.Id=42606;
    SpellAuraHolder eagleAura{&eagleForm,0};
    auto zuljinHolds=[&]{return AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&zuljin);};
    check(!encountertactics::IgnoresThreat(&zuljin)&&zuljinHolds(),
        "Zuljin ordinary phases retain threat control below the opening lead");
    zuljin.holders.emplace(42606,&eagleAura);
    check(encountertactics::IgnoresThreat(&zuljin)&&!zuljinHolds(),
        "Zuljin eagle form releases actual low-threat deadlock");
    check(!AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&zuljin,kaelArea),
        "Zuljin eagle exemption also reaches resolved spell admission");
    zuljin.holders.clear();
    check(!encountertactics::IgnoresThreat(&zuljin)&&zuljinHolds(),
        "leaving eagle form immediately restores threat control");
    zuljin.holders.emplace(42606,&eagleAura);zuljin.inCombat=false;
    check(!encountertactics::IgnoresThreat(&zuljin),"reset cannot retain eagle threat exemption");
    zuljin.inCombat=true;zuljin.entry=23878;
    check(!encountertactics::IgnoresThreat(&zuljin),"another actor cannot borrow eagle exemption");
    Creature bone;bone.entry=17261;bone.map=kaelBot.map=kaelTank.map=532;
    bone.elite=true;bone.health=bone.maxHealth=10000;bone.tank=0;bone.manager.mine=5000;
    gAreaOverdrawForTest=true;   // 这一发会越过骷髅的 100% 线
    encountergroup::assigned=true;
    check(AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&bone)
        && AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone,kaelArea),
        "uncollected bones do not acquire the encounter threat exemption");
    nightbane::collected=true;
    check(!AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&bone)
        && !AttackAction::ShouldControlThreat(&kaelAI,&kaelBot,&bone,true),
        "collected bones bypass assigned-owner and strict elite threat control");
    check(!AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone)
        && !AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone,kaelArea),
        "zero tank threat and high DPS threat cannot stop a released bone wave");
    bone.entry=17225;
    check(AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone,kaelArea),
        "Nightbane himself retains the ordinary assigned-owner threat gate");
    bone.entry=17261;bone.map=568;
    check(AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone,kaelArea),
        "another map cannot borrow the skeleton threat exemption");
    bone.map=532;nightbane::collected=false;
    check(AttackAction::WaitingForTankThreat(&kaelAI,&kaelBot,&bone,kaelArea),
        "a new uncollected wave restores the public threat gate");
    gAreaOverdrawForTest=false;
    encountergroup::assigned=false;
    // [2026-12-11 站长口径] 停手/继续同一条线（全职业）：≥100% 停手，<100% 立即恢复；
    //   旧的 100%～90% 保持带（迟滞 latch）已作废。
    {
        bot=Player();target=Creature();spells.clear();sSpellMgr.entries.clear();
        ai::combatmovement::state={};
        Player tank;tank.tankRole=true;GroupReference tankRef{&tank,nullptr};Group group{&tankRef};
        bot.group=&group;worldMap=Map();
        auto gate=[&]{return AttackAction::WaitingForTankThreat(&ai,&bot,&target);};
        target.manager.mine=999;target.tank=1000;
        check(!gate(),"hold line releases below 100 percent");
        target.manager.mine=1000;target.tank=1000;
        check(gate(),"hold line holds at exactly 100 percent");
        target.manager.mine=950;target.tank=1000;
        check(!gate(),"95 percent now releases on the same 100 percent line");
        target.manager.mine=899;target.tank=1000;
        check(!gate(),"hold line releases below 90 percent");
        target.manager.mine=950;target.tank=1000;
        check(!gate(),"released gate stays released in the 95 percent band");
        target.manager.mine=1050;target.tank=1000;
        check(gate(),"gate re-enters above 100 percent");
    }
    std::cout<<"checks="<<checks<<" failures="<<failed<<"\n";return failed?1:0;
}
