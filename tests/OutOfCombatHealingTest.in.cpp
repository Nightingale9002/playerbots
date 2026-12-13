#include <algorithm>
#include <cstdint>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

using uint32 = uint32_t;
using uint8 = uint8_t;
using ShapeshiftForm = int;
enum { CLASS_PRIEST=5, CLASS_PALADIN=2, CLASS_SHAMAN=7, CLASS_DRUID=11,
       CLASS_HUNTER=3, POWER_MANA=0, CORPSE=1, FORM_NONE=0,
       FORM_TREE=2, SPELL_AURA_MOD_SHAPESHIFT=1, UNIT_STAND_STATE_STAND=0 };
struct Player;
struct PlayerbotAI;
struct Group;
struct Map {};
struct ObjectGuid {
    uint32 id=0;
    ObjectGuid(uint32 value=0):id(value){}
    bool operator<(ObjectGuid const& rhs) const {return id<rhs.id;}
};
struct Unit {
    uint32 guid=1, hp=10000, maxHp=10000;
    bool alive=true, world=true, inGroup=true, escort=false, los=true;
    int death=0, healingModifier=0;
    float distance=5;
    Map* map=nullptr;
    bool IsAlive(){return alive;} bool IsInWorld(){return world;}
    Map* GetMap(){return map;} bool IsInMap(Unit* other){return map==other->map;}
    uint32 GetHealth(){return hp;} uint32 GetMaxHealth(){return maxHp;}
    int GetDeathState(){return death;}
    int GetMaxNegativeAuraModifier(int){return healingModifier;}
    uint32 GetGUIDLow(){return guid;}
};
struct GroupReference {
    Player* p=nullptr; GroupReference* after=nullptr;
    Player* getSource(){return p;} GroupReference* next(){return after;}
};
struct Group {
    std::vector<GroupReference> refs;
    GroupReference* GetFirstMember(){return refs.empty()?nullptr:&refs.front();}
};
struct Player : Unit {
    PlayerbotAI* ai=nullptr; Group* group=nullptr; Unit* victim=nullptr;
    bool real=false, combat=false, teleport=false, taxi=false, flying=false,
         heal=true, casting=false, standing=true, drinking=false, eating=false;
    uint32 mana=10000,maxMana=10000;
    int cls=CLASS_PRIEST,form=0;
    bool isRealPlayer(){return real;} bool IsInCombat(){return combat;}
    bool IsBeingTeleported(){return teleport;} bool IsTaxiFlying(){return taxi;}
    bool IsFlying(){return flying;} Group* GetGroup(){return group;}
    Unit* GetVictim(){return victim;} PlayerbotAI* GetPlayerbotAI(){return ai;}
    bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    bool IsInGroup(Unit* unit){return unit->inGroup;}
    bool IsWithinLOSInMap(Unit* unit,bool){return unit->los;}
    int getClass(){return cls;} int GetShapeshiftForm(){return form;}
    void RemoveSpellsCausingAura(int){form=FORM_NONE;}
    uint32 GetPower(int){return mana;} uint32 GetMaxPower(int){return maxMana;}
    float GetPowerPercent(int){return maxMana?100.0f*mana/maxMana:0;}
    float GetPositionX(){return 0;} float GetPositionY(){return 0;}
    bool IsStandState(){return standing;}
    void SetStandState(int){standing=true;}
    bool HasAura(uint32){return false;} char const* GetName(){return "healer-fixture";}
};
template<class T> struct Value {T value{}; T Get(){return value;}};
struct Context {
    Value<ObjectGuid> resurrection;
    Value<std::list<ObjectGuid>> npcs;
    template<class T> Value<T>* GetValue(char const*) {
        if constexpr(std::is_same_v<T,ObjectGuid>) return &resurrection;
        else return &npcs;
    }
};
struct Event {explicit Event(char const*){}};
struct SpellEntry {uint32 cost=100;};
struct Spell {static uint32 CalculatePowerCost(SpellEntry const* entry,Player*){return entry->cost;}};
struct Snapshot {Player* bot=nullptr; bool casting=false;};
enum class Spec {Unknown,Restoration,Holy};
struct BotMem {
    struct Pending {bool active=false,opening=false;} healPending;
    bool insideFsm=false,modeLogged=true,holdThisTick=false,castThisTick=false;
    bool prepDrinking=false,prepRecovering=false;
    uint8 prepOrigForm=0;
    uint32 lastDecisionMs=0,tickCount=0;
    int mode=0;
    Spec spec=Spec::Holy;
};
namespace ai::dpsfsm {enum class TickResult {Acted,Hold,Decline};}
enum class DecisionMode {Fsm,Legacy};
struct HealCfg {char const* tag="fixture";};
namespace env {
uint32 now=1000;
bool safe=true, pull=false, rezKnown=false, rezReady=true,
     resurrecting=false, issued=false, actionResult=true, actionPossible=true,
     opening=false,healMarksCast=true,healSetsIssued=false,healStartsCasting=false;
int flushes=0,healCalls=0,specDetections=0;
DecisionMode mode=DecisionMode::Fsm;
ai::dpsfsm::TickResult healResult=ai::dpsfsm::TickResult::Acted;
std::vector<std::string> actions;
std::map<uint32,Unit*> units;
BotMem memory;
}
struct PlayerbotAI {
    Player* bot; Context context;
    Player* GetBot(){return bot;}
    static bool IsHeal(Player* player){return player->heal;}
    bool SkillIssuedThisTick(){return env::issued;}
    bool IsResurrectingPartyMember(){return env::resurrecting;}
    Context* GetAiObjectContext(){return &context;}
    Unit* GetUnit(ObjectGuid guid){auto it=env::units.find(guid.id);return it==env::units.end()?nullptr:it->second;}
    bool HasAura(char const*,Player*){return false;}
    bool CanDoSpecificAction(char const*,bool,bool){return env::actionPossible;}
    bool DoSpecificAction(std::string const& name,Event,bool){env::actions.push_back(name);return env::actionResult;}
};
struct WorldTimer {
    static uint32 getMSTime(){return env::now;}
    static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}
};
BotMem* Mem(uint32){return &env::memory;}
struct Facade {SpellEntry entry;SpellEntry const* LookupSpellInfo(uint32 id){return id?&entry:nullptr;}} sServerFacade;
struct Log {template<class... T> void outError(char const*,T...){}} sLog;
namespace partypos {bool SafeFromHazards(Player*,float,float){return env::safe;}}
namespace refreshment {
bool Drinking(Player* player){return player->drinking;}
bool Eating(Player* player){return player->eating;}
}
namespace ai {
bool IsPartyEscort(Player*,Unit* unit){return unit&&unit->escort;}
struct PullStrategy {
    static PullStrategy* Get(PlayerbotAI*){return nullptr;}
    bool IsPullPendingToStart(){return false;}
};
}
struct Qualified {
    static std::string MultiQualify(std::initializer_list<char const*> parts,char const* separator){
        std::string text;for(auto part:parts){if(!text.empty())text+=separator;text+=part;}return text;
    }
};
enum {SPELL_AURA_MOD_HEALING_PCT=10};
struct HealPullContext {};
HealPullContext HealPullAssignment(Player*){return {};}
bool HealInWorkingRange(Player*,Unit* patient,HealPullContext const&,float range){return patient->distance<=range;}
double TP(BotMem*,char const*,double fallback){return fallback;}
bool PullAdmissionGate(Player*,BotMem*){return false;}
bool PullBlocksRecovery(Player*){return env::pull;}
uint32 HealSafeNow(){return env::now;}
void HealFlushPending(PlayerbotAI*,BotMem*,Snapshot&,uint32){++env::flushes;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return env::rezKnown?1:0;}
bool Ready(Player*,uint32){return env::rezReady;}
ShapeshiftForm DrWantedForm(PlayerbotAI*,BotMem*){return FORM_TREE;}
bool DrInRoleForm(ShapeshiftForm want,ShapeshiftForm current){return want==current;}
bool HealOpeningActive(PlayerbotAI*,BotMem*,Player*){return env::opening;}
DecisionMode ResolveMode(BotMem*,bool& derived){derived=false;return env::mode;}
char const* DecisionModeName(DecisionMode){return "fixture";}
char const* SpecName(Spec){return "fixture";}
Spec DetectSpec(PlayerbotAI*){++env::specDetections;return Spec::Restoration;}
HealCfg const* HealCfgFor(int,Spec){static HealCfg cfg;return &cfg;}
void BuildSnapshot(PlayerbotAI*,BotMem*,Snapshot& snapshot){snapshot.bot=nullptr;}
ai::dpsfsm::TickResult TickHealFsm(PlayerbotAI* ai,BotMem* memory,Snapshot&){
    ++env::healCalls;
    memory->castThisTick=env::healMarksCast&&env::healResult==ai::dpsfsm::TickResult::Acted;
    env::issued=env::issued||env::healSetsIssued;
    ai->bot->casting=ai->bot->casting||env::healStartsCasting;
    return env::healResult;
}
void ManaLogTick(BotMem*,Player*){}

