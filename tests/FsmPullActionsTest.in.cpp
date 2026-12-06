#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
#include <type_traits>
#include <vector>
using uint32=std::uint32_t;
struct Player;struct PlayerbotAI;struct PullStrategy;struct Action;
struct ObjectGuid {uint32 value=0;void Clear(){value=0;}};
enum {REACT_PASSIVE=0,REACT_DEFENSIVE=1,REACT_AGGRESSIVE=2,TYPEID_UNIT=1};
enum class MovementOwner {Opening,ManualPull,ManualPullback,Mechanic};
time_t clockNow=100;
time_t PullTime(time_t*){return clockNow;}
#define time PullTime
struct Unit {
    bool alive=true,world=true,sameMap=true,evade=false,combat=false;
    bool IsInCombat()const{return combat;}
    ObjectGuid guid{2};bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit*)const{return sameMap;}ObjectGuid GetObjectGuid()const{return guid;}
    int GetTypeId()const{return TYPEID_UNIT;}
    struct Combat {bool evade;bool IsInEvadeMode()const{return evade;}};
    Combat GetCombatManager()const{return {evade};}
};
struct UnitAI {int reaction=REACT_AGGRESSIVE,sets=0,attacks=0;
    int GetReactState()const{return reaction;}void SetReactState(int r){reaction=r;++sets;}
    void AttackStart(Unit*){++attacks;}};
