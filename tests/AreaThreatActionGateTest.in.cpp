#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
#include <type_traits>
using uint8=std::uint8_t;
using uint32=std::uint32_t;
struct ObjectGuid{uint32 value=1;bool IsCreature()const{return true;}};
struct Map {bool dungeon=true;bool IsDungeon()const{return dungeon;}bool IsRaid()const{return false;}};
struct Player;
struct PlayerbotAI;
struct ThreatManager {float tank=100;float getThreat(Player*)const{return tank;}};
struct Unit {
    bool alive=true,world=true,friendly=false,engaged=true,oldHold=true,areaHold=false,ranked=false;
    ThreatManager threat;
    bool IsInWorld()const{return world;}bool IsAlive()const{return alive;}
    bool IsInCombat()const{return engaged;}ThreatManager& getThreatManager(){return threat;}
    ObjectGuid GetObjectGuid()const{return {};}
};
struct Session{void SendPlaySpellVisual(ObjectGuid,uint32){}};
struct GroupReference {Player* player=nullptr;GroupReference* after=nullptr;
    GroupReference* next(){return after;}Player* getSource(){return player;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit {
    bool tank=false;Map map;Group* group=nullptr;Unit* victim=nullptr;PlayerbotAI* ai=nullptr;Session session;
    Group* GetGroup(){return group;}Map* GetMap(){return &map;}
    Unit* GetVictim(){return victim;}PlayerbotAI* GetPlayerbotAI(){return ai;}
    Session* GetSession(){return &session;}
};
template<class T>struct Value {T value{};T Get()const{return value;}};
struct AiObjectContext {
    Value<ObjectGuid> current;Value<uint8> threat{95},wait{5};Value<time_t> start{time(nullptr)-1};
    Value<bool> group{true},high{true},medium{false};
    template<class T>Value<T>* GetValue(char const* name,char const* qualifier="") {
        (void)qualifier;
        std::string const key=name;
        if constexpr(std::is_same_v<T,ObjectGuid>)return &current;
        else if constexpr(std::is_same_v<T,uint8>)return key=="threat"?&threat:&wait;
        else if constexpr(std::is_same_v<T,time_t>)return &start;
        else {return key=="group"?&group:(std::string(qualifier)=="high threat"?&high:&medium);}
    }
};
#define AI_VALUE(type,name) context->GetValue<type>(name)->Get()
#define AI_VALUE2(type,name,param) context->GetValue<type>(name,param)->Get()
enum class BotState {BOT_STATE_COMBAT};
struct PullStrategy {
    bool pulling=false;
    bool HasPendingManualPull()const{return false;}
    bool IsPlayerPullback()const{return pulling;}
    static PullStrategy* Get(PlayerbotAI*);
};
struct PlayerbotAI {
    Player* bot=nullptr;Unit* selected=nullptr;AiObjectContext context;bool waitStrategy=true;PullStrategy pull;
    bool HasStrategy(char const* name,BotState)const{return std::string(name)=="wait for attack"&&waitStrategy;}
    Player* GetBot(){return bot;}AiObjectContext* GetAiObjectContext(){return &context;}
    Unit* GetUnit(ObjectGuid){return selected;}static bool IsTank(Player* player){return player->tank;}
    Player* GetMaster(){return nullptr;}
};
PullStrategy* PullStrategy::Get(PlayerbotAI* ai){return ai?&ai->pull:nullptr;}
struct SpellEntry {uint32 Id=0;bool area=false,positive=false;};
std::map<uint32,SpellEntry> spells;
bool IsPositiveSpell(SpellEntry const* spell){return spell->positive;}
struct Facade {
    SpellEntry const* LookupSpellInfo(uint32 id)const{auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;}
    bool IsAlive(Player* player)const{return player->alive;}
    bool IsFriendlyTo(Player* bot,Unit* target)const{return target==bot||target->friendly;}
    bool IsHostileTo(Player* bot,Unit* target)const{return !IsFriendlyTo(bot,target);}
    float tankDistance=0;float GetDistance2d(Player*,Player*)const{return tankDistance;}
    ThreatManager& GetThreatManager(Unit* target)const{return target->threat;}
}sServerFacade;
struct Config {uint8 waitForAttackThreatHoldPercent=100;float waitForAttackTankBackDistance=10;}sPlayerbotAIConfig;
namespace ai {
enum class ActionThreatType {ACTION_THREAT_NONE,ACTION_THREAT_LOW,ACTION_THREAT_SINGLE,ACTION_THREAT_AOE};
struct Action {
    virtual ~Action()=default;std::string name="damage";Unit* target=nullptr;
    ActionThreatType type=ActionThreatType::ACTION_THREAT_SINGLE;
    virtual ActionThreatType getThreatType(){return type;}std::string const& getName()const{return name;}
    virtual Unit* GetTarget(){return target;}
};
struct CastSpellAction:Action {uint32 id=0;uint32 GetSpellID()const{return id;}};
struct AttackAction {
    static bool IsDamageArea(SpellEntry const* spell){return spell&&spell->area;}
    static bool ShouldControlThreat(PlayerbotAI*,Player* bot,Unit*){return !bot->tank;}
    static bool UsesRankedTankCeiling(Unit* target,Player*){return target&&target->ranked;}
    static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit* target){return target&&target->oldHold;}
    static bool WaitingForTankThreat(PlayerbotAI* ai,Player* bot,Unit* target,SpellEntry const* spell){
        if(!IsDamageArea(spell))return WaitingForTankThreat(ai,bot,target);
        return spell->Id!=10&&(!target||target->areaHold);
    }
};
namespace dpsfsm {bool CanStartDamageArea(Player*,SpellEntry const*,Unit*);}
struct ThreatValue{static float GetTankThreat(PlayerbotAI*,Unit* target){return target->threat.tank;}};
struct PossibleAttackTargetsValue{static bool IsEngagedAttacker(Unit* target,Player*){return target->engaged;}};
struct WaitForAttackStrategy {static bool ShouldWait(PlayerbotAI*);static bool ShouldWait(PlayerbotAI*,SpellEntry const*,Unit*,bool checkThreat=true);static uint8 GetWaitTime(PlayerbotAI*);};
struct Multiplier {PlayerbotAI* ai;Player* bot;AiObjectContext* context;
    explicit Multiplier(PlayerbotAI* owner):ai(owner),bot(owner->bot),context(&owner->context){}};
struct WaitForAttackMultiplier:Multiplier {using Multiplier::Multiplier;float GetValue(Action*);};
struct ThreatMultiplier:Multiplier {using Multiplier::Multiplier;float GetValue(Action*);};
}
using namespace ai;
// ACTUAL_WAIT_HELPER
namespace ai::dpsfsm {
bool CanStartDamageArea(Player* bot,SpellEntry const* spell,Unit* target) {
    return !WaitForAttackStrategy::ShouldWait(bot->GetPlayerbotAI(),spell,target,false)
        && !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(),bot,target,spell);
}}
// ACTUAL_WAIT_PUBLIC
// ACTUAL_WAIT_TIME
// ACTUAL_WAIT_MULTIPLIER
// ACTUAL_THREAT_MULTIPLIER
bool MechanicCastAllowed(PlayerbotAI* ai,Unit* threatTarget,SpellEntry const* spell){
// ACTUAL_ENGINE_GUARD
    return true;
}
int main(){
    int checks=0,failures=0;
    auto check=[&](bool valid,char const* label){++checks;if(!valid){++failures;std::cout<<"FAIL "<<label<<"\n";}};
    Player bot,tank;PlayerbotAI owner,tankAi;owner.bot=&bot;tankAi.bot=&tank;bot.ai=&owner;tank.ai=&tankAi;tank.tank=true;
    GroupReference tankRef{&tank,nullptr};Group group{&tankRef};bot.group=&group;
    Unit primary,secondary;bot.victim=&primary;owner.selected=&primary;
    spells[10]={10,true,false};spells[20]={20,true,false};spells[30]={30,false,false};spells[40]={40,false,true};
    CastSpellAction cast;cast.target=&primary;cast.type=ActionThreatType::ACTION_THREAT_AOE;cast.id=20;
    ThreatMultiplier threat(&owner);WaitForAttackMultiplier wait(&owner);
    check(threat.GetValue(&cast)==1,"specific safe area survives legacy 50 percent and high threat");
    check(wait.GetValue(&cast)==1,"specific safe area survives percentage wait");
    primary.areaHold=true;
    check(threat.GetValue(&cast)==0,"unsafe area remains suppressed");
    check(wait.GetValue(&cast)==0,"unsafe area remains waiting");
    cast.id=10;
    check(threat.GetValue(&cast)==1,"rank one Blizzard survives legacy threat multiplier");
    check(wait.GetValue(&cast)==1,"rank one Blizzard survives percentage wait");
    cast.id=30;cast.type=ActionThreatType::ACTION_THREAT_SINGLE;
    check(threat.GetValue(&cast)==0,"single target retains high threat suppression");
    owner.context.threat.value=100;
    check(wait.GetValue(&cast)==0,"single target suppresses at the 100% hold line");
    owner.context.threat.value=95;
    cast.id=999;cast.type=ActionThreatType::ACTION_THREAT_AOE;
    check(threat.GetValue(&cast)==0,"missing spell data retains old area maximum");
    Action generic;generic.type=ActionThreatType::ACTION_THREAT_AOE;
    check(threat.GetValue(&generic)==0,"untyped area action cannot receive blanket exemption");
    cast.id=20;primary.areaHold=false;secondary.areaHold=true;cast.target=&secondary;
    check(threat.GetValue(&cast)==0,"threat multiplier uses concrete hostile action target");
    check(wait.GetValue(&cast)==0,"wait multiplier uses concrete hostile action target");
    cast.target=&bot;
    check(threat.GetValue(&cast)==1,"self centered area uses enemy victim budget");
    check(wait.GetValue(&cast)==1,"self centered wait uses enemy victim budget");
    cast.id=10;cast.target=&primary;tankAi.pull.pulling=true;
    check(wait.GetValue(&cast)==0,"rank one Blizzard preserves tank pullback wait");
    tankAi.pull.pulling=false;primary.engaged=false;primary.threat.tank=0;
    check(wait.GetValue(&cast)==0,"rank one Blizzard preserves unengaged tank pickup gate");
    primary.engaged=true;primary.threat.tank=100;sServerFacade.tankDistance=20;
    check(wait.GetValue(&cast)==0,"rank one Blizzard preserves opening timer");
    owner.context.start.value=time(nullptr)-10;
    check(wait.GetValue(&cast)==1,"expired opening timer releases safe area");
    owner.waitStrategy=false;
    check(wait.GetValue(&cast)==1,"disabled wait strategy stays disabled");
    owner.waitStrategy=true;sServerFacade.tankDistance=0;owner.context.threat.value=100;
    check(WaitForAttackStrategy::ShouldWait(&owner),"public wait API retains old target gate");
    primary.areaHold=true;
    check(!MechanicCastAllowed(&owner,&primary,&spells[20]),"mechanic guard rejects unsafe concrete area");
    primary.areaHold=false;
    check(MechanicCastAllowed(&owner,&primary,&spells[20]),"mechanic guard admits safe concrete area");
    primary.areaHold=true;
    check(MechanicCastAllowed(&owner,&primary,&spells[10]),"mechanic guard admits only rank one exception");
    check(!MechanicCastAllowed(&owner,&primary,&spells[30]),"mechanic guard keeps single target gate");
    check(!MechanicCastAllowed(&owner,&primary,nullptr),"unknown mechanic action retains old gate");
    check(MechanicCastAllowed(&owner,&primary,&spells[40]),"friendly mechanic support remains allowed");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
