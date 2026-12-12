#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "playerbot/TargetRulePolicy.h"
using uint8=std::uint8_t;using uint32=std::uint32_t;
constexpr int MAX_EFFECT_INDEX=3;
constexpr uint32 SPELL_EFFECT_SCHOOL_DAMAGE=2,SPELL_EFFECT_PERSISTENT_AREA_AURA=27,
    SPELL_EFFECT_WEAPON_DAMAGE=58,SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL=17,
    SPELL_EFFECT_NORMALIZED_WEAPON_DMG=121,SPELL_EFFECT_WEAPON_PERCENT_DAMAGE=31,
    SPELL_AURA_PERIODIC_DAMAGE=3,SPELLMOD_RADIUS=0,DIST_CALC_NONE=0,CLASS_PALADIN=2,
    TARGET_FLAG_DEST_LOCATION=64,TYPEID_PLAYER=4,UNIT_STAT_MELEE_ATTACKING=1,CLASS_MAGE=8,SPELL_AURA_MOD_DECREASE_SPEED=33,
    NPC_HATCHLING=23598;
enum SpellEffectIndex {EFFECT_INDEX_0,EFFECT_INDEX_1,EFFECT_INDEX_2};
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL,CURRENT_AUTOREPEAT_SPELL};
// ACTUAL_SPELL_STATE
using SpellCastResult=int;
// Controlled native probe results; only SPELL_CAST_OK drives replacement.
constexpr SpellCastResult SPELL_CAST_OK=0,SPELL_FAILED_DONT_REPORT=1,SPELL_FAILED_NO_POWER=2,
    SPELL_FAILED_OUT_OF_RANGE=3,SPELL_FAILED_LINE_OF_SIGHT=4,SPELL_FAILED_NOT_READY=5,SPELL_FAILED_MOVING=6;
