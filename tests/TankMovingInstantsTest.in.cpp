#include <algorithm>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t;
enum {CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_DRUID=11,POWER_MANA=0,
      MAX_EFFECT_INDEX=3,CURRENT_MELEE_SPELL=0,TRIGGERED_NONE=0,
      UNIT_STAT_CHASE=1,UNIT_STAT_FOLLOW=2,UNIT_STAT_CHASE_MOVE=4,UNIT_STAT_FOLLOW_MOVE=8,
      UNIT_STAND_STATE_STAND=0};
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS,
      SPELL_FAILED_IMMUNE,SPELL_FAILED_SPELL_UNAVAILABLE,SPELL_FAILED_DONT_REPORT,
      SPELL_FAILED_TARGET_FRIENDLY,SPELL_FAILED_TARGET_ENEMY,SPELL_FAILED_NO_POWER,
      SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_MOVING};
struct Player; struct PlayerbotAI;struct Spell;
struct SpellEntry {
    uint32 Id=0; int castTime=0; bool channel=false,positive=false,nextSwing=false;
    uint32 EffectRadiusIndex[3]{}; int manaCost=0;
};
struct SpellRadiusEntry {float radius=8;};
std::map<uint32,SpellEntry> spells;
std::map<std::string,uint32> ids;
struct Spline {uint32 id=77; bool finalized=false;std::vector<int> path{1,7,3,9};
    bool Finalized()const{return finalized;}uint32 GetId()const{return id;}};
