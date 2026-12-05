#include <cstdint>
#include <cstdio>
#include <iostream>
#include <vector>
#include "MotionGenerators/MovementOwnership.h"
using uint32=std::uint32_t;
uint32 clockNow=100;
struct WorldTimer { static uint32 getMSTime(){return clockNow;} static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} };
enum {TYPEID_PLAYER=1,TYPEID_UNIT=2,UNIT_STAT_CAN_NOT_MOVE=1,UNIT_STAT_PROPELLED=2};
enum MovementGeneratorType {IDLE_MOTION_TYPE,POINT_MOTION_TYPE,FOLLOW_MOTION_TYPE,CHASE_MOTION_TYPE,
    EFFECT_MOTION_TYPE,FALL_MOTION_TYPE,TAXI_MOTION_TYPE,CONFUSED_MOTION_TYPE,FLEEING_MOTION_TYPE,TIMED_FLEEING_MOTION_TYPE};
struct Spline {bool done=true,falling=false;uint32 id=1;bool Finalized(){return done;}bool IsFalling(){return falling;}uint32 GetId(){return id;}};
struct Generator {MovementGeneratorType type=POINT_MOTION_TYPE;MovementGeneratorType GetMovementGeneratorType(){return type;}};
struct Unit {virtual ~Unit()=default;bool alive=true,inworld=true,casting=false,moving=false,combat=true;uint32 state=0,map=1,instance=1,guid=1,type=TYPEID_PLAYER;
    float x=0,y=0,z=0;Unit* victim=nullptr;Spline spline;Spline* movespline=&spline;int interrupts=0;
    bool IsAlive(){return alive;}bool IsInWorld(){return inworld;}bool IsPlayer(){return type==TYPEID_PLAYER;}
    bool IsInCombat(){return combat;}bool IsInMap(Unit* u){return map==u->map&&instance==u->instance;}
    Unit* GetVictim(){return victim;}uint32 GetTypeId(){return type;}uint32 GetObjectGuid(){return guid;}
    uint32 GetGUIDLow(){return guid;}uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}
    bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}bool hasUnitState(uint32 mask){return state&mask;}
    float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}bool IsMoving(){return moving;}
    void InterruptMoving(bool){++interrupts;moving=false;spline.done=true;}};
struct Group {bool member=true;bool IsMember(uint32){return member;}};
struct Player:Unit {bool teleport=false,tank=true;Group group;bool IsBeingTeleported(){return teleport;}Group* GetGroup(){return &group;}};
struct Logger {int logs=0;char text[512]{};template<class... T>void outError(char const* format,T... args){++logs;std::snprintf(text,sizeof(text),format,args...);}}sLog;
class MotionMaster {
public:
    @SCOPE@
    Unit* m_owner;bool m_botMovementEnabled=false,locked=false;
    MovementOwner m_requestedOwner=MovementOwner::Native;
    MovementOwnership m_movementOwnership;
    Generator generator,*m_ownedGenerator=nullptr;bool hasGenerator=false;
    uint32 m_ownedSpline=0,m_botMap=0,m_botInstance=0;
    std::vector<float> m_botRequest;
    uint32 m_botStuckAt=0,m_botStuckResetAt=0;
    float m_botStuckX=0,m_botStuckY=0,m_botStuckZ=0,gx=10,gy=0,gz=0;
    MovementOwner m_botStuckOwner=MovementOwner::Native;
    explicit MotionMaster(Unit* unit):m_owner(unit){}
    bool empty(){return !hasGenerator;}Generator* top(){return &generator;}
    bool IsBotMovementLocked(){return locked;}MovementGeneratorType GetCurrentMovementGeneratorType(){return generator.type;}
    bool GetDestination(float& x,float& y,float& z){if(m_owner->movespline->Finalized())return false;x=gx;y=gy;z=gz;return true;}
    void Clear(bool,bool){ForgetBotMotion();hasGenerator=false;}void MoveIdle(){}
    void ForgetBotMotion();void ResetBotMovement();void BeginBotMovementUpdate();void RecoverStalledBotMovement();void RefreshBotMotion();
    bool CanChangeMovement();bool OwnsBotMovement(MovementOwner);void StopOwnedBotMovement(MovementOwner);
    void Launch(MovementOwner owner=MovementOwner::Seat){hasGenerator=true;generator.type=POINT_MOTION_TYPE;
        m_ownedGenerator=&generator;m_ownedSpline=m_owner->movespline->GetId();m_owner->movespline->done=false;
        m_owner->moving=true;m_movementOwnership.Commit(owner);}
};
@METHODS@
struct PlayerbotAI {Player* bot;Player* GetBot(){return bot;}static bool IsTank(Player* p){return p->tank;}};
namespace ai::combatmovement {struct State {uint32 manualPullbackUntil=0;bool manualPullbackRecovering=false;}state;State& StateOf(Player*){return state;}}
struct PullStrategy {static PullStrategy* current;Unit* target=nullptr;bool pending=true,accepted=true,pullback=false;int ends=0;
    static PullStrategy* Get(PlayerbotAI*){return current;}Unit* GetTarget(){return target;}bool IsPlayerPullback(){return pullback;}
    void OnPullEnded(){++ends;target=nullptr;pending=accepted=false;ai::combatmovement::state.manualPullbackUntil=0;}
    bool HasPendingManualPull(){return pending;}bool HasAcceptedPlayerPull(){return accepted;}};