struct ObjectGuid {uint32 value=0;explicit operator bool()const{return value!=0;}bool operator<(ObjectGuid other)const{return value<other.value;}};
struct Unit;struct Player;struct Spell;struct PlayerbotAI;
struct SpellEntry {
    uint32 Id=20,Effect[3]={SPELL_EFFECT_SCHOOL_DAMAGE,0,0},EffectApplyAuraName[3]={},EffectRadiusIndex[3]={1,0,0};
    bool area=true,positive=false,control=false;
};
struct SpellRadiusEntry {float radius=8;};
struct RadiusStore {SpellRadiusEntry radius;SpellRadiusEntry const* LookupEntry(uint32)const{return &radius;}}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* radius){return radius?radius->radius:0;}
struct SpellTargetMgr {static float GetJumpRadius(uint32){return 10;}};
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id)const{return id==27085?10:id;}}sSpellMgr;
struct Map {bool dungeon=true;bool IsDungeon()const{return dungeon;}}worldMap;
struct Unit {
    virtual ~Unit()=default;
    uint32 guid=1,type=1,map=1,entry=1;float x=0,y=0,z=0,reach=0;
    bool alive=true,world=true,hostile=true,immune=false,immuneExplosion=false,los=true,evade=false,eligible=true,cc=false;
    bool held=false,ranked=false,protectedAoe=false,collected=true,engaged=true,seeded=false,melee=false,elite=false;
    unsigned explosionsSeen=0,ignore=0;
    int slow=0;int GetMaxNegativeAuraModifier(uint32)const{return slow;}
    Unit* victim=nullptr;Spell* casts[3]={};unsigned interrupts=0;
    struct Combat {bool evade=false;bool IsInEvadeMode()const{return evade;}}combat;
    Combat& GetCombatManager(){combat.evade=evade;return combat;}
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit* other)const{return map==other->map;}
    uint32 GetGUIDLow()const{return guid;}uint32 GetMapId()const{return map;}uint32 GetEntry()const{return entry;}
    uint32 GetTypeId()const{return type;}ObjectGuid GetObjectGuid()const{return {guid};}
    Map* GetMap()const{return &worldMap;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetCombatReach()const{return reach;}float GetCollisionHeight()const{return 1;}
    float GetDistance(float a,float b,float c,uint32)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}
    float GetDistance(Unit* other)const{return std::sqrt(GetDistance(other->x,other->y,other->z,0));}
    bool IsWithinLOS(float,float,float,bool)const{return los;}
    bool IsWithinLOSInMap(Unit* other,bool)const{return los&&other->los;}
    Unit* GetVictim()const{return victim;}
    bool HasBreakableByDamageCrowdControlAura()const{return cc;}
    bool GetSpellAuraHolder(uint32,ObjectGuid)const{return seeded;}
    Spell* GetCurrentSpell(CurrentSpellTypes slot)const{return casts[slot];}
    void InterruptSpell(CurrentSpellTypes slot,bool){++interrupts;casts[slot]=nullptr;}
    char const* GetName()const{return "fixture-unit";}
    bool hasUnitState(uint32)const{return melee;}void MeleeAttackStop(Unit*){melee=false;}
    void InterruptNonMeleeSpells(bool,uint32);
};
struct Player:Unit {
    PlayerbotAI* ai=nullptr;bool tank=false,healer=false,teleported=false,learnedFull=true,ready=true;
    uint32 playerClass=9;bool learnedSlow=true,improved=true,casting=false,gcd=false;
    Player(){type=TYPEID_PLAYER;}
    PlayerbotAI* GetPlayerbotAI()const{return ai;}
    bool CanAttack(Unit* target)const{return target->hostile;}
    uint32 getClass()const{return playerClass;}
    bool HasSpell(uint32 id)const{return id==27085?learnedFull:learnedSlow;}bool HasOverrideScript(uint32)const{return improved;}
    bool IsSpellReady(uint32)const{return ready;}
    bool IsBeingTeleported()const{return teleported;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}bool HasGCD(SpellEntry const*)const{return gcd;}
    void ApplySpellMod(uint32,uint32,float&,bool){}
    char const* GetName()const{return "fixture";}
};
struct DynamicObject:Unit {};
struct Spell {
    SpellEntry const* m_spellInfo=nullptr;
    SpellState state=SPELL_STATE_CHANNELING;SpellState getState()const{return state;}
    struct Targets {
        Unit* unit=nullptr;Unit* getUnitTarget()const{return unit;}
        ObjectGuid guid;uint32 m_targetMask=TARGET_FLAG_DEST_LOCATION;float x=0,y=0,z=0;
        ObjectGuid getUnitTargetGuid()const{return guid;}
        void getDestination(float& a,float& b,float& c)const{a=x;b=y;c=z;}
    }m_targets;
};
void Unit::InterruptNonMeleeSpells(bool,uint32 id){++interrupts;for(Spell*& spell:casts)if(spell&&spell->m_spellInfo->Id==id)spell=nullptr;}
std::vector<Unit*> worldUnits;
struct ObjectAccessor {
    static Unit* GetUnit(Unit&,ObjectGuid guid){for(Unit* unit:worldUnits)if(unit&&unit->guid==guid.value)return unit;return nullptr;}
};
struct PlayerbotAI {
    Player* bot=nullptr;bool real=false,issued=false,native=true,emits=true;
    SpellCastResult probeResult=SPELL_CAST_OK;
    unsigned probes=0,emissions=0;uint32 emittedId=0;float emittedX=0,emittedY=0,emittedZ=0;
    Player* GetBot()const{return bot;}bool IsRealPlayer()const{return real;}
    bool SkillIssuedThisTick()const{return issued;}
    bool CanCastSpell(uint32,float,float,float,int,bool,void*,bool,bool,bool,SpellCastResult* result){
        ++probes;*result=probeResult;return native;}
    bool CastSpell(uint32 id,float x,float y,float z){
        ++emissions;emittedId=id;emittedX=x;emittedY=y;emittedZ=z;return emits;}
    static void RecordSpellCast(ObjectGuid,uint32){}
    static bool IsTank(Player* player){return player->tank;}
    static bool IsHeal(Player* player){return player->healer;}
    static bool IsHealSpell(SpellEntry const*){return false;}
    static bool PullAdmissionTraceEnabled(){return false;}
};
struct Config {bool simMode=false;}sPlayerbotAIConfig;
struct Timer {inline static uint32 now=1;static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
using WorldTimer=Timer;
struct Log {template<class...Args>void outError(char const*,Args...)const{}}sLog;
struct Facade {
    std::map<uint32,SpellEntry> spells;
    SpellEntry const* LookupSpellInfo(uint32 id)const{auto p=spells.find(id);return p==spells.end()?nullptr:&p->second;}
    bool IsHostileTo(Unit* caster,Unit* target)const{return caster!=target&&target->hostile;}
}sServerFacade;
bool IsPositiveSpell(SpellEntry const* spell){return spell->positive;}
bool IsPositiveSpell(uint32){return false;}
bool HasPersistentAuraEffect(SpellEntry const* spell){return spell->Effect[0]==SPELL_EFFECT_PERSISTENT_AREA_AURA;}
bool IsAreaOfEffectSpell(SpellEntry const* spell){return spell->area;}
bool IsSpellHaveEffect(SpellEntry const* spell,uint32 effect){return std::find(std::begin(spell->Effect),std::end(spell->Effect),effect)!=std::end(spell->Effect);}
namespace MaNGOS {
struct AnyUnitInObjectRangeCheck {AnyUnitInObjectRangeCheck(Player*,float){}};
template<class T>struct UnitListSearcher {std::list<Unit*>& list;UnitListSearcher(std::list<Unit*>& out,T&):list(out){}};
}
namespace Cell {template<class T>void VisitAllObjects(Player*,T& search,float){for(Unit* unit:worldUnits)search.list.push_back(unit);}}
namespace creaturecombat {
std::map<uint32,bool> enabled;
struct ThreatRule {bool value=false;bool Enabled()const{return value;}};
ThreatRule GetThreatRule(uint32,uint32 entry){return {enabled[entry]};}
}
namespace ai {
namespace encounterposition {namespace mechanics {constexpr uint32 ZulAmanMapId=568;}}
namespace spelladmission {bool CanAffect(Player*,SpellEntry const* spell,Unit* target){return !target->immune&&!(target->immuneExplosion&&spell->Id==27285);}}
namespace partypos {struct Slot{float x=0,y=0,z=0;};bool safe=true,cover=false;bool CastCoverActive(Player*){return cover;}bool SafeFromHazards(Player*,float,float){return safe;}bool EngagedByParty(Player*,Unit* target){return target->engaged;}}
namespace aurahazard {bool active=false;bool Active(Player*){return active;}}
namespace akilzon {
bool gauntlet=false,seated=true,aoeTarget=true;DynamicObject ground;Player* tank=nullptr;
bool GauntletActive(Player*){return gauntlet;}uint32 GauntletStage(Player*){return gauntlet?3u:0u;}
bool ProtectedGauntletAoe(Player*,Unit* target){return target->protectedAoe;}
bool GauntletAoeTargetAllowed(Player*,Unit*){return aoeTarget;}
void GauntletGroundPoint(Player*,uint32,float&,float&,float&){}
Player* GauntletTank(Player*){return tank;}DynamicObject* GauntletConsecration(Player*,Player*){return &ground;}
bool GauntletCasterSlot(Player*,Player*,partypos::Slot&){return seated;}
bool InsideConsecration(Unit* enemy,DynamicObject* aura){return enemy->GetDistance(aura)<=8.0f;}
std::vector<Unit*> GauntletEnemies(Player*){return worldUnits;}
}
namespace targetadmission {bool IsReservedOpening(Player*,Player*,SpellEntry const*,Unit*){return false;}}
struct AttackAction {
    static bool IsDamageArea(SpellEntry const* spell){return spell&&spell->area;}
    static bool IsEliteThreatTarget(Unit const* target){return target&&target->elite;}
    static bool UsesRankedTankCeiling(Unit* target,Player*){return target->ranked;}
    static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* target,SpellEntry const* spell,unsigned explosions=1){target->explosionsSeen=explosions;return (target->elite||(spell->Id!=10&&spell->Id!=42208))&&target->held;}
};
struct PossibleAttackTargetsValue {
    static bool AllowsTarget(Unit* target,Player*){return target->eligible;}
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* target){return targetpolicy::IgnoreMode(target->ignore);}
};
struct WaitForAttackStrategy {static bool ShouldWait(PlayerbotAI*,SpellEntry const*,Unit*,bool checkThreat=true){return checkThreat;}};
namespace dpsfsm {
namespace partypos=ai::partypos;
bool SkipEngine(uint32){return false;}
bool JanalaiDamageReady(Player*,Unit* target){return target->collected;}
bool JanalaiAoeReady(Player*){return true;}
enum class Spec {Unknown,Shadow,Frost};
struct BotMem {uint32 wlSeedRadiusLogAt=0,wlSeedThreatLogAt=0,channelCheckAt=0,castCount=0;
    Spec spec=Spec::Unknown;bool castThisTick=false,holdThisTick=false;char const* holdIntent=nullptr;
    std::map<uint32,time_t> failUntil,lastOk;}memory;
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;bool aoeLayer=false;};
uint32 learnedBlizzard=27085;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool){return std::string(name)=="blizzard"?learnedBlizzard:27243;}
bool maintenance=true,wantBlizzard=true,singleTarget=false;
BotMem* Mem(uint32){return &memory;}bool OwnsMaintenance(PlayerbotAI*){return maintenance;}
int AoEPack(BotMem*){return 3;}
bool AoeWantBlizzard(PlayerbotAI*,BotMem*,Snapshot&){return wantBlizzard;}
bool KargathSingleTarget(Player*){return singleTarget;}
bool ShadowChannelDotDue(PlayerbotAI*,BotMem*,Player*,Spell*){return false;}
bool HealCastCovers(Player*,Spell*,Player*){return false;}
bool HasPendingEmergencyHeal(PlayerbotAI*){return false;}
void CountHostilesNear(PlayerbotAI*,Player* bot,float,std::vector<Unit*>* out){for(Unit* unit:worldUnits)if(unit&&unit->hostile&&unit->IsInMap(bot))out->push_back(unit);}
bool DungeonFrostNovaAllowed(Player*,SpellEntry const*){return true;}
// ACTUAL_AREA
// ACTUAL_SEED
// ACTUAL_COORDINATE
bool CanStartDamageArea(Player* bot,SpellEntry const* spell,Unit* target){return FsmAreaCanAffect(bot,spell,target?target->x:bot->x,target?target->y:bot->y,target?target->z:bot->z);}
bool IsNonDamagingControl(SpellEntry const* spell){return spell->control;}
// ACTUAL_ADMITTED
// ACTUAL_SUSPEND
// ACTUAL_READY
// ACTUAL_MAGE_AREA
// ACTUAL_CAST_ID
// ACTUAL_BLIZZARD_UPGRADE
// ACTUAL_CHANNEL_REEVAL
// ACTUAL_CHANNEL_OBSERVER
// ACTUAL_GAUNTLET_SLOW
}
}
bool PerHitAllowed(Player* bot,Unit* target,SpellEntry const* spell){
    using namespace ai;
// ACTUAL_PER_HIT_TAIL
}
int main(){
    int checks=0,failed=0;auto check=[&](bool value,char const* label){++checks;if(!value){++failed;std::cout<<"FAIL "<<label<<"\n";}};
    Player bot;PlayerbotAI owner;owner.bot=&bot;bot.ai=&owner;
    Unit a,b,c;a.guid=2;b.guid=3;c.guid=4;a.x=1;b.x=2;c.x=3;bot.victim=&a;
    SpellEntry area,seed,explosion;seed.Id=27243;explosion.Id=27285;
    sServerFacade.spells[27243]=seed;sServerFacade.spells[27285]=explosion;
    auto areaAllowed=[&]{return ai::dpsfsm::FsmAreaCanAffect(&bot,&area,0,0,0);};
    auto seedAllowed=[&]{ai::dpsfsm::Snapshot snapshot{&bot,&a};return ai::dpsfsm::WarlockSeedThreatSafe(&owner,&ai::dpsfsm::memory,snapshot);};
    worldUnits={&a,&b};a.held=b.held=true;
    check(!areaAllowed(),"area zero of two fails");check(!seedAllowed(),"Seed zero of two fails");
    b.held=false;
    check(areaAllowed(),"area one of two passes even primary fails");check(seedAllowed(),"Seed one of two passes even primary fails");
    a.held=false;
    check(areaAllowed(),"area two of two passes");check(seedAllowed(),"Seed two of two passes");
    worldUnits={&a,&b,&c};a.held=c.held=true;b.held=false;
    check(!areaAllowed(),"area one of three fails odd ceiling half");check(!seedAllowed(),"Seed one of three fails odd ceiling half");
    c.held=false;
    check(areaAllowed(),"area two of three passes");check(seedAllowed(),"Seed two of three passes");
    a.elite=true;
    check(!areaAllowed(),"held elite primary vetoes ordinary majority");check(!seedAllowed(),"Seed elite primary vetoes ordinary majority");
    a.immuneExplosion=true;
    check(!seedAllowed(),"elite direct Seed host cannot hide behind explosion immunity");a.immuneExplosion=false;
    a.elite=false;c.elite=true;c.held=true;a.held=false;
    check(!areaAllowed(),"held elite collateral vetoes passing ordinary majority");check(!seedAllowed(),"Seed elite collateral vetoes majority");
    c.protectedAoe=true;
    check(!areaAllowed()&&!seedAllowed(),"BoP protection cannot exempt elite threat");
    check(!ai::dpsfsm::FsmAreaCanAffect(&bot,&area,0,0,0,false),"channel recheck cannot bypass elite threat");
    area.Id=10;check(!areaAllowed(),"rank one Blizzard cannot bypass elite threat");
    area.Id=42208;check(!areaAllowed(),"rank one Blizzard trigger cannot bypass elite threat");area.Id=20;
    c.held=false;c.protectedAoe=false;b.seeded=true;
    check(areaAllowed()&&seedAllowed(),"passing elite coexists with ordinary footprint budget");
    check(c.explosionsSeen==2,"elite Seed threat includes another live owned seed blast");
    b.seeded=false;c.elite=false;a.held=true;
    b.cc=true;check(!areaAllowed(),"area rejects CC anywhere in footprint");check(!seedAllowed(),"Seed rejects CC anywhere in blast");b.cc=false;
    a.ranked=true;check(!areaAllowed(),"area ranked failure is hard veto despite majority");check(!seedAllowed(),"Seed ranked failure is hard veto despite majority");a.ranked=false;
    creaturecombat::enabled[a.entry]=true;
    check(!areaAllowed(),"area tank-rank-one explicit mechanic failure is hard veto");
    check(!seedAllowed(),"Seed tank-rank-one explicit mechanic failure is hard veto");
    creaturecombat::enabled.clear();
    a.held=false;b.held=c.held=true;
    check(!areaAllowed(),"primary passing cannot rescue minority area");check(!seedAllowed(),"primary passing cannot rescue minority Seed");
    area.Id=10;
    check(areaAllowed(),"rank one utility bypasses ordinary per-target threat");
    check(ai::dpsfsm::CanStartDamageArea(&bot,&area,0,0,0),"coordinate admission avoids primary legacy threat recheck");area.Id=20;
    worldUnits={&a,&b};a.held=true;b.held=false;
    check(PerHitAllowed(&bot,&a,&area),"ordinary secondary failing budget still receives admitted AOE damage");
    a.elite=true;check(!PerHitAllowed(&bot,&a,&area),"elite collateral rechecks per-hit threat");
    area.Id=10;check(!PerHitAllowed(&bot,&a,&area),"rank one elite per-hit threat retained");area.Id=20;a.elite=false;
    a.ranked=true;check(!PerHitAllowed(&bot,&a,&area),"ranked secondary keeps per-hit mechanic gate");a.ranked=false;
    creaturecombat::enabled[a.entry]=true;
    check(!PerHitAllowed(&bot,&a,&area),"tank-rank-one explicit mechanic keeps per-hit gate");
    creaturecombat::enabled.clear();
    area.area=false;check(!PerHitAllowed(&bot,&a,&area),"single target keeps per-hit threat gate");area.area=true;
    b.x=100;check(!areaAllowed(),"outside footprint target cannot turn zero into half");b.x=2;
    b.immune=true;check(!areaAllowed(),"immune target excluded from real footprint denominator");b.immune=false;
    b.los=false;check(!areaAllowed(),"LOS blocked target excluded from real footprint denominator");b.los=true;
    a.collected=false;check(!areaAllowed()&&!seedAllowed(),"collection gate still protects primary encounter pickup");a.collected=true;
    worldUnits={&a};a.held=false;check(!areaAllowed()&&!seedAllowed(),"one enemy preserves two-target AOE minimum");
    worldUnits={&a,&b};a.ignore=128;b.ignore=0;a.held=b.held=false;
    check(!areaAllowed(),"masked creature does not make one ordinary target reach two-target strategy minimum");
    check(!seedAllowed(),"masked Seed primary plus one ordinary target does not reach two-target strategy minimum");
    check(ai::dpsfsm::FsmAreaCanAffect(&bot,&area,0,0,0,false),"channel footprint recheck still observes masked actual damage targets");
    worldUnits={&a,&b,&c};c.ignore=0;c.held=false;
    check(areaAllowed(),"two ordinary targets allow AOE through masked primary center");
    check(seedAllowed(),"two ordinary targets allow Seed on a masked primary center");
    Unit ignored;ignored.guid=5;ignored.x=4;ignored.ignore=128;
    worldUnits.push_back(&ignored);
    ignored.cc=true;check(!seedAllowed(),"ignored Seed collateral still enforces breakable control protection");ignored.cc=false;
    ignored.eligible=false;check(!seedAllowed(),"ignored Seed collateral still enforces target protection");ignored.eligible=true;
    ignored.elite=ignored.held=true;check(!seedAllowed(),"ignored Seed collateral still enforces elite threat ceiling");
    worldUnits={&a,&b,&c};
    a.cc=true;check(!areaAllowed(),"masked collateral still enforces breakable control protection");a.cc=false;
    a.eligible=false;check(!areaAllowed(),"masked collateral still enforces target protection");a.eligible=true;
    a.held=true;a.elite=true;check(!areaAllowed(),"masked elite still enforces its threat ceiling");a.elite=false;a.held=false;
    b.held=c.held=true;check(!areaAllowed()&&!seedAllowed(),"masked target remains in actual area and Seed footprint threat budget");b.held=c.held=false;
    b.ignore=c.ignore=128;
    check(!areaAllowed()&&!seedAllowed(),"all masked enemies contribute zero ordinary AOE and Seed strategy targets");
    worldUnits={&a};
    check(ai::dpsfsm::FsmAreaCanAffect(&bot,&area,0,0,0,false),"all masked footprint still exists for channel admission");
    check(ai::dpsfsm::FsmAreaCanAffect(&bot,&area,0,0,0,true,nullptr,true),"defensive single-target area still works on masked enemy");
    bot.tank=true;bot.playerClass=CLASS_PALADIN;area.Id=26573;
    check(areaAllowed(),"single-target tank Consecration still works on masked enemy");
    bot.tank=false;bot.playerClass=9;area.Id=20;
    a.ignore=b.ignore=c.ignore=0;
    worldUnits={&a,&b};a.held=true;b.held=false;
    Spell channel;channel.m_spellInfo=&area;bot.casts[CURRENT_CHANNELED_SPELL]=&channel;
    check(!ai::dpsfsm::SuspendUnitOffense(&bot,true)&&bot.interrupts==0&&bot.casts[CURRENT_CHANNELED_SPELL],"threat-only hold preserves admitted area channel");
    a.elite=true;
    check(ai::dpsfsm::SuspendUnitOffense(&bot,true)&&bot.interrupts==1&&!bot.casts[CURRENT_CHANNELED_SPELL],"elite becoming unsafe interrupts running area channel");
    a.elite=false;bot.casts[CURRENT_CHANNELED_SPELL]=&channel;bot.interrupts=0;
    check(ai::dpsfsm::SuspendUnitOffense(&bot,false)&&bot.interrupts==1&&!bot.casts[CURRENT_CHANNELED_SPELL],"danger suspension interrupts same area channel");
    bot.casts[CURRENT_CHANNELED_SPELL]=&channel;b.held=true;
    check(ai::dpsfsm::SuspendUnitOffense(&bot,true)&&bot.interrupts==2,"threat-only hold interrupts unadmitted area channel");
    using namespace ai;
    bot.casts[CURRENT_CHANNELED_SPELL]=nullptr;bot.playerClass=CLASS_MAGE;akilzon::gauntlet=true;
    sServerFacade.spells[10]=area;sServerFacade.spells[10].Id=10;
    a.held=b.held=false;
    auto slow=[&]{dpsfsm::memory.holdThisTick=false;dpsfsm::memory.castThisTick=false;return dpsfsm::TryGauntletAreaSlow(&owner,&dpsfsm::memory,&bot);};
    check(slow()&&owner.emittedId==10&&owner.emissions==1,"gauntlet prioritizes exact rank-one slow");
    check(owner.emittedX==0&&owner.emittedY==0&&owner.emittedZ==0,"gauntlet slow uses real consecration center");
    a.slow=-50;check(!slow()&&owner.emissions==1,"fewer than two unslowed enemies does not recast slow");a.slow=0;
    bot.improved=false;check(!slow()&&owner.emissions==1,"mage without improved Blizzard does not cast utility slow");bot.improved=true;
    akilzon::seated=false;check(!slow(),"slow waits until side position reached");akilzon::seated=true;
    partypos::safe=false;check(!slow(),"unsafe floor prevents utility slow");partypos::safe=true;
    a.elite=true;a.held=true;
    check(slow()&&dpsfsm::memory.holdThisTick,"unsafe elite rank one holds instead of escalating rank");a.elite=false;a.held=false;
    owner.native=false;
    check(slow()&&dpsfsm::memory.holdThisTick,"native slow rejection consumes offensive decision");owner.native=true;
    akilzon::gauntlet=false;check(!slow(),"gauntlet slow does not alter other encounters");

    // Real native CHANNELING state, complete production observer/recheck,
    // footprint admission and CastIdAt; native spell results are controlled.
    sServerFacade.spells[27085]=area;sServerFacade.spells[27085].Id=27085;
    auto resetChannel=[&](uint32 id=10){
        dpsfsm::memory={};dpsfsm::memory.spec=dpsfsm::Spec::Frost;
        bot.playerClass=CLASS_MAGE;bot.interrupts=0;bot.gcd=false;bot.learnedFull=bot.ready=true;
        bot.teleported=false;bot.alive=bot.world=true;bot.victim=&a;
        owner.native=owner.emits=true;owner.real=owner.issued=false;owner.probeResult=SPELL_CAST_OK;
        owner.emissions=owner.probes=0;owner.emittedId=0;
        a.x=1;b.x=2;c.x=3;a.y=b.y=c.y=0;
        a.held=b.held=c.held=false;a.elite=b.elite=c.elite=false;
        a.cc=b.cc=c.cc=false;a.ignore=b.ignore=c.ignore=0;
        a.immune=b.immune=c.immune=false;
        a.engaged=b.engaged=c.engaged=true;
        worldUnits={&a,&b,&c};channel={};channel.m_spellInfo=&sServerFacade.spells.at(id);
        bot.casts[CURRENT_CHANNELED_SPELL]=&channel;
        dpsfsm::maintenance=dpsfsm::wantBlizzard=true;dpsfsm::singleTarget=false;
        dpsfsm::learnedBlizzard=27085;akilzon::aoeTarget=true;
        partypos::cover=aurahazard::active=false;WorldTimer::now=100;
    };
    auto recheck=[&]{return dpsfsm::CheckChannelCast(&owner);};
    resetChannel();a.held=b.held=c.held=true;
    check(!recheck()&&bot.casts[CURRENT_CHANNELED_SPELL]==&channel&&owner.probes==0,
        "rank-one channel remains while full-rank footprint threat is unsafe");
    a.held=b.held=false;WorldTimer::now+=1000;
    check(recheck()&&bot.interrupts==1&&owner.emissions==1&&owner.emittedId==27085,
        "newly sufficient threat interrupts rank one and casts highest learned Blizzard");
    check(dpsfsm::memory.castThisTick&&dpsfsm::memory.castCount==1&&dpsfsm::memory.lastOk.count(27085),
        "replacement uses shared cast accounting");
    resetChannel();a.held=b.held=c.held=true;check(!recheck(),"valid slowed pack retains utility channel");
    a.x=31;b.x=32;c.x=33;bot.victim=&a;channel.m_targets.unit=&a;WorldTimer::now+=1000;
    check(recheck()&&bot.interrupts==1&&!owner.emissions,
        "moving monsters out of fixed destination cancels native channel even if unit target is alive");
    resetChannel(27085);a.x=31;b.x=32;c.x=33;
    check(recheck()&&bot.interrupts==1&&!owner.emissions,"empty full-rank channel is cancelled too");
    resetChannel();worldUnits={&a,&b};
    check(!recheck()&&bot.interrupts==0&&owner.probes==0,"two enemies keep utility rank instead of upgrading to damage rank");
    resetChannel();c.x=30;
    check(!recheck()&&bot.interrupts==0,"third enemy outside original footprint cannot unlock full rank");
    resetChannel();c.ignore=128;
    check(!recheck()&&bot.interrupts==0,"AOE-masked third enemy cannot unlock full rank");
    resetChannel();c.engaged=false;
    check(!recheck()&&bot.interrupts==0,"unengaged third enemy cannot unlock full rank");
    resetChannel();c.immune=true;
    check(!recheck()&&bot.interrupts==0,"immune third enemy cannot unlock full rank");
    resetChannel();bot.gcd=true;
    check(!recheck()&&bot.interrupts==0&&owner.probes==0,"active GCD preserves existing slow channel");
    resetChannel();bot.ready=false;
    check(!recheck()&&bot.interrupts==0,"spell cooldown preserves existing slow channel");
    resetChannel();bot.learnedFull=false;
    check(!recheck()&&bot.interrupts==0,"unlearned damage rank does not break utility channel");
    resetChannel();dpsfsm::learnedBlizzard=10;
    check(!recheck()&&bot.interrupts==0,"rank one as highest learned is not restarted");
    for(SpellCastResult result:{SPELL_FAILED_NO_POWER,SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_MOVING}){
        resetChannel();owner.probeResult=result;owner.native=(result==SPELL_FAILED_MOVING);
        check(!recheck()&&bot.interrupts==0&&owner.probes==1&&!owner.emissions,
            "native failed replacement probe preserves current channel including tolerated moving result");
    }
    resetChannel();owner.issued=true;
    check(!recheck()&&bot.interrupts==0,"another skill issued this tick cannot force an unusable replacement");
    resetChannel();akilzon::aoeTarget=false;
    check(!recheck()&&bot.interrupts==0,"gauntlet target restriction checked before cancellation");
    resetChannel();dpsfsm::wantBlizzard=false;
    check(!recheck()&&bot.interrupts==0,"disabled damage Blizzard is not forced by channel observer");
    resetChannel();dpsfsm::singleTarget=true;
    check(!recheck()&&bot.interrupts==0,"single-target encounter restriction prevents upgrade");
    resetChannel(27085);
    check(!recheck()&&bot.interrupts==0,"highest-rank channel is not restarted with safe live footprint");
    resetChannel();a.held=b.held=c.held=true;check(!recheck(),"initial throttle sample retains channel");
    a.x=31;b.x=32;c.x=33;WorldTimer::now+=999;
    check(!recheck()&&bot.interrupts==0,"ordinary channel review remains throttled to one second");
    ++WorldTimer::now;check(recheck()&&bot.interrupts==1,"next one-second review cancels empty footprint");
    resetChannel();a.x=21;b.x=22;c.x=23;channel.m_targets.x=20;
    check(recheck()&&owner.emittedX==20&&owner.emittedY==0&&owner.emittedZ==0,
        "replacement uses copied ground destination rather than the moving unit target");
    resetChannel();owner.real=true;a.x=31;b.x=32;c.x=33;
    check(!recheck()&&bot.interrupts==0,"real player's channel is not controlled");
    resetChannel();dpsfsm::maintenance=false;a.x=31;b.x=32;c.x=33;
    check(!recheck()&&bot.interrupts==0,"FSM ownership remains required");
    resetChannel();bot.teleported=true;a.x=31;b.x=32;c.x=33;
    check(!recheck()&&bot.interrupts==0,"teleporting bot channel is not touched");
    resetChannel();bot.playerClass=9;a.x=31;b.x=32;c.x=33;
    check(!recheck()&&bot.interrupts==0,"new early review remains limited to Mage and Shadow");
    resetChannel();aurahazard::active=true;
    check(recheck()&&bot.interrupts==1&&!owner.emissions,"hazard cancellation precedes Blizzard upgrade");
    resetChannel();c.cc=true;
    check(recheck()&&bot.interrupts==1&&!owner.emissions,"crowd-control protection cancels channel before upgrade");
    resetChannel();a.elite=a.held=true;
    check(recheck()&&bot.interrupts==1&&!owner.emissions,"unsafe elite cancels even rank-one channel");
    resetChannel();channel.state=SPELL_STATE_FINISHED;a.x=31;b.x=32;c.x=33;
    check(!recheck()&&bot.interrupts==0,"finished channel is not revisited");
    std::cout<<"checks="<<checks<<" failures="<<failed<<"\n";return failed?1:0;
}