struct MotionMaster {Spline* spline=nullptr;unsigned clears=0,chases=0,stops=0;
    void Clear(bool){++clears;spline->finalized=true;}
};
struct Unit {
    uint32 guid=2; bool alive=true,world=true,combat=true,los=true,allowed=true,sameMap=true;float distance=3;
    Unit* victim=nullptr;
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInCombat()const{return combat;}bool IsInMap(Unit*)const{return sameMap;}
    uint32 GetObjectGuid()const{return guid;}uint32 GetGUIDLow()const{return guid;}
    Unit* GetVictim()const{return victim;}char const* GetName()const{return "fixture";}
    float GetHealthPercent()const{return 100;}
};
struct Player:Unit {
    int cls=CLASS_WARRIOR;bool tank=true,casting=false,teleported=false;float hp=100;
    PlayerbotAI* controller=nullptr;Spline spline;Spline* movespline=&spline;MotionMaster motion;
    std::vector<Unit*> attackers;
    Player(){guid=1;motion.spline=&spline;}
    int getClass()const{return cls;}PlayerbotAI* GetPlayerbotAI()const{return controller;}
    bool HasSpell(uint32 id)const{return spells.count(id);}
    bool HasGCD(SpellEntry const*)const;
    MotionMaster* GetMotionMaster(){return &motion;}
    bool IsMoving()const{return !spline.finalized;}
    bool IsBeingTeleported()const{return teleported;}
    bool IsNonMeleeSpellCasted(bool,bool=false,bool=false)const{return casting;}
    void clearUnitState(int){}bool IsStandState()const{return true;}void SetStandState(int){}
    bool IsFalling()const{return false;}bool CanReachWithMeleeAttack(Unit* u)const{return u&&u->distance<=5;}
    bool IsWithinLOSInMap(Unit* u,bool=true)const{return u&&u->los;}
    float GetPositionX()const{return 0;}float GetPositionY()const{return 0;}float GetPositionZ()const{return 0;}
    float GetDistance(Unit* u)const{return u->distance;}
    float GetHealthPercent()const{return hp;}int GetHealth()const{return int(hp);}
    int GetMaxHealth()const{return 100;}int GetPower(int)const{return 100;}int GetMaxPower(int)const{return 100;}
    std::vector<Unit*> const& getAttackers()const{return attackers;}
    void* GetCurrentSpell(int)const{return nullptr;}
};
namespace env {
    bool ready=true,gcd=false,area=true,admission=true,burst=true,movable=true,buffsUp=true,instantProc=false,manualActive=true;
    SpellCastResult native=SPELL_CAST_OK,preflight=SPELL_CAST_OK;
    unsigned attempts=0,canCast=0,selfCasts=0,faces=0,records=0,survival=0,focus=0,charges=0,probes=0;
    int procCharges=0;
    unsigned detect=0,routeCalls=0,routeLaunches=0;std::vector<std::string> events;
    uint32 lastId=0;Unit* lastTarget=nullptr;bool survivalWins=false;
}
bool Player::HasGCD(SpellEntry const*)const{return env::gcd;}
struct Spell {Spell(Player*,SpellEntry const*,bool){++env::probes;}};
struct PlayerbotAI {
    Player* bot=nullptr;bool issued=false,primarySkill=false;uint32 pendingTarget=900;unsigned stops=0,actions=0,delayResets=0,ordinaryTicks=0;
    Player* GetBot()const{return bot;}bool SkillIssuedThisTick()const{return issued;}
    bool CanMove()const{return env::movable;}
    static bool IsTank(Player* p){return p&&p->tank;}
    static bool PullAdmissionTraceEnabled(){return false;}
    static void RecordSpellCast(uint32,uint32){++env::records;}
    bool CanCastSpell(uint32 id,Unit* target,int,bool,void*,bool,bool,bool,SpellCastResult* r){
        ++env::canCast;
        *r=!target&&!spells.at(id).positive?SPELL_FAILED_BAD_TARGETS:
            target&&!target->los?SPELL_FAILED_LINE_OF_SIGHT:env::preflight;
        return *r==SPELL_CAST_OK;}
    bool CastSpell(uint32 id,Unit* target){
        ++env::selfCasts;env::lastId=id;env::lastTarget=target;
        if(env::native!=SPELL_CAST_OK)return false;
        issued=true;if(env::instantProc&&env::procCharges>0)--env::procCharges;return true;}
    void StopMoving(){++stops;bot->spline.finalized=true;}
    bool IsJumping()const{return false;}
    template<class Event>bool DoSpecificAction(std::string const&,Event&,bool){++actions;if(primarySkill)issued=true;return true;}
    void ResetAIInternalUpdateDelay(){++delayResets;}
    void RunOuterMovementWindow();
};
struct Facade {SpellEntry const* LookupSpellInfo(uint32 id){auto i=spells.find(id);return i==spells.end()?nullptr:&i->second;}}sServerFacade;
struct TemplateStore {template<class T>T const* LookupEntry(uint32 id){return sServerFacade.LookupSpellInfo(id);}}sSpellTemplate;
struct RadiusStore {SpellRadiusEntry entry;SpellRadiusEntry const* LookupEntry(uint32 id){return id?&entry:nullptr;}}sSpellRadiusStore;
float GetSpellRadius(SpellRadiusEntry const* e){return e->radius;}
int GetSpellCastTime(SpellEntry const* e,Player*,Spell* probe=nullptr){
    return probe&&env::instantProc&&env::procCharges>0?0:e->castTime;
}
bool IsChanneledSpell(SpellEntry const* e){return e->channel;}
bool IsPositiveSpell(uint32 id){return spells.at(id).positive;}
bool IsNextMeleeSwingSpell(SpellEntry const* e){return e->nextSwing;}
struct Logger {template<class... T>void outError(T...){}}sLog;
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
namespace WorldTimer {uint32 getMSTime(){return 10000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
// Unrelated Jan'alai tracing stays inactive in this generic tank fixture.
namespace ai::janalai {bool ActiveInstance(Player*){return false;}}
namespace ai::dpsfsm::policy {constexpr uint32 kSeedLearnedSpell=27243;}
namespace ai::targetadmission {bool IsManualOpening(Player*,Player*,SpellEntry const*,Unit*){return false;}}
namespace ai::interrupts {bool AllowsSpellUse(PlayerbotAI*,uint32,Unit*){return env::admission;}}
namespace ai::nalorakk {bool AllowsPainSuppression(Player*,Unit*){return true;}}
namespace ai::spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit*){return env::admission;}}
namespace ai::bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*){return env::burst;}}
namespace kaelthas {bool MovingForCast(Player* p){return p->IsMoving();}}
struct PossibleAttackTargetsValue {static bool AllowsDamageTarget(Unit* u,Player*){return u->allowed;}};
namespace bottrace {
SpellCastResult Cast(Player* p,char const*,Unit* target,uint32 id,uint32){
    ++env::attempts;env::lastId=id;env::lastTarget=target;
    env::events.push_back("instant");
    SpellCastResult result=target&&!target->los?SPELL_FAILED_LINE_OF_SIGHT:env::native;
    if(result==SPELL_CAST_OK){p->controller->issued=true;if(env::instantProc&&env::procCharges>0)--env::procCharges;}
    return result;
}}
namespace ai::dpsfsm {
enum class TankKind {None,WarriorProt,PaladinProt,Bear};
enum class TickResult {Decline,Acted,Hold};
enum class State {Idle,Maintain};
enum class Spec {Unknown,Protection,Feral};
struct BotMem {
    bool insideFsm=false,tankMovingInstants=false,castThisTick=false,holdThisTick=false,openingHoldThisTick=false;State state=State::Idle;
    uint32 castCount=0,lastCastId=0,curatorBurstLogAt=0,tankThreatSequence=0,palHammerId=0,tickCount=0;
    Spec spec=Spec::Unknown;time_t specCheckedAt=0;
    time_t lastConsLog=0;std::map<uint32,time_t> failUntil,lastOk;
} memory;
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;bool casting=false,aoeLayer=false;
    int rage=100,engaged10=0,engaged30=0;float power=100,selfHp=100,targetHp=100,dist=3;void* damageSpellFailures=nullptr;};