PullStrategy* PullStrategy::current=nullptr;
Unit* CombatPushTarget(PlayerbotAI*){return nullptr;}
@PULL@
int checks=0;
#define CHECK(c) do{++checks;if(!(c)){std::cerr<<"FAIL line "<<__LINE__<<": " #c "\n";return 1;}}while(0)
struct World {Player bot,other;Unit target;MotionMaster mm;PlayerbotAI ai;PullStrategy pull;
    World():mm(&bot),ai{&bot}{clockNow=100;sLog={};ai::combatmovement::state={};bot.guid=1;other.guid=2;
        PullStrategy::current=&pull;pull.target=&target;target.victim=&other;mm.BeginBotMovementUpdate();}
    void Tick(uint32 now){clockNow=now;mm.BeginBotMovementUpdate();}};
int main(){
    for(bool tank:{true,false}){World w;w.bot.tank=tank;w.mm.Launch();w.Tick(100);w.Tick(2099);CHECK(w.bot.interrupts==0);
        w.Tick(2100);CHECK(w.bot.interrupts==1);CHECK(!w.mm.hasGenerator);CHECK(w.mm.m_movementOwnership.Active()==MovementOwner::Native);
        CHECK(w.bot.x==0&&w.bot.y==0&&w.bot.z==0);CHECK(sLog.logs==1);CHECK(std::string(sLog.text).find("owner=10 ")!=std::string::npos);
        w.mm.Launch(MovementOwner::Combat);w.Tick(2200);w.Tick(5000);CHECK(w.bot.interrupts==1);
        w.Tick(12100);CHECK(w.bot.interrupts==2);}
    {World w;w.Tick(100);w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch();w.bot.moving=false;w.Tick(100);w.Tick(2100);CHECK(w.bot.interrupts==1);}
    {World w;w.mm.Launch();w.mm.gx=.1f;w.Tick(100);w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch();w.mm.generator.type=FOLLOW_MOTION_TYPE;w.bot.spline.done=true;w.Tick(100);w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch();w.Tick(100);w.bot.z=.6f;w.Tick(2000);w.Tick(3999);CHECK(w.bot.interrupts==0);w.Tick(4000);CHECK(w.bot.interrupts==1);}
    for(int kind=0;kind<8;++kind){World w;w.mm.Launch();w.Tick(100);
        if(kind==0)w.bot.casting=true;
        if(kind==1)w.bot.state=UNIT_STAT_CAN_NOT_MOVE;
        if(kind==2)w.bot.state=UNIT_STAT_PROPELLED;
        if(kind==3)w.bot.spline.falling=true;
        if(kind==4)w.mm.locked=true;
        if(kind==5)w.bot.teleport=true;
        if(kind==6)w.bot.alive=false;
        if(kind==7)w.bot.inworld=false;
        w.Tick(20000);CHECK(w.bot.interrupts==0);}
    for(auto type:{EFFECT_MOTION_TYPE,FALL_MOTION_TYPE,TAXI_MOTION_TYPE,CONFUSED_MOTION_TYPE,FLEEING_MOTION_TYPE,TIMED_FLEEING_MOTION_TYPE}){
        World w;w.mm.Launch();w.mm.generator.type=type;w.Tick(100);w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch(MovementOwner::Native);w.Tick(100);w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch();w.Tick(100);++w.bot.map;w.Tick(20000);CHECK(w.bot.interrupts==0);}
    {World w;w.mm.Launch();w.Tick(100);w.mm.Launch(MovementOwner::Escape);w.Tick(2000);w.Tick(3999);CHECK(w.bot.interrupts==0);w.Tick(4000);CHECK(w.bot.interrupts==1);}
    {World w;w.mm.Launch();w.Tick(100);w.bot.casting=true;w.Tick(2000);w.bot.casting=false;w.Tick(2100);w.Tick(4099);CHECK(w.bot.interrupts==0);w.Tick(4100);CHECK(w.bot.interrupts==1);}
    {World w;CHECK(!PlayerPullMovement(&w.ai));CHECK(w.pull.ends==1);}
    {World w;w.other.tank=false;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    {World w;w.pull.pullback=true;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    {World w;ai::combatmovement::state.manualPullbackUntil=30000;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);CHECK(ai::combatmovement::state.manualPullbackUntil==30000);}
    {World w;w.other.alive=false;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    {World w;++w.other.map;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    {World w;w.bot.group.member=false;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    {World w;w.other.type=TYPEID_UNIT;CHECK(PlayerPullMovement(&w.ai));CHECK(w.pull.ends==0);}
    std::cout<<checks<<" movement recovery and pull handoff checks passed\n";
}