struct Creature:Unit {UnitAI creatureAI;UnitAI* AI(){return &creatureAI;}};
using Pet=Creature;
struct MotionMaster {
    std::vector<std::string> operations;MovementOwner owner=MovementOwner::ManualPull;int holds=0;
    void StopOwnedBotMovement(MovementOwner requested){
        operations.push_back(requested==MovementOwner::ManualPull?"stop-manual":"stop-opening");
        if(owner==requested)owner=MovementOwner::Opening;
    }
    void ReserveBotMovement(MovementOwner requested){operations.push_back("reserve-return");owner=requested;}
    void HoldBotPosition(MovementOwner){++holds;}
};
struct Player:Unit {bool teleport=false,casting=false;MotionMaster motion;Pet pet;bool hasPet=true;
    bool IsBeingTeleported()const{return teleport;}MotionMaster* GetMotionMaster(){return &motion;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}
    Pet* GetPet(){return hasPet?&pet:nullptr;}float GetPositionX(){return 1;}
    float GetPositionY(){return 2;}float GetPositionZ(){return 3;}
    uint32 GetGUIDLow(){return 1;}uint32 GetMapId(){return 585;}uint32 GetInstanceId(){return 1;}
};
struct Event {Player* owner=nullptr;Event()=default;explicit Event(char const*){}Player* getOwner()const{return owner;}};
struct PositionEntry {bool isSet()const{return true;}};
using PositionMap=std::map<std::string,PositionEntry>;
struct AiObjectContext {
    std::map<std::string,Action*> actions;PositionMap positions{{"pull",{}}};ObjectGuid target{2};
    Action* GetAction(std::string const& name){auto it=actions.find(name);return it==actions.end()?nullptr:it->second;}
    template<class T> T Value(char const*){if constexpr(std::is_same_v<T,PositionMap&>)return positions;else return target;}
};
#define AI_VALUE(type,name) ai->GetAiObjectContext()->Value<type>(name)
struct PlayerbotAI {
    Player* bot=nullptr;PullStrategy* pull=nullptr;AiObjectContext context;
    bool issued=false,prepared=true,pickup=false,pickupSuccess=true,reachUseful=false,reachPossible=true;
    bool pullUseful=true,pullPossible=true,pullSuccess=true,end=false;
    int preparations=0,pickups=0,reaches=0,pulls=0,durations=0,lastEvents=0,triggerCalls=0;
    uint32 duration=0;Unit* victim=nullptr;std::vector<std::string> phases;
    Player* GetBot(){return bot;}AiObjectContext* GetAiObjectContext(){return &context;}
    bool SkillIssuedThisTick(){return issued;}void SetLastEvent(Event&){++lastEvents;}
    void SetActionDuration(Action const*);Unit* GetUnit(ObjectGuid){return victim;}
    static bool PullAdmissionTraceEnabled(){return false;}
};
struct Action {
    PlayerbotAI* ai;Player* bot;uint32 duration=50;bool useful=true,possible=true,result=true,reaction=true,verbose=false;
    int calls=0;explicit Action(PlayerbotAI* a):ai(a),bot(a->bot){}
    virtual bool Execute(Event&){++calls;ai->phases.push_back("pre");return result;}
    virtual bool isUseful(){return useful;}virtual bool isPossible(){return possible;}
    void SetReaction(bool r){reaction=r;}void MakeVerbose(bool v){verbose=v;}
    void SetDuration(uint32 d){duration=d;}Player* GetMaster(){return nullptr;}
};
void PlayerbotAI::SetActionDuration(Action const* action){++durations;duration=action->duration;}
struct PullStrategy {
    enum class OpeningMode {Automatic,Ranged,Push};enum {TRACE_START_ACTION,TRACE_STARTED};
    PlayerbotAI* ai;Unit* target=nullptr;bool pendingToStart=true,started=true,refresh=true,failure=false;
    bool boss=false,manual=false,playerOpening=false,playerPullback=false,playerPullbackReturning=false,saved=false;
    OpeningMode openingMode=OpeningMode::Automatic;std::string pre;int petReaction=REACT_DEFENSIVE;
    time_t pullStartTime=100,manualPullAt=0;ObjectGuid manualPullRequester;uint32 manualPullSpline=5;
    int ends=0,requests=0,pathRecords=0,failureReports=0;
    struct Trail {struct Point{float x,y,z;};void Finish(Point){}uint32 Size(){return 2;}}playerPullbackTrail;
    explicit PullStrategy(PlayerbotAI* a):ai(a){}static PullStrategy* Get(PlayerbotAI* a){return a->pull;}
    bool IsPullPendingToStart()const{return pendingToStart;}bool HasPullStarted()const{return started;}
    char const* GetManualPullFailure()const{return failure?"failure":nullptr;}
    bool RefreshManualPullOpener(){return refresh;}OpeningMode GetOpeningMode()const{return openingMode;}
    bool IsPlayerPullback()const{return playerPullback;}Unit* GetTarget()const{return target;}
    bool HasPendingPlayerOpening()const{return playerOpening;}bool HasPendingManualPull()const{return manual;}
    bool IsBossOpening(Unit*)const{return boss;}time_t GetPullStartTime()const{return pullStartTime;}
    time_t GetMaxPullTime()const{return 15;}void RequestPull(Unit*,bool reset){++requests;if(reset)pullStartTime=clockNow;}
    std::string GetPreActionName()const{return pre;}bool HasSavedPetReactState()const{return saved;}
    void SetPetReactState(int r){petReaction=r;saved=true;}int GetPetReactState(){return petReaction;}
    template<class... T>void TracePull(T...){}bool IsManualPullTarget(Unit*){return manual;}
    void RecordPlayerPullbackPath(){++pathRecords;}void OnPullStarted();
    void OnPullEnded(){++ends;pendingToStart=started=saved=false;target=nullptr;}
    void ReportManualPullFailure(char const*){++failureReports;}
};
struct PullStartAction:Action {using Action::Action;bool Execute(Event&) override;};
struct PullEndAction:Action {using Action::Action;bool Execute(Event&) override;};
struct ReachPullAction:Action {
    using Action::Action;bool isUseful()override{return ai->reachUseful;}
    bool Execute(Event&)override{++ai->reaches;ai->phases.push_back("reach");return true;}
protected:
    bool isPossible()override{return ai->reachPossible;}
};
struct PullAction:Action {
    using Action::Action;bool isUseful(){return ai->pullUseful;}bool isPossible(){return ai->pullPossible;}
    bool Execute(Event&)override{++ai->pulls;ai->phases.push_back("pull");if(ai->pullSuccess)ai->pull->OnPullStarted();return ai->pullSuccess;}
};
struct PullEndTrigger {PlayerbotAI* ai;explicit PullEndTrigger(PlayerbotAI* a):ai(a){}
    bool IsActive(){++ai->triggerCalls;return ai->end;}};
struct WorldTimer {static uint32 getMSTime(){return 1000;}};
namespace ai::combatmovement {struct State {uint32 manualPullbackUntil=0,manualPullbackMoveAt=0;}state;
State& StateOf(Player*){return state;}}
namespace ai::pullback {void Started(Player*,Unit*){}}
namespace ai::dpsfsm {
bool TickPull(PlayerbotAI*);
bool CanExecutePreparedPull(PlayerbotAI* ai,Unit*){++ai->preparations;return ai->prepared;}
}
bool IsTankCombatPickup(PlayerbotAI* ai){return ai->pickup;}
bool ExecuteTankCombatPickup(PlayerbotAI* ai,Unit*,Player* =nullptr){
    ++ai->pickups;if(!ai->pickupSuccess)return false;
    if(ai->pull->IsPlayerPullback())ai->pull->OnPullStarted();else ai->pull->OnPullEnded();return true;
}
struct Logger {template<class... T>void outError(char const*,T...){}}sLog;
struct Config {uint32 reactDelay=100;}sPlayerbotAIConfig;
template<class... T>void TraceAdmissionPullState(T...){}
// PRODUCTION_FUNCTIONS