BotMem* Mem(uint32){return &memory;}
bool IsForbiddenRankOneHeal(uint32){return false;}
bool CanStartDamageArea(Player*,SpellEntry const*,Unit*){return env::area;}
bool EncounterBurstHeld(BotMem*,Snapshot&,char const*){return false;}
bool MageAreaSafe(PlayerbotAI*,Player*,uint32,float,float,float,bool=true){return env::area;}
void FaceForCombat(Player*,Unit*){++env::faces;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool=true){auto i=ids.find(name);return i==ids.end()?0:i->second;}
uint32 SpellIdAtRank(PlayerbotAI* ai,BotMem* m,char const* name,uint32,bool){return SpellId(ai,ai->bot,m,name);}
bool NoGcd(char const*){return false;}bool Ready(Player*,uint32 id){return id&&env::ready&&!env::gcd;}
double TP(BotMem*,char const*,double value){return value;}
int SpellCost(PlayerbotAI*,BotMem*,char const*){return 0;}
int AoeCount10(Snapshot& s,BotMem*){return s.engaged10;}int AoeCount30(Snapshot& s,BotMem*){return s.engaged30;}
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const*,Unit*){return 0;}
int AuraStacks(PlayerbotAI*,Player*,BotMem*,char const*,Unit*){return 0;}
// INSERT_MOVING_GATE
// INSERT_FSM_CAST
void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}
// INSERT_CAST_CHECKED
// INSERT_TRY_CAST
// INSERT_TRY_SELF
// INSERT_CAST_FIRST
// INSERT_SWING
// INSERT_SELF_CENTERED
bool PalAssignBlessing(PlayerbotAI*,BotMem*,Snapshot&){return false;}
bool PalConsecrationWorth(PlayerbotAI*,Player*,Unit* u,float radius){return u&&u->combat&&u->distance<=radius;}
bool CastSelfCenteredId(PlayerbotAI* ai,BotMem* m,Snapshot& s,uint32,char const* name){return CastSelfCentered(ai,m,s,name);}
char const* PalProtSeal(PlayerbotAI*,BotMem*,Snapshot&){return "seal of righteousness";}
bool PalBuffUp(PlayerbotAI*,Player*,BotMem*,char const*);
// INSERT_PAL_KEEP_BUFF
bool PalProtJudgementUp(Unit*,bool){return false;}
bool PalBuffUp(PlayerbotAI*,Player*,BotMem*,char const*){return env::buffsUp;}
bool RetIsUndeadOrDemon(Unit*){return false;}
bool AffordSpell(PlayerbotAI*,BotMem*,Snapshot&,char const*){return true;}
// INSERT_PAL_MAINTAIN
void TankFocusTarget(PlayerbotAI*,BotMem*,Snapshot& s,Unit* target){++env::focus;s.target=target;s.bot->victim=target;}
// INSERT_TANK_MAINTAIN
Spec DetectSpec(PlayerbotAI* ai){++env::detect;return ai->bot->cls==CLASS_DRUID?Spec::Feral:Spec::Protection;}
TankKind TankKindOf(PlayerbotAI* ai,BotMem* m){
    if(!ai->bot->tank||m->spec==Spec::Unknown)return TankKind::None;
    return ai->bot->cls==CLASS_WARRIOR?TankKind::WarriorProt:ai->bot->cls==CLASS_PALADIN?TankKind::PaladinProt:TankKind::Bear;
}
bool TickSurvivalInstants(PlayerbotAI* ai,BotMem*,Player*){
    ++env::survival;if(env::survivalWins)ai->issued=true;return env::survivalWins;}
