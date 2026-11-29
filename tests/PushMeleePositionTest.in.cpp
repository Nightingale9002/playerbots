#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <string>
using uint32=std::uint32_t;
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,DIST_CALC_NONE=0,
      CHASE_MOTION_TYPE=1,POINT_MOTION_TYPE=2,UNIT_STAND_STATE_STAND=0,POWER_MANA=0};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_READY};
enum class MovementOwner {ManualPull,Opening};
constexpr float kPullRangeShorten=2;
struct Player; struct PlayerbotAI; struct PullStrategy;
namespace ai {using ::PullStrategy;}
struct Unit {
    uint32 guid=2; bool alive=true,world=true,los=true,sameMap=true;
    float distance=8,combatReach=2,nativeMeleeReach=5;
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit*)const{return sameMap;}uint32 GetObjectGuid()const{return guid;}
    uint32 GetGUIDLow()const{return guid;}uint32 GetEntry()const{return 100;}
    float GetCombatReach()const{return combatReach;}
};
using Creature=Unit;
struct Map {Player* driver=nullptr;Player* GetPlayer(uint32){return driver;}Creature* GetCreature(uint32){return nullptr;}} worldMap;
struct Spline {uint32 id=1;bool finalized=true;bool Finalized()const{return finalized;}uint32 GetId()const{return id;}};
struct ChaseMovementGenerator {bool combat=true;float offset=0,angle=0;bool IsCombat()const{return combat;}float GetOffset()const{return offset;}float GetAngle()const{return angle;}};
struct MotionMaster {
    Player* bot=nullptr;Unit* target=nullptr;int type=0,chases=0,clears=0;bool allowed=true,path=true;
    ChaseMovementGenerator chase;
    float gap=-1,angle=-1;
    struct MovementScope {MovementScope(MotionMaster&,MovementOwner){}};
    bool CanChangeMovement()const{return allowed;}int GetCurrentMovementGeneratorType()const{return type;}
    ChaseMovementGenerator const* GetCurrent()const{return &chase;}
    void Clear(bool){++clears;type=0;target=nullptr;}
    void MoveChase(Unit*,float,float,bool=false,bool=false,bool=true);
};
struct SpellEntry {int castTime=0;bool channel=false;} entry;
unsigned procProbes=0;int procCharges=0;bool instantProc=false;
struct Spell {Spell(Player*,SpellEntry const*,bool){++procProbes;}};
int GetSpellCastTime(SpellEntry const* spell,Player*,Spell* probe=nullptr){return probe&&instantProc&&procCharges>0?0:spell->castTime;}
bool IsChanneledSpell(SpellEntry const* spell){return spell->channel;}
struct Player:Unit {
    int cls=CLASS_PALADIN;bool casting=false,moving=false;uint32 cooldown=0;int cooldownChecks=0;
    Spline spline;Spline* movespline=&spline;MotionMaster motion;PlayerbotAI* ai=nullptr;
    Player(){guid=1;motion.bot=this;}
    int getClass()const{return cls;}bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}
    bool IsWithinLOSInMap(Unit* u,bool)const{return u->los;}bool CanReachWithMeleeAttack(Unit* u)const{return u->distance<=u->nativeMeleeReach;}
    float GetDistance(Unit* u)const{return u->distance;}float GetDistance(Unit* u,bool,int)const{return u->distance*u->distance;}
    uint32 GetMapId()const{return 1;}uint32 GetInstanceId()const{return 1;}Map* GetMap()const{return &worldMap;}
    MotionMaster* GetMotionMaster(){return &motion;}bool IsMoving()const{return moving||!spline.finalized;}
    char const* GetName()const{return "tank";}int GetPower(int)const{return 100;}uint32 GetMaxPower(int)const{return 100;}
    float GetPositionX()const{return 0;}float GetPositionY()const{return 0;}float GetPositionZ()const{return 0;}
    bool IsStandState()const{return true;}void SetStandState(int){}bool HasInArc(Unit*)const{return true;}
    PlayerbotAI* GetPlayerbotAI()const{return ai;}
    void GetCooldownRemainingMs(SpellEntry const&,uint32& own,uint32& category,uint32& gcd,bool& permanent){
        ++cooldownChecks;own=cooldown;category=gcd=0;permanent=false;
    }
};
void MotionMaster::MoveChase(Unit* u,float g,float a,bool,bool,bool combat){++chases;target=u;gap=g;angle=a;chase.offset=g;chase.angle=a;chase.combat=combat;type=CHASE_MOTION_TYPE;if(path){bot->spline.finalized=false;++bot->spline.id;}}
struct Event {Player* owner=nullptr;Event()=default;explicit Event(char const*){}Player* getOwner()const{return owner;}};
struct Action {bool useful=true;bool isUseful()const{return useful;}};
struct PositionEntry {int sets=0;void Set(float,float,float,uint32){++sets;}};
using PositionMap=std::map<std::string,PositionEntry>;
struct Context {
    struct Value {uint32 Get(){return 100;}} value;
    Action prerequisite;int lookups=0;PositionMap positions;
    template<class T>Value* GetValue(char const*,std::string const&){return &value;}
    Action* GetAction(std::string const&){++lookups;return &prerequisite;}
};
struct PlayerbotAI {
    Player* bot=nullptr;PullStrategy* pull=nullptr;Player* master=nullptr;Context ctx;
    bool movable=true,stay=false,prepared=true,nativeCanCast=true,castSuccess=true,chargeMoves=true,stopWorks=true,attackSuccess=true;
    bool rangeAvailable=true;float rangeMaximum=10,rangeMinimum=0;
    int canCastCalls=0,casts=0,rangeCalls=0,stops=0,attacks=0,initCalls=0;
    Unit* castTarget=nullptr;Unit* attackedTarget=nullptr;Player* attackRequester=nullptr;std::string castName;
    Player* GetBot()const{return bot;}bool CanMove()const{return movable;}int GetState()const{return 0;}
    bool HasStrategy(char const*,int)const{return stay;}Context* GetAiObjectContext(){return &ctx;}
    bool GetSpellRange(std::string const&,float* maximum,float* minimum=nullptr,Unit* =nullptr){++rangeCalls;*maximum=rangeMaximum;if(minimum)*minimum=rangeMinimum;return rangeAvailable;}
    bool CanCastSpell(std::string const&,Unit*,int){++canCastCalls;return nativeCanCast;}
    bool CanCastSpell(uint32,Unit*,int,bool,void*,bool,bool,bool,SpellCastResult* result){*result=nativeCanCast?SPELL_CAST_OK:SPELL_FAILED_NOT_READY;return nativeCanCast;}
    bool movingAtCast=false;
    bool CastSpell(std::string const& name,Unit* target){++casts;castName=name;castTarget=target;movingAtCast=bot->IsMoving();if(castSuccess&&instantProc&&procCharges>0)--procCharges;if(castSuccess&&chargeMoves&&bot->cls!=CLASS_PALADIN){++bot->spline.id;bot->spline.finalized=false;}return castSuccess;}
    void StopMoving(){++stops;if(stopWorks){bot->moving=false;bot->spline.finalized=true;}}
    bool SkillIssuedThisTick()const{return false;}
};
struct PullStrategy {
    enum class OpeningMode {Automatic,Ranged,Push};OpeningMode openingMode=OpeningMode::Push;
    PlayerbotAI* ai=nullptr;Unit* target=nullptr;bool pending=true,authorized=true,failure=false,manual=true,closeBoss=false;
    bool playerPullback=false,returning=false,accepted=true;
    int records=0,requests=0,starts=0,ends=0,reports=0,preCalls=0;uint32 manualSpline=0;
    std::string spell="judgement",pre="seal of righteousness";
    static PullStrategy* Get(PlayerbotAI* a){return a->pull;}
    OpeningMode GetOpeningMode()const{return openingMode;}Unit* GetTarget()const{return target;}
    bool IsPullPendingToStart()const{return pending;}bool HasPendingManualPull()const{return pending&&manual;}
    bool HasPendingPlayerOpening()const{return HasPendingManualPull()&&openingMode!=OpeningMode::Automatic;}
    bool IsPlayerPushTarget(Unit* u)const{return authorized&&manual&&openingMode==OpeningMode::Push&&target==u;}
    bool IsCloseBossPull(Unit* =nullptr)const{return closeBoss;}float GetRange()const{return 30;}
    char const* GetManualPullFailure()const{return failure?"invalid":nullptr;}
    std::string GetSpellName()const{return spell;}bool RefreshManualPullOpener();
    bool UsesMeleeFallback(Unit* target)const;
    std::string GetPreActionName(){++preCalls;return UsesMeleeFallback(target)?"":pre;}
    void RecordPlayerPullbackPath(){++records;}void SetManualPullMovement(uint32 id){manualSpline=id;}
    bool IsManualPullMoving()const{return manualSpline&&manualSpline==ai->bot->spline.id&&!ai->bot->spline.finalized;}
    void ReportStatus(char const*){}void ReportManualPullSpellFailure(std::string const&,Unit*,SpellCastResult,int,char const* =nullptr){++reports;}
    void RequestPull(Unit* u){++requests;target=u;}void OnPullStarted(){++starts;pending=false;returning=playerPullback;}
    bool CanDoPullAction(Unit*)const{return true;}
};
struct Facade {
    int lookups=0;SpellEntry const* LookupSpellInfo(uint32){++lookups;return &entry;}
    Unit* GetChaseTarget(Player* bot){return bot->motion.target;}
    bool isMoving(Player* bot){return bot->IsMoving();}void SetFacingTo(Player*,Unit*){}
} sServerFacade;
struct Logger {template<class... T>void outError(char const*,T...) {}} sLog;
namespace WorldTimer {uint32 getMSTime(){return 1000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
bool combatPickup=false;bool IsTankCombatPickup(PlayerbotAI*){return combatPickup;}
bool ExecuteTankCombatPickup(PlayerbotAI*,Unit*,Player* =nullptr){return false;}
namespace encountertactics {bool IgnoresThreat(Unit*){return false;}}
namespace ai::dpsfsm {
    struct BotMem {uint32 prepDriver=1,prepTarget=2,prepRearmAt=0,prepRearmCount=0,prepStage=0;} memory;
    constexpr uint32 PrepRearmMs=1000;
    bool prepActive=true,prepareReady=false,routeGate=true;int prepareCalls=0;std::string decision;
    BotMem* Mem(uint32){return &memory;}
    bool CanExecutePreparedPull(PlayerbotAI* ai,Unit*){return ai->prepared;}
    bool CanStartDamageArea(Player*,SpellEntry const*,Unit*){return true;}
    template<class... T>bool TraceAdmissionDecision(PlayerbotAI*,Unit*,char const* reason,bool value,T...){decision=reason;return value;}
    bool FsmAdmissionEligible(Player*,BotMem*){return true;}bool PartyInCombat(Player*){return false;}
    bool CombatPrepActive(Player*,BotMem*,uint32){return prepActive;}
    bool PrepareForPull(PlayerbotAI*,Unit*,uint32){++prepareCalls;return prepareReady;}
    bool RouteAdmissionGate(Player*,BotMem*){return routeGate;}
    // INSERT_WAITING
}
namespace ai::partypos {
    constexpr float IDLE_MOB_MARGIN=3;int searches=0;bool candidate=true;float lastMinimum=0,lastMaximum=0;
    bool FindNearbyCastPosition(Player*,Unit*,float minimum,float maximum,float& x,float& y,float& z,char const**){++searches;lastMinimum=minimum;lastMaximum=maximum;x=y=z=0;return candidate;}
}
namespace partypos=ai::partypos;
struct ReachPullAction {
    PlayerbotAI* ai;Player* bot;int moves=0;bool pathAllowed=true;explicit ReachPullAction(PlayerbotAI* a):ai(a),bot(a->bot){}
    bool isUseful();bool Execute(Event&);
    bool MoveTo(uint32,float,float,float){++moves;if(!pathAllowed)return false;bot->motion.type=POINT_MOTION_TYPE;bot->motion.target=nullptr;bot->spline.finalized=false;++bot->spline.id;return true;}
};
struct AttackAction {
    PlayerbotAI* ai;AttackAction(PlayerbotAI* a,char const*):ai(a){}
    bool AttackOrdered(Player* requester,Unit* target){++ai->attacks;ai->attackRequester=requester;ai->attackedTarget=target;return ai->attackSuccess&&!ai::dpsfsm::WaitingForPreparation(ai,target);}
};
struct PullEndAction {PlayerbotAI* ai;explicit PullEndAction(PlayerbotAI* a):ai(a){}bool Execute(Event&){++ai->pull->ends;ai->pull->pending=false;ai->pull->target=nullptr;ai->pull->playerPullback=ai->pull->accepted=false;return true;}};
struct PullAction {
    PlayerbotAI* ai;Player* bot;Context* context;explicit PullAction(PlayerbotAI* a):ai(a),bot(a->bot),context(&a->ctx){}
    Player* GetMaster(){return ai->master;}void InitPullAction(){++ai->initCalls;}bool Execute(Event&);
};
#define AI_VALUE(T,N) ai->ctx.positions
// INSERT_MAX_DISTANCE
// INSERT_MELEE_FALLBACK
// INSERT_NEEDS_POSITION
// INSERT_REFRESH
// INSERT_REACH_USEFUL
// INSERT_REACH_EXECUTE
// INSERT_EXPLICIT_EXECUTE
std::string PumpAction(PlayerbotAI* ai,PullStrategy* opening){
    // INSERT_PUMP
    return action;
}
Player bot,requester,master;Unit target,other;PlayerbotAI controller;PullStrategy pull;Event event;
int checks=0,failures=0;
void check(bool value,char const* name){++checks;if(!value){++failures;std::cout<<"FAIL "<<name<<'\n';}}
void reset(int cls=CLASS_PALADIN){
    bot=Player{};bot.movespline=&bot.spline;bot.motion.bot=&bot;bot.cls=cls;target=Unit{};other=Unit{};other.guid=3;
    controller=PlayerbotAI{};controller.bot=&bot;controller.master=&master;bot.ai=&controller;
    pull=PullStrategy{};pull.ai=&controller;pull.target=&target;controller.pull=&pull;
    pull.spell=cls==CLASS_WARRIOR?"charge":cls==CLASS_DRUID?"feral charge":"judgement";
    event=Event{};event.owner=&requester;worldMap.driver=&bot;sServerFacade.lookups=0;partypos::searches=0;partypos::candidate=true;
    ai::dpsfsm::memory={};ai::dpsfsm::prepActive=true;ai::dpsfsm::prepareReady=false;ai::dpsfsm::prepareCalls=0;combatPickup=false;entry={};procProbes=0;procCharges=0;instantProc=false;
}
int main(){
    reset();PullAction action(&controller);ReachPullAction reach(&controller);
    check(NeedsPullPosition(&controller,&pull,&target),"paladin in judgement range still approaches melee");
    check(action.Execute(event)&&bot.motion.chases==1&&controller.casts==0&&controller.attacks==0,"paladin walks through judgement range without casting");
    check(bot.motion.gap==0&&bot.motion.angle==0,"push chase uses native zero gap and angle");
    check(!bot.motion.chase.IsCombat(),"pending opening uses noncombat chase before a native victim exists");
    check(pull.pending&&!pull.starts&&!pull.ends&&pull.manualSpline==bot.spline.id,"walking retains pending command and owned spline");
    check(action.Execute(event)&&bot.motion.chases==1&&controller.casts==0,"moving push reuses native chase");
    target.distance=3;
    check(action.Execute(event)&&controller.stops==1&&controller.attacks==1&&controller.attackedTarget==&target,"target moving into melee stops approach and attacks exact target");
    check(pull.starts==1&&pull.ends==1&&!pull.pending,"successful melee attack starts and completes push once");
    check(controller.attackRequester==&requester,"explicit requester reaches ordered attack");
    reset();target.distance=10;target.nativeMeleeReach=12;target.combatReach=10;
    check(!NeedsPullPosition(&controller,&pull,&target)&&action.Execute(event)&&controller.attacks==1&&!bot.motion.chases,"large target uses native melee reach beyond fixed distance");
    reset();target.distance=4;target.nativeMeleeReach=3;
    check(NeedsPullPosition(&controller,&pull,&target)&&action.Execute(event)&&bot.motion.chases==1&&!controller.attacks,"native melee failure still approaches inside five yards");
    reset();target.distance=3;target.los=false;
    check(NeedsPullPosition(&controller,&pull,&target)&&action.Execute(event)&&!controller.attacks&&bot.motion.chases==1,"melee distance with blocked LOS still approaches");
    check(!partypos::searches&&bot.motion.gap==0,"push LOS recovery uses native chase without ranged cast-point search");
    reset();controller.rangeAvailable=false;
    check(NeedsPullPosition(&controller,&pull,&target)&&reach.Execute(event)&&controller.rangeCalls==0,"push movement never requires opening spell range");
    for(int cls:{CLASS_WARRIOR,CLASS_DRUID}){
        reset(cls);target.distance=20;
        check(action.Execute(event)&&controller.canCastCalls==1&&controller.casts==1&&!bot.motion.chases,"native admitted warrior or bear charge shortens approach");
        check(pull.pending&&!pull.starts&&!pull.ends&&pull.target==&target&&pull.manualSpline==bot.spline.id,"charge success keeps the exact push pending");
        check(controller.castTarget==&target&&controller.castName==pull.spell,"charge retains native opener and requested target");
        check(action.Execute(event)&&controller.casts==1&&!bot.motion.chases,"active charge spline is retained without recast or chase");
        target.distance=3;bot.motion.allowed=false;
        check(!action.Execute(event)&&!controller.stops&&!controller.attacks&&pull.pending&&!pull.ends,"charge reaching melee keeps native effect movement until released");
        bot.motion.allowed=true;
        check(action.Execute(event)&&controller.casts==1&&controller.attacks==1&&pull.starts==1&&pull.ends==1,"charge completes only after melee ordered attack");
        for(char const* reason:{"cooldown","too close","wrong form","resource or GCD"}){
            reset(cls);target.distance=std::string(reason)=="too close"?6:20;controller.nativeCanCast=false;bot.cooldown=30000;
            check(action.Execute(event)&&controller.canCastCalls==1&&!controller.casts&&bot.motion.chases==1&&bot.motion.gap==0,"native denied charge falls back to walking without blocking push");
            check(pull.pending&&!pull.starts&&!pull.ends&&!pull.reports,"unavailable charge neither ends push nor reports cooldown wait");
        }
        reset(cls);target.distance=20;controller.castSuccess=false;
        check(action.Execute(event)&&controller.casts==1&&bot.motion.chases==1&&pull.pending,"failed native charge execution falls back to walking");
        reset(cls);target.distance=3;
        check(action.Execute(event)&&!controller.canCastCalls&&!controller.casts&&controller.attacks==1,"already melee warrior or bear never retries charge");
    }
    reset();target.distance=3;controller.attackSuccess=false;
    check(!action.Execute(event)&&controller.attacks==1&&pull.pending&&!pull.requests&&!pull.starts&&!pull.ends,"failed melee attack does not start or end the push");
    controller.attackSuccess=true;event.owner=nullptr;
    check(action.Execute(event)&&controller.attackedTarget==&target&&controller.attackRequester==&master&&pull.starts==1,"failed attack retries same target with master fallback");
    reset();target.distance=3;bot.moving=true;controller.stopWorks=false;
    check(!action.Execute(event)&&!controller.attacks&&pull.pending&&!pull.ends,"uncompleted movement stop preserves push without attack");
    reset();bot.motion.allowed=false;
    check(!action.Execute(event)&&!controller.casts&&!bot.motion.chases&&pull.pending,"other movement owner prevents charge and chase");
    reset();bot.motion.path=false;
    check(!action.Execute(event)&&bot.motion.chases==1&&pull.pending&&!pull.ends,"native path failure preserves pending push");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;pull.spell="avenger's shield";controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=29;
    check(reach.Execute(event)&&bot.motion.chases==1&&bot.motion.gap==26,"ranged shield retains native shortened spell range");
    target.distance=28;check(!NeedsPullPosition(&controller,&pull,&target),"ranged exact shortened maximum holds position");
    target.distance=4;target.nativeMeleeReach=3;
    check(pull.UsesMeleeFallback(&target)&&NeedsPullPosition(&controller,&pull,&target),"inside ranged minimum uses native melee reach");
    check(reach.Execute(event)&&bot.motion.chases==2&&bot.motion.gap==0&&!partypos::searches&&!reach.moves,
        "minimum range updates running ranged chase to zero gap without cast point or retreat");
    check(reach.Execute(event)&&bot.motion.chases==2,"same fallback chase is reused without another spline");
    target.distance=3;bot.moving=true;
    check(!NeedsPullPosition(&controller,&pull,&target)&&action.Execute(event)&&controller.attacks==1&&!controller.casts,
        "minimum range attacks accepted target only after native melee reach");
    check(pull.starts==1&&pull.requests==1&&!pull.ends&&!pull.pending&&pull.target==&target
        &&pull.openingMode==PullStrategy::OpeningMode::Ranged&&controller.ctx.positions["pull"].sets==1,
        "melee fallback starts ranged lifecycle without immediate push cleanup");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=3;controller.attackSuccess=false;pull.playerPullback=true;
    check(!action.Execute(event)&&controller.attacks==1&&pull.pending&&!pull.requests&&!pull.starts&&!pull.ends
        &&pull.playerPullback&&pull.accepted&&pull.target==&target&&!pull.returning,
        "failed fallback attack retains pending target without acknowledging start");
    controller.attackSuccess=true;
    check(action.Execute(event)&&controller.attacks==2&&pull.starts==1&&!pull.ends&&pull.target==&target
        &&pull.playerPullback&&pull.accepted&&pull.returning,
        "fallback attack retries accepted target without losing return lifecycle");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=4;target.nativeMeleeReach=3;target.los=false;
    check(reach.Execute(event)&&bot.motion.gap==0&&!partypos::searches&&!controller.attacks,
        "too close blocked LOS follows melee chase without ranged search");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=4;target.nativeMeleeReach=3;bot.motion.type=POINT_MOTION_TYPE;bot.spline.finalized=false;pull.manualSpline=bot.spline.id;
    check(reach.Execute(event)&&bot.motion.chases==1&&bot.motion.gap==0&&!partypos::searches,
        "fallback replaces an old ranged cast point instead of retaining its spline");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=3;bot.motion.allowed=false;
    check(!action.Execute(event)&&!controller.attacks&&pull.pending&&!pull.starts,"fallback keeps movement ownership gate before melee attack");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=0;target.distance=3;
    check(!pull.UsesMeleeFallback(&target)&&action.Execute(event)&&controller.casts==1&&!controller.attacks,"zero minimum keeps normal ranged opening at melee distance");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;controller.rangeMaximum=30;controller.rangeMinimum=5;target.distance=5;
    check(!pull.UsesMeleeFallback(&target)&&!pull.UsesMeleeFallback(&other),"exact minimum and different target do not enter fallback");
    reset();target.distance=20;bot.motion.type=CHASE_MOTION_TYPE;bot.motion.target=&target;bot.motion.chase.combat=true;bot.spline.finalized=false;pull.manualSpline=bot.spline.id;
    check(reach.Execute(event)&&bot.motion.chases==1&&!bot.motion.chase.IsCombat(),
        "running owned combat chase is replaced before the movement early return");
    check(reach.Execute(event)&&bot.motion.chases==1,
        "replacement noncombat chase is retained on the next opening tick");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;
    check(action.Execute(event)&&controller.casts==1&&!controller.attacks&&pull.starts==1&&!pull.ends&&controller.ctx.positions["pull"].sets==1,"ranged opener still casts at spell range and reserves return position");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;
    uint32 const instantSpline=bot.spline.id;
    check(action.Execute(event)&&controller.casts==1&&controller.movingAtCast&&!controller.stops&&bot.IsMoving()&&bot.spline.id==instantSpline,
        "ranged primary instant casts while retaining current movement");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;
    entry.castTime=1500;instantProc=true;procCharges=1;
    check(action.Execute(event)&&controller.casts==1&&controller.movingAtCast&&!controller.stops&&bot.IsMoving()
        &&procProbes==1&&procCharges==0,"ranged primary effective proc instant does not stop or consume proc during probe");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;
    entry.castTime=1500;instantProc=true;procCharges=1;controller.castSuccess=false;
    check(!action.Execute(event)&&!controller.stops&&bot.IsMoving()&&procProbes==1&&procCharges==1,
        "failed ranged primary proc instant keeps movement and unconsumed proc");
    for(bool channel:{false,true}){
        reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;
        entry.castTime=channel?0:1500;entry.channel=channel;
        check(action.Execute(event)&&controller.casts==1&&!controller.movingAtCast&&controller.stops==1&&!bot.IsMoving(),
            "ranged primary cast time and channel stop before casting");
        reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;
        entry.castTime=channel?0:1500;entry.channel=channel;controller.stopWorks=false;
        check(!action.Execute(event)&&controller.stops==1&&!controller.casts&&pull.pending&&!pull.starts,
            "ranged primary cast time cannot cast until movement actually stops");
    }
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.distance=7;bot.moving=true;bot.spline.finalized=false;controller.castSuccess=false;
    check(!action.Execute(event)&&controller.casts==1&&!controller.stops&&bot.IsMoving()&&pull.pending&&!pull.starts,
        "failed ranged primary instant preserves movement and pending order");
    reset();pull.openingMode=PullStrategy::OpeningMode::Ranged;target.los=false;
    ReachPullAction losReach(&controller);
    check(losReach.Execute(event)&&partypos::searches==1&&losReach.moves==1,"ranged LOS still uses nearby cast position");
    reset();bot.cooldown=30000;
    check(pull.RefreshManualPullOpener()&&!bot.cooldownChecks&&!sServerFacade.lookups&&!pull.reports,"push refresh skips spell cooldown diagnostics");
    pull.openingMode=PullStrategy::OpeningMode::Ranged;
    check(pull.RefreshManualPullOpener()&&bot.cooldownChecks==1&&pull.reports==1,"ranged refresh keeps native cooldown feedback");
    reset();pull.failure=true;
    check(!action.Execute(event)&&!controller.attacks&&!bot.motion.chases,"invalid manual order still fails before movement");
    reset();check(!ai::dpsfsm::WaitingForPreparation(&controller,&target)&&!ai::dpsfsm::prepareCalls,"same pending push bypasses preparation wait");
    check(ai::dpsfsm::WaitingForPreparation(&controller,&other),"different target retains preparation wait");
    pull.openingMode=PullStrategy::OpeningMode::Ranged;
    check(ai::dpsfsm::WaitingForPreparation(&controller,&target),"ordinary ranged order retains preparation wait");
    controller.rangeMinimum=5;target.distance=3;
    check(!ai::dpsfsm::WaitingForPreparation(&controller,&target),"same pending melee fallback bypasses ranged preparation wait");
    check(ai::dpsfsm::WaitingForPreparation(&controller,&other),"fallback does not bypass preparation for another target");
    pull.openingMode=PullStrategy::OpeningMode::Push;pull.pending=false;
    check(ai::dpsfsm::WaitingForPreparation(&controller,&target),"finished push cannot bypass preparation wait");
    pull.pending=true;pull.authorized=false;
    check(ai::dpsfsm::WaitingForPreparation(&controller,&target),"cancelled authorization cannot bypass preparation wait");
    reset();check(PumpAction(&controller,&pull)=="pull action"&&!pull.preCalls&&!controller.ctx.lookups,"push pump calls pull action without seal stance or form prerequisite");
    pull.openingMode=PullStrategy::OpeningMode::Ranged;
    check(PumpAction(&controller,&pull)==pull.pre&&pull.preCalls==1&&controller.ctx.lookups==1,"ranged pump retains useful preaction");
    controller.rangeMinimum=5;target.distance=3;
    check(PumpAction(&controller,&pull)=="pull action"&&controller.ctx.lookups==1,"melee fallback pump skips ranged skill prerequisite");
    target.distance=7;
    controller.ctx.prerequisite.useful=false;
    check(PumpAction(&controller,&pull)=="pull action","ranged pump advances when preaction no longer useful");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; explicit native reach/cast/movement/attack stubs\n";
    return failures?1:0;
}