@PRODUCTION@

int checks=0,failures=0;
void check(bool passed,char const* name){++checks;if(!passed){++failures;std::cerr<<"FAIL "<<name<<'\n';}}
struct Fixture {
    Map map,otherMap;
    Player healer,patient;
    Unit corpse,escort;
    Group group;
    PlayerbotAI ai{&healer,{}};
    Fixture(){
        env::now=1000;env::safe=true;env::pull=false;
        env::rezKnown=false;env::rezReady=true;env::resurrecting=false;
        env::issued=false;env::actionResult=true;env::actionPossible=true;
        env::opening=false;env::healMarksCast=true;env::healSetsIssued=env::healStartsCasting=false;
        env::flushes=env::healCalls=env::specDetections=0;
        env::actions.clear();env::units.clear();env::memory={};env::mode=DecisionMode::Fsm;
        env::healResult=ai::dpsfsm::TickResult::Acted;
        healer.ai=&ai;healer.map=patient.map=corpse.map=escort.map=&map;
        patient.guid=2;corpse.guid=3;escort.guid=4;
        healer.group=patient.group=&group;
        group.refs={{&healer,nullptr},{&patient,nullptr}};group.refs[0].after=&group.refs[1];
        env::units={{1,&healer},{2,&patient},{3,&corpse},{4,&escort}};
        corpse.death=CORPSE;corpse.alive=false;
    }
    BotMem* memory(){return &env::memory;}
};
int main(){
    for(auto cls:{CLASS_PRIEST,CLASS_PALADIN,CLASS_SHAMAN,CLASS_DRUID}){
        Fixture f;f.healer.cls=cls;f.patient.hp=6000;
        f.healer.mana=4000;
        if(cls==CLASS_DRUID)f.healer.form=FORM_TREE;
        check(TickNonCombatRecovery(&f.ai),"injured ally gets a real HealCore attempt before recovery");
        check(env::actions.empty(),"no drink/food/form action steals the treatment tick");
        check(!f.memory()->insideFsm&&env::flushes==1,"recovery restores FSM scope and flushes pending");
        check(HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"out-of-combat injured ally requests dispatch");
        check(env::healCalls==1&&f.memory()->tickCount==1&&f.memory()->castThisTick,
              "out-of-combat treatment reaches the existing HealCore executor");
    }
    {Fixture f;f.healer.hp=5000;check(TickNonCombatRecovery(&f.ai)&&env::healCalls==1,"injured healer gets treatment before food");
     check(HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"self injury requests healing");}
    {Fixture f;f.healer.mana=4000;
     check(TickNonCombatRecovery(&f.ai)&&env::actions==std::vector<std::string>{"drink"},
           "healthy party retains ordinary drinking");
     check(!HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"healthy idle party has no healing work");}
    {Fixture f;f.healer.heal=false;f.healer.mana=4000;f.patient.hp=5000;
     check(TickNonCombatRecovery(&f.ai)&&env::actions==std::vector<std::string>{"drink"},
           "nonhealer retains recovery despite an injured ally");}
    {Fixture f;f.healer.mana=7500;f.healer.standing=false;f.healer.drinking=true;
     check(NeedsNonCombatRecovery(&f.ai)&&TickNonCombatRecovery(&f.ai)&&env::actions.empty(),
           "active fixed-rate drink can finish without refreshing");
     f.healer.drinking=false;f.healer.mana=9000;
     check(NeedsNonCombatRecovery(&f.ai)&&TickNonCombatRecovery(&f.ai)
           &&env::actions==std::vector<std::string>{"drink"},"seated recovery continues above the drinking entry threshold");
     f.healer.mana=f.healer.maxMana;
     check(!NeedsNonCombatRecovery(&f.ai),"full mana ends the drinking session");
     f.healer.mana=9000;f.healer.standing=true;
     check(!NeedsNonCombatRecovery(&f.ai),"standing above the entry threshold does not start a drink");}
    {Fixture f;f.patient.hp=5000;env::rezKnown=true;f.ai.context.resurrection.value=ObjectGuid(3);
     check(TickNonCombatRecovery(&f.ai)&&env::actions==std::vector<std::string>{"resurrection"},
           "available resurrection retains priority over living-patient healing");}
    {Fixture f;f.healer.cls=CLASS_DRUID;f.healer.form=FORM_TREE;f.patient.hp=5000;
     env::rezKnown=true;f.ai.context.resurrection.value=ObjectGuid(3);
     check(TickNonCombatRecovery(&f.ai)&&env::actions==std::vector<std::string>{"caster form"},
           "druid resurrection retains its native form prerequisite");
     check(!f.memory()->insideFsm&&f.memory()->prepOrigForm==FORM_TREE,"resurrection preserves original form and scope");}
    {Fixture f;f.patient.hp=5000;env::resurrecting=true;
     check(TickNonCombatRecovery(&f.ai)&&env::actions.empty(),"active resurrection retains its tick");}
    {Fixture f;f.patient.hp=5000;env::rezKnown=true;env::rezReady=false;f.ai.context.resurrection.value=ObjectGuid(3);
     check(TickNonCombatRecovery(&f.ai)&&env::healCalls==1&&env::actions.empty(),"unready resurrection does not starve living patients");}
    for(auto result:{ai::dpsfsm::TickResult::Decline,ai::dpsfsm::TickResult::Hold}){
        Fixture f;f.patient.hp=5000;f.healer.mana=0;env::healResult=result;
        check(TickNonCombatRecovery(&f.ai)&&env::healCalls==1&&env::actions==std::vector<std::string>{"drink"},
              "unaffordable or held healing does not starve zero-mana recovery");
        check(!f.memory()->insideFsm,"failed treatment restores recovery FSM scope");
    }
    {Fixture f;f.patient.hp=5000;f.healer.mana=0;env::mode=DecisionMode::Legacy;
     check(TickNonCombatRecovery(&f.ai)&&!env::healCalls&&env::actions==std::vector<std::string>{"drink"},
           "non-FSM mode preserves recovery without borrowing HealCore");}
    {Fixture f;f.patient.hp=5000;f.healer.mana=0;f.memory()->lastDecisionMs=950;
     check(TickNonCombatRecovery(&f.ai)&&!env::healCalls&&env::actions==std::vector<std::string>{"drink"},
           "throttled treatment still permits mana recovery");}
    for(int nativeSignal:{0,1}){
        Fixture f;f.patient.hp=5000;f.healer.mana=0;
        env::healResult=ai::dpsfsm::TickResult::Hold;env::healMarksCast=false;
        env::healSetsIssued=nativeSignal==0;env::healStartsCasting=nativeSignal==1;
        check(TickNonCombatRecovery(&f.ai)&&env::healCalls==1&&env::actions.empty(),
              "native issued action or active spell retains the healing tick");
    }
    {Fixture f;f.patient.hp=5000;f.memory()->spec=Spec::Unknown;
     check(TickNonCombatRecovery(&f.ai)&&env::specDetections==1&&f.memory()->spec==Spec::Restoration,
           "first out-of-combat treatment detects missing specialization");}
    {Fixture f;f.patient.hp=5000;f.patient.distance=35.01f;f.healer.mana=4000;
     check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"out-of-range injury excluded");
     check(TickNonCombatRecovery(&f.ai),"unreachable ally does not starve drinking");
     f.patient.distance=35;check(HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"working range boundary accepted");
     f.patient.los=false;check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"no LOS injury excluded");
     f.patient.los=true;f.patient.map=&f.otherMap;check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"other map injury excluded");
     f.patient.map=&f.map;f.patient.alive=false;check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"dead patient excluded");}
    {Fixture f;f.patient.hp=8000;
     check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"configured recovery handoff threshold retained");
     f.patient.hp=7999;check(HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"below threshold requests healing");}
    {Fixture f;f.healer.heal=false;f.healer.hp=5000;
     check(TickNonCombatRecovery(&f.ai)&&env::actions==std::vector<std::string>{"food"},"nonhealer injury retains food");}
    {Fixture f;env::opening=true;check(HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"pending opening dispatches before combat");}
    {Fixture f;f.memory()->healPending.active=true;check(HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"pending heal dispatches after combat ends");}
    {Fixture f;f.patient.combat=true;check(!TickNonCombatRecovery(&f.ai),"party combat prevents eating/drinking");
     check(HealNeedsDispatch(&f.ai,f.memory(),&f.healer),"party combat dispatches an individually idle healer");
     check(DispatchHealFsm(&f.ai,f.memory(),&f.healer)&&env::healCalls==1,"combat dispatch preserved");}
    for(auto result:{ai::dpsfsm::TickResult::Hold,ai::dpsfsm::TickResult::Decline}){
        Fixture f;env::healResult=result;
        check(DispatchHealFsm(&f.ai,f.memory(),&f.healer)&&env::healCalls==1,"HealCore hold/decline retains cast ownership");
        check(f.memory()->holdThisTick==(result==ai::dpsfsm::TickResult::Hold),"only Hold reserves hold flag");
    }
    {Fixture f;f.memory()->lastDecisionMs=950;
     check(!DispatchHealFsm(&f.ai,f.memory(),&f.healer)&&!env::healCalls,"decision throttle preserved");
     f.memory()->healPending.active=f.memory()->healPending.opening=true;
     check(DispatchHealFsm(&f.ai,f.memory(),&f.healer)&&env::healCalls==1,"opening settlement bypasses ordinary throttle");}
    {Fixture f;f.escort.escort=true;f.escort.hp=5000;f.ai.context.npcs.value={ObjectGuid(4)};
     check(HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"injured party escort requests healing");
     f.escort.healingModifier=-100;check(!HealAnyPatientHurt(&f.ai,f.memory(),&f.healer),"fully healing-immune escort excluded");}
    {Fixture f;check(!HealNeedsDispatch(nullptr,f.memory(),&f.healer),"null AI guard retained");
     check(!DispatchHealFsm(&f.ai,nullptr,&f.healer),"null memory guard retained");}
    std::cout<<"Out-of-combat healing: checks="<<checks<<" failures="<<failures<<'\n';
    return failures?1:0;
}