void BuildSnapshot(PlayerbotAI* ai,BotMem*,Snapshot& s){
    s.bot=ai->bot;s.target=ai->bot->victim;s.casting=ai->bot->casting;s.selfHp=ai->bot->hp;
    for(Unit* u:ai->bot->attackers)if(u&&u->combat){++s.engaged30;if(u->distance<=10)++s.engaged10;}
}
int CountHostilesNear(PlayerbotAI*,Player* bot,float,std::vector<Unit*>* out,bool engaged){
    int count=0;for(Unit* u:bot->attackers)if(u&&u->alive&&u->world&&(!engaged||u->combat)){
        ++count;if(out)out->push_back(u);}
    return count;
}
void ManaLogTick(BotMem*,Player*){}
bool PlayerPullMovement(PlayerbotAI*){return env::manualActive;}
// INSERT_MOVING_INSTANTS
// INSERT_PUBLIC_MOVING
}
namespace dpsfsm=ai::dpsfsm;
using namespace ai::dpsfsm;
namespace ai {bool TickCombatPlayerPullback(PlayerbotAI* a){
    ++env::routeCalls;env::events.push_back("route");
    if(!env::manualActive)return false;
    if(a->bot->spline.finalized){++env::routeLaunches;a->bot->spline.finalized=false;}
    return true;
}}
void PlayerbotAI::RunOuterMovementWindow(){
// INSERT_OUTER_MOVEMENT_WINDOW
    ++ordinaryTicks;
}
bool TickPlayerPullback(PlayerbotAI*){return true;}
namespace partypos {
bool TankWallAssigned(Player*){return false;}bool TacticalSpreadAssigned(Player*){return false;}
bool CastCoverActive(Player*){return false;}
}
namespace aurahazard {bool Active(Player*){return false;}}
namespace ai::pullback {bool Tick(PlayerbotAI*){return true;}}
namespace ai::combatmovement {struct State{uint32 manualPullbackUntil=100;bool combatPushTarget=false;}state;
State& StateOf(Player*){return state;}}
bool TickTankSidestep(BotMem*,Player*){return true;}
struct PullStrategy {
    static PullStrategy* Get(PlayerbotAI*){static PullStrategy pull;return &pull;}
    bool IsPlayerPullback()const{return true;}
};
bool EarlyReturnWindow(PlayerbotAI* ai,BotMem* m,Player* bot,bool playerPullMovement){
// INSERT_EARLY_WINDOW
    return false;
}
bool LateReturnWindow(PlayerbotAI* ai,BotMem* m,Player* bot,bool spreadAssigned){
// INSERT_LATE_WINDOW
    return false;
}
bool OpeningPumpWindow(PlayerbotAI* ai,BotMem* m,Player* bot){
    std::string const action="pull action";struct Event{} event;
// INSERT_PUMP_ACTION
    (void)acted;
// INSERT_PUMP_TAIL
}
bool CombatReturnWindow(PlayerbotAI* ai,BotMem* m,Player* bot){
// INSERT_COMBAT_RETURN_WINDOW
    return false;
}
bool SurvivalPullbackWindow(PlayerbotAI* ai,BotMem* m,Player* bot){
// INSERT_SURVIVAL_PULLBACK_WINDOW
    return false;
}
bool SidestepWindow(PlayerbotAI* ai,BotMem* m,Player* bot){
// INSERT_SIDESTEP_WINDOW
    return false;
}
bool RunWindow(int window,PlayerbotAI* ai,BotMem* m,Player* bot){
    switch(window){
        case 0:return EarlyReturnWindow(ai,m,bot,true);
        case 1:return LateReturnWindow(ai,m,bot,false);
        case 2:return OpeningPumpWindow(ai,m,bot);
        case 3:return CombatReturnWindow(ai,m,bot);
        case 4:return SurvivalPullbackWindow(ai,m,bot);
        default:return SidestepWindow(ai,m,bot);
    }
}
unsigned checks=0,failures=0;
void check(bool value,char const* label){++checks;if(!value){++failures;std::cout<<"FAIL "<<label<<'\n';}}
Player bot;PlayerbotAI controller;Unit target,other,third,pending;Snapshot snap;
void reset(int cls=CLASS_WARRIOR){
    bot=Player{};bot.movespline=&bot.spline;bot.motion.spline=&bot.spline;bot.cls=cls;
    target=Unit{};other=Unit{};other.guid=3;third=Unit{};third.guid=4;
    pending=Unit{};pending.guid=900;pending.combat=false;pending.distance=20;
    bot.victim=&target;bot.attackers={&target};controller=PlayerbotAI{};controller.bot=&bot;bot.controller=&controller;
    memory=BotMem{};snap=Snapshot{};snap.bot=&bot;snap.target=&target;snap.engaged10=snap.engaged30=1;
    env::ready=true;env::gcd=false;env::area=true;env::admission=true;env::burst=true;
    env::movable=env::buffsUp=true;env::instantProc=false;env::procCharges=0;env::probes=0;
    env::detect=env::routeCalls=env::routeLaunches=0;env::events.clear();env::manualActive=true;
    env::native=env::preflight=SPELL_CAST_OK;
    env::attempts=env::canCast=env::selfCasts=env::faces=env::records=env::survival=env::focus=env::charges=0;
    env::lastId=0;env::lastTarget=nullptr;env::survivalWins=false;spells.clear();ids.clear();
}
void learn(char const* name,int castTime=0,bool channel=false,bool positive=false){
    uint32 const id=uint32(ids.size()+100);ids[name]=id;SpellEntry entry;entry.Id=id;entry.castTime=castTime;
    entry.channel=channel;entry.positive=positive;entry.EffectRadiusIndex[0]=1;spells[id]=entry;
}
bool preserved(){return bot.spline.id==77&&!bot.spline.finalized&&bot.spline.path==std::vector<int>({1,7,3,9})
    &&!controller.stops&&!bot.motion.clears&&!bot.motion.chases&&!env::focus&&!env::charges
    &&controller.pendingTarget==900;}
