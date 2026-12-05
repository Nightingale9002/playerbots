#!/usr/bin/env python3
"""Exercise extracted Jan'alai pickup, shared AOE, seed and trap admission.

Run in local WSL Ubuntu-20.04. World, threat budgets and native casts are
explicit fixtures; this does not verify server spells, navigation or a fight.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

from IllhoofAoeTest import extract


STUBS = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>
using uint32 = uint32_t;
using ObjectGuid = uint64_t;
enum { CLASS_WARRIOR=1, CLASS_PALADIN=2, CLASS_HUNTER=3, CLASS_ROGUE=4,
       CLASS_PRIEST=5, CLASS_SHAMAN=7, CLASS_MAGE=8, CLASS_WARLOCK=9, CLASS_DRUID=11,
       NPC_JANALAI=23578, NPC_HATCHLING=23598, CURRENT_GENERIC_SPELL,
       SPELL_EFFECT_SCHOOL_DAMAGE=2, DIST_CALC_NONE, EFFECT_INDEX_0=0,
       GAMEOBJECT_TYPE_TRAP=6, SPELL_AURA_MOD_DECREASE_SPEED=33, POWER_MANA=0, SPELLMOD_RADIUS=0 };
constexpr float AOE_LEEWAY=2.0f;
struct Position { float x=0,y=0,z=0; };
enum class BotState { BOT_STATE_COMBAT };
struct PlayerbotAI;
struct Creature;
struct ObjectStore
{
    std::map<ObjectGuid,Creature*> creatures;
    template<class T> auto begin(){return creatures.begin();}
    template<class T> auto end(){return creatures.end();}
};
struct Map{ObjectStore objects;ObjectStore& GetObjectsStore(){return objects;}} world;
struct Group{uint32 GetId()const{return 1;}} group;
struct SpellEntry
{
    uint32 Id=27285, Effect[3]={2,0,0}, EffectRadiusIndex[3]={1,0,0};
    uint32 EffectMiscValue[3]={1,0,0};
};
struct Spell { SpellEntry const* m_spellInfo=nullptr; };
struct SpellTargetPosition { uint32 target_mapId=568; float target_X=-34,target_Y=1150,target_Z=19; };
struct Player;
struct Unit
{
    ObjectGuid guid=1;
    uint32 entry=NPC_HATCHLING;
    float x=0,y=0,z=0, threat=10000;
    Unit* victim=nullptr;
    bool alive=true, seeded=false, allowed=true, canCast=true, heldThreat=false, budget=true, melee=false, los=true, combat=true;
    uint32 GetEntry() const { return entry; }
    ObjectGuid GetObjectGuid() const { return guid; }
    uint32 GetGUIDLow() const { return uint32(guid); }
    Unit* GetVictim() const { return victim; }
    bool IsAlive() const { return alive; }
    bool IsInWorld()const{return true;} bool IsInCombat()const{return combat;}
    Map* GetMap()const{return &world;}
    bool IsWithinDistInMap(Unit* other,float radius)const{return GetDistance(other)<=radius*radius;}
    float GetCombinedCombatReach(Unit*,bool)const{return 3.0f;}
    float GetDistance(Unit const* other, bool=true, int=-1) const
    { float dx=x-other->x,dy=y-other->y,dz=z-other->z; return dx*dx+dy*dy+dz*dz; }
    float GetDistance(float px,float py,float pz,int) const
    { float dx=x-px,dy=y-py,dz=z-pz;return dx*dx+dy*dy+dz*dz; }
    void* GetSpellAuraHolder(uint32,ObjectGuid) const { return seeded?(void*)this:nullptr; }
    int GetMaxNegativeAuraModifier(int) const { return slow?-50:0; }
    float GetPositionX() const{return x;} float GetPositionY() const{return y;} float GetPositionZ() const{return z;}
    bool slow=false;
};
struct Creature : Unit {
    struct Threat {Creature* owner;float getThreat(Player*)const{return owner->threat;}};
    Threat getThreatManager(){return {this};}
    uint32 GetHealth()const{return 100;}
};
struct instance_zulaman
{
    uint32 left=0,right=0,waves=0;
    Creature* boss=nullptr;
    uint32 GetJanalaiHatchedEggs(bool side) const{return side?left:right;}
    uint32 GetJanalaiHatcherWaves() const{return waves;}
    Creature* GetSingleCreatureFromStorage(uint32,bool) const{return boss;}
} instance;
struct Player : Unit
{
    uint32 clazz=CLASS_WARLOCK,map=568;
    bool active=true,tank=false,known=true,ready=true,gameObject=false,casting=false,attackOk=true;
    Spell* cast=nullptr;
    PlayerbotAI* control=nullptr;
    ObjectGuid selection=0;
    uint32 getClass()const{return clazz;} uint32 GetMapId()const{return map;}
    uint32 GetInstanceId()const{return 7;} char const* GetName()const{return "fixture";}
    PlayerbotAI* GetPlayerbotAI()const{return control;} Group* GetGroup()const{return &group;}
    Unit* GetVictim()const{return victim;}
    bool CanAttack(Unit*)const{return true;}
    bool Attack(Unit* target,bool){if(!attackOk)return false;victim=target;return true;}
    void SetSelectionGuid(ObjectGuid target){selection=target;}
    Spell* GetCurrentSpell(int)const{return cast;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}
    bool CanReachWithMeleeAttack(Unit* target)const{return target->melee;}
    bool IsWithinLOSInMap(Unit* target)const{return target->los;}
    bool HasSpell(uint32)const{return known;}
    bool IsSpellReady(SpellEntry const&)const{return ready;}
    void* GetGameObject(uint32)const{return gameObject?(void*)this:nullptr;}
    float facing=0;
    bool moving=false,walking=false;
    float GetAngle(float px,float py)const{return std::atan2(py-y,px-x);}
    float GetOrientation()const{return facing;}
    void SetFacingTo(float angle){facing=angle;}
    bool IsMoving()const{return moving;} bool IsWalking()const{return walking;}
    void ApplySpellMod(uint32,uint32,float&,bool)const{}
    void GetFirstCollisionPosition(Position& out,float distance,float angle)const
    {out={x+distance*std::cos(angle),y+distance*std::sin(angle),z};}
    uint32 GetPower(int)const{return 100;}
};
struct Context
{
    ObjectGuid value=0;
    template<class T> Context* GetValue(char const*) {return this;}
    void Set(ObjectGuid v){value=v;}
};
struct PlayerbotAI
{
    Player* bot=nullptr;
    Context context;
    bool issued=false, castOk=true, aoe=true;
    Unit* lastCast=nullptr;
    uint32 lastSpell=0;
    unsigned castAttempts=0;
    std::string lastName;
    Player* GetBot()const{return bot;}
    Context* GetAiObjectContext(){return &context;}
    bool SkillIssuedThisTick()const{return issued;}
    bool CanCastSpell(uint32,Unit* target,int)const{return target->canCast;}
    bool CastSpell(uint32 id,Unit* target){++castAttempts;lastCast=target;lastSpell=id;return castOk;}
    bool HasStrategy(char const* name,BotState state)const
    {return aoe&&std::string(name)=="aoe"&&state==BotState::BOT_STATE_COMBAT;}
    static bool IsTank(Player* player){return player->tank;}
    static bool PullAdmissionTraceEnabled(){return false;}
};
template<class T> void AiSetValue(Context* context,char const*,T value){context->value=value;}
struct Logger {template<class... T> void outDebug(char const*,T...)const{}
    template<class... T>void outError(char const*,T...)const{}} sLog;
struct RadiusStore{float radius=5,trapFront=2;float const* LookupEntry(uint32 index)const{return index==7?&trapFront:&radius;}} sSpellRadiusStore;
float GetSpellRadius(float const* radius){return radius?*radius:0;}
struct SpellStore
{
    SpellEntry seed,trap;
    SpellStore(){seed.Id=27285;trap.Id=13809;trap.EffectRadiusIndex[0]=7;}
    bool missing=false;
    template<class T> T const* LookupEntry(uint32 id)const
    {return missing?nullptr:(id==13809?&trap:&seed);}
} sSpellTemplate;
struct Facade
{
    SpellEntry const* LookupSpellInfo(uint32 id)const{return sSpellTemplate.LookupEntry<SpellEntry>(id);}
    bool IsSpellReady(Player* bot,uint32)const{return bot->ready;}
} sServerFacade;
struct SpellMgr
{
    SpellTargetPosition position;
    bool missing=false;
    SpellTargetPosition const* GetSpellTargetPosition(uint32)const{return missing?nullptr:&position;}
} sSpellMgr;
struct GameObjectInfo
{
    uint32 type=GAMEOBJECT_TYPE_TRAP;
    struct{uint32 spellId=13810;float diameter=6;}trap;
    uint32 GetLockId()const{return 0;}
} trapInfo;
struct ObjectMgr{static GameObjectInfo const* GetGameObjectInfo(uint32){return &trapInfo;}};
#include "tests/JanalaiArenaQueryFixture.h"
namespace ai
{
namespace janalai
{
constexpr uint32 FrostTrapSpell=13809;
constexpr unsigned MinSlowTargets=2;
struct Tanks{Player* main=nullptr;Player* adds=nullptr;} tanks;
std::vector<Creature*> hatchlings;
instance_zulaman* ActiveInstance(Player* bot){return bot->active&&bot->map==568?&instance:nullptr;}
Tanks AssignTanks(Player*){return tanks;}
std::vector<Creature*> Hatchlings(Player*){return hatchlings;}
bool HeldBy(Player* tank,Creature* add){return add->victim==tank&&add->threat>0;}
bool IsHatcher(Unit* target){return target&&(target->entry==23818||target->entry==24504);}
Unit* tauntTarget=nullptr;
bool tauntOk=false;
bool CastTaunt(PlayerbotAI*,Creature* enemy){tauntTarget=enemy;return tauntOk;}
void KeepTankTarget(PlayerbotAI* ai,Creature* enemy){ai->bot->Attack(enemy,true);}
// TACTICS
// SLOWS
bool TryImprovedBlizzard(PlayerbotAI*,Player*,std::vector<Creature*> const&){return false;}
// AREA_SLOW
}
namespace spelladmission{bool CanAffect(Player*,SpellEntry const*,Unit* add){return add->allowed;}}
namespace spread
{
struct CombatRule{uint32 aoeAdd,mapId,entry,aoeStopBelow,aoeStartAbove;};
CombatRule const* CombatRules(size_t& count){count=0;return nullptr;}
}
namespace dpsfsm
{
// The wave-wide entry threshold has a dedicated fixture; this suite isolates per-add admission.
bool JanalaiAoeReady(Player*){return true;}
struct BotMem{};
struct Snapshot{Player* bot=nullptr;Unit* target=nullptr;bool casting=false,gcd=false,moving=false;};
namespace policy
{
constexpr uint32 kSeedExplosionSpell=27285;
int FindEffectIndex(uint32 const* effects,uint32 wanted){for(int i=0;i<3;i++)if(effects[i]==wanted)return i;return -1;}
}
uint32 SpellId(PlayerbotAI*,Player* bot,BotMem*,char const*,bool){return bot->known?27243:0;}
unsigned budgetChecks=0;
bool WarlockSeedThreatSafe(PlayerbotAI*,BotMem*,Snapshot& seed){++budgetChecks;return seed.target->budget;}
bool TryCast(PlayerbotAI* ai,BotMem*,Snapshot&,char const* spell,Unit* target)
{ai->lastName=spell;return ai->CastSpell(std::string(spell)=="seed of corruption"?27243:1,target);}
bool TryCastAt(PlayerbotAI* ai,BotMem* m,Snapshot& s,char const* spell,float,float,float,Unit* =nullptr)
{return TryCast(ai,m,s,spell,nullptr);}
bool TryCastSelf(PlayerbotAI* ai,BotMem* m,Snapshot& s,char const* spell)
{return TryCast(ai,m,s,spell,s.bot);}
bool CastSelfCentered(PlayerbotAI* ai,BotMem* m,Snapshot& s,char const* spell)
{return TryCastSelf(ai,m,s,spell);}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,unsigned){return 0;}
bool CastIdAt(PlayerbotAI* ai,BotMem*,Snapshot& s,uint32 id,float,float,float,Unit*)
{return ai->CastSpell(id,s.target);}
bool CastWarlockPackSeed(PlayerbotAI*,BotMem*,Snapshot&){return false;}
// SEEDS
// SHARED_AOE
}
}
namespace encounteradds{struct Context{Unit* anchor;};Context Inspect(Unit*){return {nullptr};}}
namespace akilzon {bool GauntletActive(Player*){return false;}bool GauntletDamageHeld(Player*,Unit*){return false;}
int GauntletDamagePriority(Player*,Unit*){return -1;}}
namespace targetpolicy {bool IgnoresThreat(int){return false;}bool IgnoresAoe(int){return false;}}
namespace partypos
{
struct Slot{float x=0,y=0,z=0;};
bool EngagedByParty(Player*,Unit*){return false;}
}
namespace WorldTimer{uint32 getMSTime(){return 1;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct PossibleAttackTargetsValue
{
    static bool AllowsDamageTarget(Unit* add,Player* bot){return add&&bot&&add->allowed;}
    static bool AllowsTarget(Unit* add,Player* bot){return AllowsDamageTarget(add,bot);}
    // These encounter fixtures have no raid marks; skull precedence is exercised separately.
    static bool IsSkullMarked(Unit*,Player*){return false;}
    static int ThreatTier(Unit*,Player*);
    static int PriorityTargetRank(Unit*){return 2;}
    static int IgnoreModeOf(Unit*){return 0;}
};
struct AttackAction{static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* add){return add->heldThreat;}};
'''


CASES = r'''
using namespace ai;
namespace kaelthas{bool MayFocusPhoenix(Player*,Unit*){return true;}}
// THREAT_TIER
// Narrow verbatim production branches; the full scheduler and navmesh are not simulated.
bool ProductionFsmActions(PlayerbotAI* ai)
{
    Player* bot=ai->GetBot();
    // FSM_JANALAI_ACTIONS
    return false;
}
bool ZulAmanGround(Player*,Creature*,float x,float y,float z,partypos::Slot& out)
{out={x,y,z};return true;}
bool JanalaiPursued(Player*){return false;}
bool JanalaiPickupSlot(Player*,Creature*,partypos::Slot&){return false;}
bool ProductionJanalaiSlot(Player* bot,Creature* boss,partypos::Slot& out)
{
    bool const tank=PlayerbotAI::IsTank(bot),dragonhawk=true;
    std::vector<Player*> const members{bot};
    // POSITION_JANALAI_BRANCH
    return false;
}
unsigned checks=0,failed=0;
void expect(bool ok,char const* name){++checks;if(!ok){++failed;std::cerr<<name<<"\n";}}
struct Fixture
{
    Player bot,main,collector;
    PlayerbotAI control;
    dpsfsm::BotMem memory;
    Creature a,b,c,far;
    Fixture()
    {
        instance={};sSpellTemplate.missing=false;sSpellMgr.missing=false;sSpellMgr.position={};
        sSpellRadiusStore.radius=5;trapInfo={};
        control.bot=&bot;bot.control=&control;main.tank=collector.tank=true;
        janalai::tanks={&main,&collector};
        a.guid=10;b.guid=20;c.guid=30;far.guid=40;
        float px,py,pz;janalai::PickupPoint(&bot,px,py,pz);
        a.x=px;b.x=px+1;c.x=px+2;far.x=px+30;
        for(auto* add:{&a,&b,&c,&far}){add->y=py;add->z=pz;}
        for(auto* add:{&a,&b,&c,&far})add->victim=&collector;
        janalai::hatchlings={&a,&b,&c,&far};janalai::tauntTarget=nullptr;janalai::tauntOk=false;
    }
    Creature* seed(){return dpsfsm::JanalaiSeedTarget(&control,&memory);}
};
void seedCases()
{
    {Fixture f;expect(f.seed()==&f.a,"densest cluster and guid tie");
     f.a.seeded=true;expect(f.seed()==&f.b,"advance past own seed");
     f.b.seeded=true;expect(f.seed()==&f.c,"third distinct target");
     f.c.seeded=true;expect(f.seed()==nullptr,"never overwrite all three seeds");}
    {Fixture f;f.a.budget=false;expect(f.seed()==&f.b,"try another budget-admitted center");
     f.b.canCast=false;expect(f.seed()==&f.c,"skip native inadmissible center");}
    {Fixture f;f.b.victim=f.c.victim=f.far.victim=&f.bot;
     f.b.threat=f.c.threat=f.far.threat=0;
     expect(f.seed()==&f.a,"seed selection delegates the loose sidecar to the native footprint budget");
     f.a.budget=false;expect(f.seed()==nullptr,"real footprint budget may still reject the only held host");
     f.a.budget=false;f.a.heldThreat=true;expect(f.seed()==nullptr,"held host still requires native footprint admission");
     f.a.heldThreat=false;f.a.threat=0;expect(f.seed()==nullptr,"host requires positive collector threat");}
    {Fixture f;f.b.x=f.a.x+5;f.c.x=f.a.x+10;expect(f.seed()==&f.b,"rank complete blast footprint");
     f.b.x=f.a.x+50;expect(f.seed()==nullptr,"isolated targets are not aoe");}
    {Fixture f;f.bot.map=532;expect(f.seed()==nullptr,"other encounter untouched");
     f.bot.map=568;f.bot.clazz=CLASS_MAGE;expect(f.seed()==nullptr,"other class untouched");}
    {Fixture f;f.bot.known=false;expect(f.seed()==nullptr,"unknown seed");
     f.bot.known=true;sSpellRadiusStore.radius=0;expect(f.seed()==nullptr,"missing explosion geometry");}
    {Fixture f;f.a.seeded=true;dpsfsm::Snapshot s;s.bot=&f.bot;s.target=&f.a;
     expect(dpsfsm::TryJanalaiSeed(&f.control,&f.memory,s)&&f.control.lastCast==&f.b,"cast admitted center independent of current target");
     expect(!f.bot.victim&&f.bot.selection==0,"seed casting adds no separate focus controller");
     f.control.castOk=false;expect(!dpsfsm::TryJanalaiSeed(&f.control,&f.memory,s),"failed native cast is not success");}
}
void sharedAoeCases()
{
    {Fixture f;f.bot.clazz=CLASS_MAGE;f.b.victim=f.c.victim=f.far.victim=&f.bot;
     janalai::hatchlings={&f.a};dpsfsm::Snapshot s;s.bot=&f.bot;s.target=&f.a;
     expect(dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s)&&f.control.lastName=="blizzard",
         "single collected hatchling immediately reaches shared AOE admission");
     f.control.castOk=false;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"native minimum-hit or budget rejection leaves normal rotation fallback");
     unsigned before=f.control.castAttempts;f.control.castOk=true;f.a.victim=&f.bot;f.a.threat=0;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s)&&f.control.castAttempts==before,"uncollected current hatchling cannot enter AOE");
     f.a.victim=&f.collector;f.a.threat=10000;f.a.heldThreat=true;
     expect(dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"damage AOE delegates threat to native footprint admission");
     f.a.heldThreat=false;f.control.aoe=false;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"no AOE strategy leaves normal rotation");
     f.control.aoe=true;f.a.entry=23818;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"higher priority hatcher retains normal rotation");
     f.a.entry=NPC_HATCHLING;s.casting=true;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"ongoing cast is preserved");
     s.casting=false;s.gcd=true;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"shared AOE respects GCD");}
    struct ClassCase{uint32 clazz;char const* spell;};
    for(auto const& item:std::vector<ClassCase>{{CLASS_MAGE,"blizzard"},{CLASS_HUNTER,"volley"},
        {CLASS_WARLOCK,"seed of corruption"},{CLASS_SHAMAN,"chain lightning"},{CLASS_ROGUE,"blade flurry"},
        {CLASS_WARRIOR,"whirlwind"},{CLASS_PALADIN,"consecration"},{CLASS_PRIEST,"holy nova"},{CLASS_DRUID,"hurricane"}})
    {
        Fixture f;f.bot.clazz=item.clazz;f.a.melee=true;
        dpsfsm::Snapshot s;s.bot=&f.bot;s.target=&f.a;
        expect(dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s)&&f.control.lastName==item.spell,
            "every AOE strategy uses existing class spell dispatch");
    }
    {Fixture f;dpsfsm::Snapshot s;s.bot=&f.bot;s.target=&f.a;
     f.a.budget=f.b.budget=f.c.budget=false;
     expect(dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s)&&f.control.lastName=="rain of fire",
         "seed budget rejection falls through to native rain-of-fire admission");
     f.control.castOk=false;
     expect(!dpsfsm::TryEncounterAddAoe(&f.control,&f.memory,s),"all class spell rejections return normal rotation");}
    {Fixture f;expect(PossibleAttackTargetsValue::ThreatTier(&f.a,&f.bot)==4,"AOE hatchling priority four");
     f.control.aoe=false;expect(PossibleAttackTargetsValue::ThreatTier(&f.a,&f.bot)==0,"non-AOE hatchling does not preempt");
     f.a.entry=23818;expect(PossibleAttackTargetsValue::ThreatTier(&f.a,&f.bot)==5,"released hatcher outranks hatchlings for every strategy");
     f.a.allowed=false;expect(PossibleAttackTargetsValue::ThreatTier(&f.a,&f.bot)==-1,"protected hatcher remains inadmissible");
     f.a.allowed=true;f.bot.map=532;expect(PossibleAttackTargetsValue::ThreatTier(&f.a,&f.bot)==2,"other encounter retains ordinary priority");}
}
void productionEntryCases()
{
    {Fixture f;f.bot.clazz=CLASS_HUNTER;janalai::hatchlings.clear();partypos::Slot slot;
     expect(!ProductionFsmActions(&f.control),"remote preplacement leaves FSM free to move");
     float hx,hy,hz;janalai::HunterTrapPoint(&f.bot,hx,hy,hz);
     expect(ProductionJanalaiSlot(&f.bot,&f.a,slot)&&slot.x==hx&&slot.y==hy&&slot.z==hz,
         "actual positioning branch routes ready trap to receiving point");
     f.bot.x=slot.x;f.bot.y=slot.y;f.bot.z=slot.z;
     expect(ProductionFsmActions(&f.control)&&f.control.lastSpell==13809,
         "actual FSM branch places trap on arrival before movement and rotations");
     f.bot.gameObject=true;
     expect(ProductionJanalaiSlot(&f.bot,&f.a,slot)&&!ProductionFsmActions(&f.control),
         "existing own trap keeps hunter formation and prevents duplicate cast");}
    {Fixture f;f.bot.tank=true;f.bot.clazz=CLASS_PALADIN;janalai::tanks={&f.main,&f.bot};
     f.a.victim=&f.main;janalai::hatchlings={&f.a};janalai::tauntOk=true;
     expect(!ProductionFsmActions(&f.control)&&!janalai::tauntTarget,
         "FSM does not issue the outer collector pickup twice");
     expect(janalai::TryPickup(&f.control,&instance,janalai::hatchlings)&&janalai::tauntTarget==&f.a,
         "outer collector pickup retains remote taunt admission");
     f.bot.map=532;expect(!ProductionFsmActions(&f.control),"FSM encounter branch leaves other maps alone");}
}
int main()
{
    seedCases();
    sharedAoeCases();
    productionEntryCases();
    {Fixture f;f.bot.tank=true;f.bot.clazz=CLASS_PALADIN;janalai::tanks={&f.main,&f.bot};
     f.a.melee=true;f.a.victim=&f.bot;f.b.x=10;f.b.victim=&f.main;
     janalai::hatchlings={&f.a,&f.b};janalai::tauntOk=true;
     expect(janalai::TryPickup(&f.control,&instance,janalai::hatchlings),"remote pickup uses taunt");
     expect(f.bot.victim==&f.a&&janalai::tauntTarget==&f.b,"remote target never becomes chase victim");
     f.a.melee=false;f.bot.victim=nullptr;
     expect(janalai::TryPickup(&f.control,&instance,janalai::hatchlings)&&!f.bot.victim,"remote-only collector stays parked");
     janalai::tauntOk=false;expect(janalai::TryPickup(&f.control,&instance,janalai::hatchlings)&&f.control.lastCast==&f.b,"shield fallback keeps pickup remote");}
    {Fixture f;janalai::hatchlings.clear();float x,y,z;expect(janalai::Center(&f.bot,x,y,z)&&x==-34&&y==1150&&z==19,"center follows native spell position");
     expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f-17.330333f))<0.001f,"first receiving side south");
     instance.right=20;expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f-17.330333f))<0.001f,"twenty first-wave eggs cannot open northern side");
     instance.waves=1;expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f-17.330333f))<0.001f,"first native summon holds southern receiving point");
     instance.waves=2;expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f+18.590333f))<0.001f,"second native summon opens northern receiving point");
     instance.left=20;expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f+18.590333f))<0.001f,"completed wave keeps the northern receiving point");
     sSpellMgr.position.target_mapId=532;expect(!janalai::Center(&f.bot,x,y,z),"native center map validation");}
    {Fixture f;float x,y,z;instance.right=20;instance.waves=1;f.a.y=1140;f.b.y=1160;f.c.y=1160;
     janalai::hatchlings={&f.a,&f.b,&f.c};
     expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f-17.330333f))<0.001f,"first wave holds south despite more northern live adds");
     janalai::hatchlings={&f.b,&f.c};
     expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f-17.330333f))<0.001f,"clearing first wave cannot open north before second summon");
     instance.waves=2;instance.left=20;janalai::hatchlings={&f.a,&f.b,&f.c};
     expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f+18.590333f))<0.001f,"second wave keeps northern point until living adds clear");
     janalai::hatchlings={&f.a,&f.b};
     expect(janalai::PickupPoint(&f.bot,x,y,z)&&std::abs(y-(1150.0f+18.590333f))<0.001f,"living side counts do not change second-wave receiving point");}
    {Fixture f;expect(janalai::DamageTargetCollected(&f.bot,&f.a),"collector-held damage target admitted");
     f.a.victim=&f.main;expect(janalai::DamageTargetCollected(&f.bot,&f.a),"short aggro loss preserves positive collector threat admission");
     f.a.threat=0;expect(!janalai::DamageTargetCollected(&f.bot,&f.a),"main tank cannot stand in for missing collector threat");
     f.a.victim=&f.collector;f.a.threat=0;expect(!janalai::DamageTargetCollected(&f.bot,&f.a),"victim alone is not positive collector threat");
     f.bot.tank=true;expect(janalai::DamageTargetCollected(&f.bot,&f.a),"tank threat generation is never collection-blocked");
     f.bot.tank=false;f.a.entry=23818;expect(janalai::DamageTargetCollected(&f.bot,&f.a),"hatcher targeting unchanged");
     f.a.entry=NPC_HATCHLING;f.bot.map=532;expect(janalai::DamageTargetCollected(&f.bot,&f.a),"other encounters unchanged");}
    {Fixture f;f.bot.clazz=CLASS_HUNTER;janalai::hatchlings.clear();
     expect(janalai::NeedsFrostTrapPlacement(&f.bot),"safe preplacement planned with no hatchlings");
     expect(!janalai::TryAreaSlow(&f.control,janalai::hatchlings),"do not preplace at remote seat");
     janalai::HunterTrapPoint(&f.bot,f.bot.x,f.bot.y,f.bot.z);
     expect(janalai::TryAreaSlow(&f.control,janalai::hatchlings)&&f.control.lastSpell==13809,"preplace native trap at receiving point");
     f.bot.gameObject=true;expect(!janalai::NeedsFrostTrapPlacement(&f.bot),"existing own trap avoids duplicate journey");
     f.bot.gameObject=false;janalai::hatchlings={&f.a};
     expect(!janalai::NeedsFrostTrapPlacement(&f.bot),"living hatchling forbids approach for preplacement");
     f.a.x=f.bot.x;f.a.y=f.bot.y;f.a.z=f.bot.z;f.b=f.a;f.b.guid=20;janalai::hatchlings={&f.a,&f.b};
     expect(janalai::TryAreaSlow(&f.control,janalai::hatchlings),"opportunistic live trap retains two-target trigger test");
     f.a.slow=f.b.slow=true;expect(!janalai::TryAreaSlow(&f.control,janalai::hatchlings),"already slowed live pack does not spend another trap");}
    for(bool north:{false,true}){Fixture f;f.bot.clazz=CLASS_HUNTER;janalai::hatchlings.clear();
     sSpellMgr.position.target_X=-34.316f;sSpellMgr.position.target_Y=1149.64f;
     instance.waves=north?2:1;sSpellRadiusStore.radius=10;trapInfo.trap.diameter=10;
     janalai::HunterTrapPoint(&f.bot,f.bot.x,f.bot.y,f.bot.z);
     expect(janalai::TryAreaSlow(&f.control,janalai::hatchlings),"native preplacement allowed at new entrance seat");
     float px,py,pz;Position destination;f.bot.GetFirstCollisionPosition(destination,2.0f,f.bot.GetOrientation());
     float const tx=destination.x,ty=destination.y;
     janalai::PickupPoint(&f.bot,px,py,pz);
     expect(std::abs(std::hypot(tx-px,ty-py)-1.0f)<0.001f,"native two-yard front destination stays one yard behind collector");
     expect(std::hypot(tx-px,ty-py)<10.0f,"front-spawned trap slow circle covers collector");
     float const laneX=north?-35.6575f:-35.2489f;
     expect(std::abs(tx-laneX)<5.0f,"front-spawned trap trigger covers entrance lane");}
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":"<<failed
             <<",\"scope\":\"extracted production tactics with explicit world/threat/cast fixtures\"}\n";
    return failed?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    tactics = (module / 'playerbot/JanalaiTactics.h').read_text(encoding='utf-8-sig')
    slows = (module / 'playerbot/JanalaiSlows.h').read_text(encoding='utf-8-sig')
    fsm = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    priority = (module / 'playerbot/strategy/values/PossibleAttackTargetsValue.cpp').read_text(encoding='utf-8-sig')
    positioning = (module / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
    player_ai = (module / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    tick = extract(fsm, '    static bool TickInner(')
    actions = extract(tick, 'if (janalai::ActiveInstance(bot))')
    ordered = [tick.index(marker) for marker in (
        'if (TickPriorityProtection(ai, m, bot))', actions,
        'MechanicPosition(ai, m, playerPullMovement)', 'if (waitingForThreat)', 'TickTankFsm(ai, m, ts)')]
    if ordered != sorted(ordered) or tick.count('janalai::TryPickup(') != 0 or tick.count('janalai::TryAreaSlow(') != 1:
        raise AssertionError('Janalai slow must run once after emergency skills; pickup belongs to the outer survival update')
    if 'TickSurvival(ai)' in tick:
        raise AssertionError('Survival is executed once in PlayerbotAI::UpdateAI, not again inside TickInner')
    update = extract(player_ai, 'void ai::dpsfsm::Update(')
    pickup_at = update.index('ai::janalai::TryPickup(')
    if not (update.index('dpsfsm::TickSurvival(ai)') < pickup_at
            < update.index('ai->UpdateCombatFollow()')):
        raise AssertionError('Outer pickup must follow survival and precede ordinary slot correction')
    if update.count('ai::janalai::TryPickup(') != 1:
        raise AssertionError('Outer pickup must have one production entry')
    if any(call in extract(player_ai, 'void PlayerbotAI::DoNextAction(')
           for call in ('janalai::TryPickup(', 'janalai::TryAreaSlow(')):
        raise AssertionError('Do not leave the Janalai actions in the bypassed legacy scheduler')
    position_branch = extract(extract(positioning, '            inline bool ZulAmanSlot('), 'if (dragonhawk)\n')
    generated = STUBS.replace('// TACTICS', '\n'.join(extract(tactics, name) for name in
        ('    inline bool Center(', '    inline std::vector<Creature*> ArenaCreatures(',
         '    inline bool SecondFormation(', '    inline bool ReceivingPoint(',
         '    inline float FormationAngle(', '    inline bool PickupPoint(',
         '    inline bool HunterPoint(', '    inline bool HunterTrapPoint(', '    inline bool AtPickupPoint(',
         '    inline bool CollectorAwaitingHatchlings(', '    inline bool CollectorRecovering(',
         '    inline bool IsPackCaster(', '    inline bool DamageTargetCollected(', '    inline bool TryPickup(')))
    generated = generated.replace('// SLOWS', '\n'.join(extract(slows, name) for name in
        ('    inline bool NeedsFrostTrapPlacement(', '    inline unsigned CountUnslowed(', '    inline bool TryFrostTrap(')))
    generated = generated.replace('// AREA_SLOW', extract(slows, '    inline bool TryAreaSlow('))
    # The declarations precede the namespace so extracted functions see their APIs.
    split = generated.index('namespace ai\n')
    declarations = generated[generated.index('namespace encounteradds'):]
    generated = generated[:split] + declarations + generated[split:generated.index('namespace encounteradds')]
    generated = generated.replace('// SEEDS', '\n'.join(extract(fsm, name) for name in
        ('    static bool JanalaiDamageReady(', '    static bool JanalaiSeedPreferred(',
         '    static Creature* JanalaiSeedTarget(', '    static bool TryJanalaiSeed(')))
    generated = generated.replace('// SHARED_AOE', extract(fsm, '    static bool TryAreaRotation(')
                                  + '\n' + extract(fsm, '    static bool TryEncounterAddAoe(')) + CASES
    generated = generated.replace('// THREAT_TIER', extract(priority, 'int PossibleAttackTargetsValue::ThreatTier('))
    generated = generated.replace('// FSM_JANALAI_ACTIONS', actions)
    generated = generated.replace('// POSITION_JANALAI_BRANCH', position_branch)
    with tempfile.TemporaryDirectory(prefix='janalai-tactics-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiTacticsTest.cpp', output / 'JanalaiTacticsTest'
        cpp.write_text(generated, encoding='utf-8')
        compiled = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-g', '-O1', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
            '-I' + str(module), str(cpp), '-o', str(binary)], text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=60)
        if compiled.returncode:
            print(compiled.stdout, end='')
            return compiled.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=20)
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