int checks=0,failures=0;
void check(bool passed,char const* name){++checks;if(!passed){++failures;std::cout<<"FAIL "<<name<<'\n';}}
struct Fixture {
    Player bot;PlayerbotAI ai;Unit target;PullStrategy pull;Action pre;
    Fixture():pull(&ai),pre(Setup()){
        ai.pull=&pull;pull.target=&target;ai.victim=&target;ai.context.actions["stance"]=&pre;clockNow=100;
    }
    PlayerbotAI* Setup(){ai.bot=&bot;return &ai;}
    bool tick(){return ai::dpsfsm::TickPull(&ai);}
};
int main(){
    {Fixture f;ai::gruul::FinishOpening(&f.ai,&f.target);
         check(!f.pull.ends,"Gruul preparation retains the pending native opener");
         f.target.combat=true;f.pull.playerPullback=true;f.pull.saved=true;
         f.bot.motion.owner=MovementOwner::Mechanic;
         ai::gruul::FinishOpening(&f.ai,&f.target);
         check(f.pull.ends==1&&!f.pull.target&&!f.pull.pendingToStart,"combat handoff retires pending pull and rally target immediately");
         check(!f.ai.context.positions.count("pull")&&f.bot.pet.creatureAI.reaction==REACT_DEFENSIVE,
               "combat handoff executes the public pull cleanup and restores pet state");
         check(f.bot.motion.owner==MovementOwner::Mechanic,"combat handoff preserves encounter movement owner");
         ai::gruul::FinishOpening(&f.ai,&f.target);
         check(f.pull.ends==1,"combat handoff is idempotent");}
    {Fixture f;Unit other;other.combat=true;ai::gruul::FinishOpening(&f.ai,&other);
         check(!f.pull.ends,"encounter handoff preserves a pull for another target");}
    {Fixture f;f.ai.pull=nullptr;check(!f.tick(),"no strategy continues FSM");}
    {Fixture f;f.pull.pendingToStart=f.pull.started=false;check(!f.tick(),"idle strategy continues FSM");}
    {Fixture f;f.bot.alive=false;check(!f.tick()&&!f.ai.pulls,"dead bot does not pump");}
    {Fixture f;f.bot.teleport=true;check(!f.tick()&&!f.ai.pulls,"teleport does not pump");}
    {Fixture f;f.ai.end=true;check(f.tick()&&f.ai.pulls==1&&f.pull.ends==0&&f.ai.triggerCalls==0,
         "ordinary pendingToStart at contact emits before started end conditions");
         check(!f.pull.pendingToStart&&f.pull.started,"real opener clears pendingToStart");}
    {Fixture f;f.ai.pullSuccess=false;check(f.tick()&&f.pull.pendingToStart,"failed opener retains pendingToStart");
         check(f.tick()&&f.ai.pulls==2&&f.pull.pendingToStart,"failed opener retries without engine continuer");
         check(f.pull.saved&&f.pull.petReaction==REACT_AGGRESSIVE&&f.bot.pet.creatureAI.sets==1,
               "retry saves original pet reaction once");
         f.ai.pullSuccess=true;f.tick();f.ai.end=true;check(!f.tick()&&f.pull.ends==1,"completed opener runs end leaf");
         check(f.bot.pet.creatureAI.reaction==REACT_AGGRESSIVE&&f.bot.pet.creatureAI.attacks==1,
               "end restores original pet reaction and attack");
         check(f.ai.context.positions.count("pull")==0,"end erases pull position");}
    {Fixture f;f.ai.reachUseful=true;check(f.tick()&&f.ai.reaches==1&&!f.ai.pulls&&f.pull.pendingToStart,
         "ordinary pendingToStart executes reach before emission");
         f.ai.reachUseful=false;check(f.tick()&&f.ai.pulls==1&&!f.pull.pendingToStart,"arrival advances to opener");}
    {Fixture f;f.ai.reachUseful=true;f.ai.reachPossible=false;
         check(f.tick()&&!f.ai.reaches&&!f.ai.pulls&&f.pull.pendingToStart,"unavailable reach waits without false start");}
    {Fixture f;f.pull.pre="stance";check(f.tick()&&f.pre.calls==1&&!f.ai.pulls,"useful prerequisite owns one phase");
         check(!f.pre.reaction&&f.ai.lastEvents==2&&f.ai.duration==3000,"native prerequisite preserves event and automatic duration");
         f.pre.useful=false;check(f.tick()&&f.ai.pulls==1&&!f.pull.pendingToStart,"completed prerequisite advances on next tick");}
    {Fixture f;f.pull.pre="stance";f.pre.result=false;
         check(f.tick()&&f.pre.calls==1&&!f.ai.pulls&&f.pull.pendingToStart,"failed prerequisite retains pendingToStart phase");}
    {Fixture f;f.pull.pre="stance";f.pre.possible=false;
         check(f.tick()&&!f.pre.calls&&!f.ai.pulls,"impossible prerequisite never executes or advances");}
    {Fixture f;f.pull.pre="stance";f.pull.openingMode=PullStrategy::OpeningMode::Push;
         check(f.tick()&&!f.pre.calls&&f.ai.pulls==1,"push skips form stance seal prerequisite");}
    {Fixture f;f.pull.boss=true;f.ai.prepared=false;f.ai.reachUseful=true;clockNow=200;
         check(f.tick()&&f.pull.requests==1&&!f.ai.reaches&&!f.ai.pulls&&f.pull.pendingToStart,
               "boss preparation renews long pendingToStart without reach or end");}
    {Fixture f;f.pull.manual=true;f.ai.prepared=false;f.ai.reachUseful=true;
         check(f.tick()&&!f.ai.reaches&&!f.pull.saved,"manual preparation waits before start or reach");}
    {Fixture f;f.ai.prepared=false;f.ai.reachUseful=true;
         check(f.tick()&&f.ai.reaches==1&&!f.ai.preparations,"ordinary reach retains its original preparation admission");}
    {Fixture f;clockNow=115;check(!f.tick()&&f.pull.ends==1&&!f.ai.pulls,"ordinary pendingToStart timeout ends reservation");}
    {Fixture f;f.ai.issued=true;check(f.tick()&&!f.ai.pulls&&!f.pull.saved,"already issued skill defers pull");}
    {Fixture f;f.bot.casting=true;check(f.tick()&&!f.ai.pulls,"ongoing cast defers pendingToStart pull");}
    {Fixture f;f.ai.pullPossible=false;check(f.tick()&&!f.ai.pulls&&f.pull.pendingToStart,"native impossible opener remains pendingToStart");}
    {Fixture f;f.pull.failure=true;check(!f.tick()&&f.pull.ends==1&&f.pull.failureReports==1,"manual failure runs cleanup leaf");}
    {Fixture f;f.target.alive=false;check(!f.tick()&&f.pull.ends==1,"dead pendingToStart target runs cleanup leaf");}
    {Fixture f;f.target.evade=true;check(!f.tick()&&f.pull.ends==1&&!f.ai.pulls,"evading pending target ends before emission");}
    {Fixture f;f.pull.pendingToStart=false;check(!f.tick()&&!f.bot.motion.holds,"ordinary started pull resumes combat FSM");}
    {Fixture f;f.pull.pendingToStart=false;f.pull.openingMode=PullStrategy::OpeningMode::Ranged;
         check(f.tick()&&f.bot.motion.holds==1,"started ranged opening holds until contact");
         f.ai.end=true;check(!f.tick()&&f.pull.ends==1,"ranged contact releases hold through end leaf");}
    {Fixture f;f.pull.playerPullback=true;f.pull.manual=true;f.pull.openingMode=PullStrategy::OpeningMode::Ranged;
         check(f.tick()&&f.pull.playerPullbackReturning&&!f.pull.pendingToStart,"successful pull starts manual return");
         check(f.bot.motion.operations==std::vector<std::string>{"stop-manual","reserve-return"},
               "manual return releases outbound before reserving equal priority owner");
         check(!f.tick()&&!f.bot.motion.holds,"manual return stays with original return executor");
         Event event;f.pull.OnPullStarted();check(f.bot.motion.operations.size()==2,"repeated success does not restart return handoff");}
    {Fixture f;f.pull.playerPullback=true;f.ai.pullSuccess=false;f.tick();
         check(f.bot.motion.operations.empty()&&!f.pull.playerPullbackReturning,"failed spell never transfers return ownership");}
    {Fixture f;f.bot.motion.owner=MovementOwner::Mechanic;f.pull.pendingToStart=false;f.ai.end=true;f.tick();
         check(f.bot.motion.owner==MovementOwner::Mechanic,"end only releases pull movement owners");}
    {Fixture f;f.ai.pickup=true;check(!f.tick()&&f.ai.pickups==1&&!f.ai.pulls,"combat pickup resumes tank FSM same tick");}
    {Fixture f;f.ai.pickup=true;f.pull.playerOpening=true;
         check(f.tick()&&!f.ai.pickups&&f.ai.pulls==1,"explicit player opener survives combat pickup branch");}
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production pump/start/end/handoff, world and spell leaves are controlled interfaces\n";
    return failures?1:0;
}