int main(){
    for(int cls:{CLASS_WARRIOR,CLASS_DRUID,CLASS_PALADIN}){
        for(bool known:{false,true}){
            reset(cls);learn(cls==CLASS_WARRIOR?"shield slam":cls==CLASS_DRUID?"mangle (bear)":"judgement");
            if(known)memory.spec=cls==CLASS_DRUID?Spec::Feral:Spec::Protection;
            bot.spline.finalized=true;memory.castThisTick=true;controller.RunOuterMovementWindow();
            check(controller.issued&&memory.castCount==1&&env::events==std::vector<std::string>({"route","instant"})
                &&env::routeLaunches==1&&!controller.ordinaryTicks&&controller.delayResets==1,
                "outer combat return launches route then executes instant before ordinary FSM");
            check(env::detect==unsigned(!known)&&memory.spec!=Spec::Unknown&&(known||memory.specCheckedAt>0),
                "outer first moving tick detects unknown spec while existing spec remains unchanged");
            controller.issued=false;env::events.clear();controller.RunOuterMovementWindow();
            check(env::routeLaunches==1&&env::routeCalls==2&&controller.delayResets==2&&!controller.ordinaryTicks,
                "outer combat return reuses original route on repeated moving ticks");
        }
        reset(cls);bot.spline.finalized=true;memory.castThisTick=true;controller.RunOuterMovementWindow();
        check(!controller.issued&&!memory.castThisTick&&env::routeLaunches==1&&controller.delayResets==1
            &&!controller.ordinaryTicks&&!bot.spline.finalized,
            "outer combat return keeps route and suppresses ordinary FSM when no instant can cast");
    }
    for(int guard:{0,1,2,3,4}){
        reset();learn("shield slam");
        if(guard==0)bot.alive=false;
        if(guard==1)bot.world=false;
        if(guard==2)bot.teleported=true;
        if(guard==3)env::manualActive=false;
        if(guard==4)controller.bot=nullptr;
        check(!dpsfsm::TickTankMovingInstants(&controller)&&!env::attempts,
            "public moving wrapper retains native world life teleport and manual movement admission");
    }
    check(!dpsfsm::TickTankMovingInstants(nullptr),"public moving wrapper rejects absent controller");
    for(int cls:{CLASS_WARRIOR,CLASS_DRUID,CLASS_PALADIN}){
        for(int window:{0,1,2,3,4,5}){
            reset(cls);learn(cls==CLASS_WARRIOR?"shield slam":cls==CLASS_DRUID?"mangle (bear)":"judgement");
            bool const handled=RunWindow(window,&controller,&memory,&bot);
            check(handled&&controller.issued&&env::attempts==1,
                "production opening and both return windows execute moving instant before returning");
            check(preserved()&&bot.victim==&target,"production movement windows preserve exact path and ordered target");
            check(env::survival==1,"all moving windows run survival exactly once before maintenance");
            reset(cls);
            check(RunWindow(window,&controller,&memory,&bot)&&!controller.issued&&!env::attempts&&preserved(),
                "all movement windows hold original path even when no instant can cast");
            if(window!=2)check(memory.holdThisTick,"moving window retains hold when no instant can cast");
        }
        reset(cls);learn(cls==CLASS_WARRIOR?"shield slam":cls==CLASS_DRUID?"mangle (bear)":"judgement");
        controller.primarySkill=true;
        check(OpeningPumpWindow(&controller,&memory,&bot)&&controller.actions==1&&!env::attempts,
            "primary opener success keeps one skill per tick before moving maintenance");
    }
    for(int cls:{CLASS_WARRIOR,CLASS_DRUID,CLASS_PALADIN}){
        reset(cls);learn(cls==CLASS_WARRIOR?"shield slam":cls==CLASS_DRUID?"mangle (bear)":"judgement");
        check(TickTankMovingInstants(&controller,&memory,&bot)&&controller.issued&&memory.castCount==1,
            "moving warrior bear and paladin execute native instant rotation");
        check(env::lastTarget==&target&&env::attempts==1&&memory.tankThreatSequence==1,
            "moving direct instant uses engaged victim and records one threat step");
        check(preserved()&&bot.victim==&target,"rotation instant preserves command spline victim and pending target");
        check(!memory.insideFsm&&!memory.tankMovingInstants,"moving instant restores scoped cast flags");
        reset(cls);learn(cls==CLASS_WARRIOR?"thunder clap":cls==CLASS_DRUID?"swipe (bear)":"consecration");
        bot.attackers={&target,&other,&third};
        check(TickTankMovingInstants(&controller,&memory,&bot)&&controller.issued&&memory.castCount==1,
            "moving warrior bear and paladin retain area threat decisions");
        check(preserved()&&env::lastTarget!=&pending,"area instant preserves pending order and path");
        for(int count:{0,1,3}){
            reset(cls);learn(cls==CLASS_WARRIOR?"shield slam":cls==CLASS_DRUID?"mangle (bear)":"judgement");
            bot.victim=&pending;bot.attackers.clear();
            if(count)bot.attackers.push_back(&target);
            if(count==3){bot.attackers.push_back(&other);bot.attackers.push_back(&third);}
            bool const acted=TickTankMovingInstants(&controller,&memory,&bot);
            check(acted==(count>0),"zero one and many old enemies retain correct moving rotation admission");
            check(!count?!controller.issued&&env::attempts==0:env::lastTarget==&target,
                "fresh pending target is excluded while old engaged enemy is used");
            check(preserved()&&bot.victim==&pending,"moving rotation does not change command target or actual victim");
        }
    }
    reset(CLASS_PALADIN);bot.victim=&pending;bot.attackers.clear();env::buffsUp=false;
    learn("seal of righteousness",0,false,true);
    check(TickTankMovingInstants(&controller,&memory,&bot)&&env::selfCasts==1&&env::lastTarget==&bot,
        "zero old enemies still allow paladin self maintenance instant");
    check(preserved()&&bot.victim==&pending,"self maintenance keeps fresh pending target and command movement");
    for(int invalid:{0,1,2,3,4}){
        reset();learn("shield slam");bot.attackers={&target,&other};
        if(invalid==0)target.alive=false;
        if(invalid==1)target.world=false;
        if(invalid==2)target.combat=false;
        if(invalid==3)target.allowed=false;
        if(invalid==4)target.sameMap=false;
        check(TickTankMovingInstants(&controller,&memory,&bot)&&env::lastTarget==&other&&bot.victim==&target&&preserved(),
            "invalid prior victim falls back to valid engaged attacker without changing actual victim");
    }
    for(bool channel:{false,true}){
        reset();learn("shield slam",channel?0:1500,channel);memory.tankMovingInstants=true;
        check(!CastChecked(&controller,&memory,snap,"shield slam",&target)&&!controller.issued&&!memory.castCount,
            "cast time and channel reject without skill budget or false success");
        check(!env::canCast&&!env::attempts&&!env::faces&&preserved(),"cast time and channel reject before facing clear stop and native cast");
        check(FsmCast(&bot,"direct",&target,ids.at("shield slam"),0)==SPELL_FAILED_MOVING&&!env::attempts,
            "direct native bypass also rejects cast time and channel");
    }
    reset();learn("shield slam",1500);
    check(CastChecked(&controller,&memory,snap,"shield slam",&target)&&controller.stops==1&&bot.motion.clears==1,
        "ordinary non moving scope still permits native cast time with required stop");
    reset();learn("shield slam",1500);env::instantProc=true;env::procCharges=1;memory.tankMovingInstants=true;
    check(TankMovingSpellAllowed(&bot,&spells.at(ids.at("shield slam")))&&env::probes==1&&env::procCharges==1&&!controller.issued,
        "effective instant probe observes proc without consuming it or issuing skill");
    memory.tankMovingInstants=false;
    check(TickTankMovingInstants(&controller,&memory,&bot)&&env::attempts==1&&env::procCharges==0&&preserved(),
        "proc effective instant casts without stopping despite nonzero base cast time");
    check(memory.tankThreatSequence==1,"successful proc instant records actual threat after proc consumption");
    reset();learn("self damage",1500);env::instantProc=true;env::procCharges=1;memory.tankMovingInstants=true;
    check(CastChecked(&controller,&memory,snap,"self damage",nullptr,&bot)&&env::selfCasts==1
        &&memory.tankThreatSequence==1&&env::procCharges==0&&preserved(),
        "self cast proc instant records threat only after native success");
    reset();learn("self damage",1500);env::instantProc=true;env::procCharges=1;memory.tankMovingInstants=true;
    env::native=SPELL_FAILED_NOT_READY;
    check(!CastChecked(&controller,&memory,snap,"self damage",nullptr,&bot)&&!memory.tankThreatSequence
        &&env::procCharges==1&&!controller.issued,"failed self cast proc instant keeps threat and skill budget unchanged");
    reset();learn("shield slam",1500);env::instantProc=true;env::procCharges=1;env::native=SPELL_FAILED_OUT_OF_RANGE;
    check(!TickTankMovingInstants(&controller,&memory,&bot)&&!memory.tankThreatSequence&&env::procCharges==1&&!controller.issued,
        "failed proc instant records no threat and does not consume proc or skill tick");
    reset();learn("cleave");spells.at(ids.at("cleave")).nextSwing=true;memory.tankMovingInstants=true;
    check(FsmCast(&bot,"next swing",&target,ids.at("cleave"),0)==SPELL_CAST_OK&&!memory.tankThreatSequence,
        "queued next swing never records immediate tank threat sequence");
    reset();learn("shield slam",1500,true);env::instantProc=true;env::procCharges=1;memory.tankMovingInstants=true;
    check(!TankMovingSpellAllowed(&bot,&spells.at(ids.at("shield slam")))&&env::procCharges==1&&!memory.tankThreatSequence,
        "instant proc never admits channel while moving");
    reset();learn("shield slam");env::survivalWins=true;
    check(TickTankMovingInstants(&controller,&memory,&bot,false)&&!env::survival&&env::attempts==1,
        "survival handled by caller is not repeated by maintenance fallback");
    for(auto result:{SPELL_FAILED_OUT_OF_RANGE,SPELL_FAILED_LINE_OF_SIGHT,SPELL_FAILED_NOT_READY,SPELL_FAILED_NO_POWER}){
        reset();learn("shield slam");env::preflight=result;
        check(!TickTankMovingInstants(&controller,&memory,&bot)&&!controller.issued&&!memory.castCount&&!env::attempts,
            "native range LOS cooldown and resource rejection stays failure without spending skill tick");
        check(preserved()&&bot.victim==&target,"native admission failure preserves movement and victim");
        reset();learn("shield slam");env::native=result;
        check(!TickTankMovingInstants(&controller,&memory,&bot)&&env::attempts==1&&!controller.issued&&!memory.castCount,
            "native execution rejection stays failure without spending skill tick");
    }
    for(bool gcd:{false,true}){
        reset();learn("shield slam");env::ready=gcd;env::gcd=gcd;
        check(!TickTankMovingInstants(&controller,&memory,&bot)&&!controller.issued&&!env::attempts,
            "unready skill and active GCD remain unavailable during movement");
    }
    reset();learn("shield slam");env::survivalWins=true;
    check(TickTankMovingInstants(&controller,&memory,&bot)&&env::survival==1&&!env::attempts&&controller.issued,
        "survival instant takes priority over ordinary moving maintenance");
    check(preserved()&&!memory.insideFsm&&!memory.tankMovingInstants,"survival early return preserves path and restores flags");
    reset();learn("shield slam");bot.casting=true;
    check(!TickTankMovingInstants(&controller,&memory,&bot)&&!env::attempts&&!memory.insideFsm&&!memory.tankMovingInstants,
        "existing native cast keeps maintenance idle and restores flags");
    reset();learn("shield slam");memory.insideFsm=true;memory.tankMovingInstants=true;
    check(TickTankMovingInstants(&controller,&memory,&bot)&&memory.insideFsm&&memory.tankMovingInstants,
        "nested moving scope restores original true flags");
    for(int guard:{0,2,3,4}){
        reset();learn("shield slam");
        if(guard==0)env::movable=false;
        if(guard==2)bot.spline.finalized=true;
        if(guard==3)controller.issued=true;
        if(guard==4)bot.tank=false;
        check(!TickTankMovingInstants(&controller,&memory,&bot)&&!env::survival&&!env::attempts,
            "moving instant entry retains native movement command role and skill budget guards");
    }
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production moving maintenance and cast gates with explicit native doubles\n";
    return failures?1:0;
}
