#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TankCarryPolicy.h"
using uint32=std::uint32_t; using uint64=std::uint64_t;
struct ObjectGuid
{
    uint64 v=0;
    ObjectGuid(uint64 value=0):v(value){}
    void Clear(){v=0;} uint64 GetRawValue() const{return v;}
    explicit operator bool() const{return v!=0;}
    bool operator==(ObjectGuid b)const{return v==b.v;} bool operator!=(ObjectGuid b)const{return v!=b.v;}
    bool operator<(ObjectGuid b)const{return v<b.v;}
};
class Player; class Unit; class PlayerbotAI;
using WorldObject=Unit;
enum class MovementOwner { Native,Combat,Opening,ManualPullback,Follow,Hazard,ManualPull,Pullback };
constexpr unsigned IDLE_MOTION_TYPE=1;
constexpr float CONTACT_DISTANCE=0.5f;
enum {TYPEID_UNIT,TYPEID_PLAYER,DIST_CALC_NONE};
namespace G3D {struct Vector3{float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
struct Spline
{
    uint32 id=1; bool finalized=true,initialized=true; float elapsed=1;
    bool isFacingTarget()const{return false;}struct Facing{uint64 target=0;};Facing GetFacing(){return {};}G3D::Vector3 FinalDestination(){return {};}
    bool Finalized()const{return finalized;} bool Initialized()const{return initialized;}
    bool IsFalling()const{return false;}
    uint32 GetId()const{return id;} uint32 Duration()const{return 100;} float GetElapsedValue()const{return elapsed;}
};
struct MotionMaster
{
    MovementOwner owned=MovementOwner::Native, scope=MovementOwner::Native;
    bool allowed=true; int stopRequests=0,stopped=0,reserved=0;
    bool CanChangeMovement()const{return allowed;}
    bool OwnsBotMovement(MovementOwner owner)const{return owner!=MovementOwner::Native&&owned==owner;}
    MovementOwner RequestedBotMovementOwner()const{return scope;}
    unsigned GetCurrentMovementGeneratorType()const{return IDLE_MOTION_TYPE;}
    void StopOwnedBotMovement(MovementOwner owner){++stopRequests;if(owned==owner){++stopped;owned=MovementOwner::Native;}}
    void ReserveBotMovement(MovementOwner){++reserved;}
    void HoldBotPosition(MovementOwner owner){owned=owner;++reserved;}
    void Clear(bool,bool){} void MoveIdle(){} void AdoptBotSpline(){owned=scope;}
    struct MovementScope
    { MotionMaster& motion; MovementOwner previous; MovementScope(MotionMaster& m,MovementOwner owner):motion(m),previous(m.scope){m.scope=owner;} ~MovementScope(){motion.scope=previous;} };
};
struct Group { uint32 id=1;ObjectGuid leader{2};uint32 GetId()const{return id;}ObjectGuid GetLeaderGuid()const{return leader;}
    bool IsMember(ObjectGuid guid)const{return guid.v>=1&&guid.v<=3;} };
struct Map { uint32 id=1,instance=1; std::map<ObjectGuid,Player*> players; std::map<ObjectGuid,Unit*> units; Player* GetPlayer(ObjectGuid guid); Unit* GetUnit(ObjectGuid guid); };
enum class TankKind { WarriorProt,Bear,Paladin };
enum { CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_WARLOCK=9,CLASS_DRUID=11 };
enum ShapeshiftForm { FORM_BATTLESTANCE,FORM_BERSERKERSTANCE,FORM_BEAR };
struct ThreatManager
{
    float own=2000.0f,rival=0.0f;
    float getThreat(Unit*)const{return own;}
};
class Unit
{
public:
    virtual ~Unit()=default;
    ObjectGuid guid; Map* map=nullptr; Unit* victim=nullptr;
    ThreatManager threat;
    float x=0,y=0,z=0; bool alive=true,world=true,attackable=true,admitted=true,attackAdmitted=true,engaged=false,melee=true,protectedControl=false;
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}bool IsInMap(Unit const* b)const{return b&&map&&b->map==map;}
    Unit* GetVictim()const{return victim;}ObjectGuid GetObjectGuid()const{return guid;}
    ThreatManager& getThreatManager(){return threat;}ThreatManager const& getThreatManager()const{return threat;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    uint32 GetGUIDLow()const{return guid.v;}uint32 GetEntry()const{return 100;}
    char const* GetName()const{return "target";}
    float GetDistance(Unit* b)const{return std::hypot(x-b->x,y-b->y);}
    float GetDistance(Unit* b,bool,int)const{return std::pow(GetDistance(b),2.0f);}
    float GetAttackDistance(Unit*)const{return 10;}
    float GetCombinedCombatReach(Unit*,bool)const{return 3;}
    float GetOrientation()const{return 0;}
    virtual int GetTypeId()const{return TYPEID_UNIT;}
    bool IsInCombat()const{return engaged;}
    Unit const& GetCombatManager()const{return *this;}
    bool IsInEvadeMode()const{return false;}
    bool CanReachWithMeleeAttack(Unit* b)const{return b&&std::hypot(x-b->x,y-b->y)<=3;}
};
class Player : public Unit
{
public:
    Group* group=nullptr; bool real=false,tank=true,teleport=false,combat=true,casting=false,los=true;
    TankKind kind=TankKind::WarriorProt;ShapeshiftForm form=FORM_BERSERKERSTANCE;
    std::set<Unit*> attackers;MotionMaster motion;Spline spline;Spline* movespline=&spline;
    bool isRealPlayer()const{return real;}Group* GetGroup()const{return group;}bool IsBeingTeleported()const{return teleport;}
    bool CanAttack(Unit* unit)const{return unit&&unit->attackable;}bool IsInCombat()const{return combat;}
    int GetTypeId()const override{return TYPEID_PLAYER;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}bool IsWithinLOSInMap(Unit*,bool)const{return los;}
    std::set<Unit*>const& getAttackers()const{return attackers;}Map*GetMap()const{return map;}Map*FindMap()const{return map;}
    bool IsFriend(Unit*unit)const{return unit&&unit->guid.v<=3;}
    uint32 GetMapId()const{return map?map->id:0;}uint32 GetInstanceId()const{return map?map->instance:0;}
    MotionMaster*GetMotionMaster(){return &motion;}void*GetTransport()const{return nullptr;}
    bool IsFlying()const{return false;}bool IsLevitating()const{return false;}bool IsHovering()const{return false;}
    float GetAngle(Unit* u)const{return std::atan2(u->y-y,u->x-x);}
    PlayerbotAI*GetPlayerbotAI()const{return nullptr;}
    void UpdateSplinePosition(){}void clearUnitState(int){}float GetOrientation()const{return 0;}
    void SetFacingToObject(Unit*){}
    int getClass()const{return kind==TankKind::Paladin?CLASS_PALADIN:kind==TankKind::Bear?CLASS_DRUID:CLASS_WARRIOR;}
    float GetSpeed(int type)const{return type?7:4.5f;}ShapeshiftForm GetShapeshiftForm()const{return form;}
};
Player*Map::GetPlayer(ObjectGuid guid){auto p=players.find(guid);return p==players.end()||!p->second->world?nullptr:p->second;}
Unit*Map::GetUnit(ObjectGuid guid){auto u=units.find(guid);return u==units.end()?nullptr:u->second;}
class PlayerbotAI
{
public:
    Player*bot=nullptr;Player*master=nullptr;bool movable=true,stay=false;std::map<ObjectGuid,Unit*>units;
    Player*GetBot()const{return bot;}Player*GetMaster()const{return master;}bool CanMove()const{return movable;}
    static bool IsTank(Player* p){return p&&p->tank;}
    static bool PullAdmissionTraceEnabled(){return false;}
    void Unmount(){}
    bool HasStrategy(char const*,int)const{return stay;}int GetState()const{return 0;}
    Unit*GetUnit(ObjectGuid guid){auto i=units.find(guid);return i==units.end()?nullptr:i->second;}
};
enum { UNIT_STAT_CHASE=1,UNIT_STAT_FOLLOW=2,UNIT_STAT_CHASE_MOVE=4,UNIT_STAT_FOLLOW_MOVE=8,MOVE_RUN_BACK=0,MOVE_RUN=1 };

namespace Movement {
using PointsArray=std::vector<G3D::Vector3>;
enum class PathOrigin {Unverified,Navmesh};
static PathOrigin routeOrigin=PathOrigin::Unverified;static bool routeComplete=false;
static int launches=0; static PointsArray route; static bool playerMovement=false;
static bool facingSet=false,walking=true; static float facing=0,velocity=0;
static WorldObject* facingTarget=nullptr;
class MoveSplineInit
{
    Player&bot;
public:
    explicit MoveSplineInit(Player& b):bot(b){playerMovement=false;facingSet=false;facingTarget=nullptr;walking=true;velocity=0;}
    void MovebyPath(PointsArray const&p,PathOrigin origin=PathOrigin::Unverified,bool complete=false)
    {route=p;routeOrigin=origin;routeComplete=complete;}void SetFacing(float value){facing=value;facingSet=true;}
    void SetFacing(WorldObject* value){facingSet=true;facingTarget=value;}
    void SetWalk(bool value){walking=value;}void SetVelocity(float value){velocity=value;}
    void SetPlayerMovement(){playerMovement=true;}
    bool Launch(){++launches;++bot.spline.id;bot.spline.finalized=false;bot.spline.elapsed=0;return true;}
};
}
namespace ai {
namespace botmove {
// INSERT_BOT_EXECUTOR
}
struct PossibleAttackTargetsValue
{ static bool AllowsTarget(Unit*u,Player*){return u&&u->admitted;}static bool IsMeleeAttacker(Unit*u){return u->melee;}
  static bool ShouldKeepCrowdControlDistance(Unit*u,Player*){return u&&u->protectedControl;} };
namespace targetadmission{bool AllowsAttack(Unit*,Unit*u){return u&&u->admitted&&u->attackAdmitted;}}
namespace partypos {
bool EngagedByParty(Player*,Unit*u){return u->engaged;}
float Dist2d(float x,float y,float ax,float ay){return std::hypot(x-ax,y-ay);}
bool mechanicOwns=false;
bool MechanicOwnsPosition(Player*){return mechanicOwns;}
bool TankWallAssigned(Player*){return false;}
bool TacticalSpreadAssigned(Player*){return false;}
bool SafeFromHazards(Player*,float,float){return true;}
bool FindNearestCombatPosition(Player* bot,Unit* target,float min,float max,float& x,float& y,float& z,
    bool,bool,bool=false,bool=false,bool=false,
    std::function<bool(float,float,float)> const& allowed={})
{
    float const distance=(min+max)*0.5f;
    x=target->x+(bot->x<target->x?-distance:distance);y=target->y;z=target->z;
    if(allowed&&!allowed(x,y,z)) x=2*target->x-x;
    return !allowed||allowed(x,y,z);
}
}
namespace aurahazard{bool Active(Player*){return false;}}
namespace tanksplit {
constexpr float kMinimumThreatLead=1000.0f;
static Player* assignedOwner=nullptr;
Player* PullOwner(Player*,Unit*){return assignedOwner;}
float ThreatLead(Unit const&mob,Unit const&){return mob.threat.own-mob.threat.rival;}
bool HasSecuredMob(Unit const&mob,Unit const&tank,float lead){return mob.GetVictim()==&tank&&lead>=1000.0f;}
}
namespace pullback {
struct Point{float x=0,y=0,z=0;};
// INSERT_MOVE_FACING
static bool allowed=true;static int calls=0;static bool broad=false;static Unit* permitted=nullptr;
bool MoveAllowed(Player*b,float x,float y,float z,std::vector<Point>*out,bool ignore=false,Unit*t=nullptr)
{++calls;broad=ignore;permitted=t;*out={{b->x,b->y,b->z},{x,y,z}};return allowed;}
}
namespace tankcarry {
// INSERT_MOVEMENT
}
namespace combatmovement {
struct State
{
    ObjectGuid combatPushTarget,combatPushRequester;std::vector<ObjectGuid>combatPushHeld;
    uint32 combatPushAt=0,combatPushMap=0,combatPushInstance=0,combatPushGroup=0,combatPushLogAt=0,manualPullbackUntil=0;
    tankcarry::State combatPushCarry;std::vector<ObjectGuid>manualPullbackHeld;
    uint64 tankGatherCommandId=0;uint32 tankGatherCommandPart=0;tankcarry::State tankGatherCarry;
};
static State state;State&StateOf(Player*){return state;}
}
}
static uint32 nowMs=100;
struct WorldTimer{static uint32 getMSTime(){return nowMs;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Logger{template<class...Args>void outError(char const*,Args...) {}}sLog;
static bool combatPickup=true,chargeRange=false,chargeReady=true,castSucceeds=true;
static int casts=0,stances=0,focuses=0;static std::string lastSpell;
bool IsTankCombatPickup(PlayerbotAI*){return combatPickup;}
enum SpellCastResult { SPELL_CAST_OK,SPELL_FAILED_IMMUNE,SPELL_FAILED_OTHER,SPELL_FAILED_SPELL_UNAVAILABLE,
    SPELL_FAILED_NOT_READY,SPELL_FAILED_BAD_TARGETS,SPELL_FAILED_MOVING };
struct SpellEntry{};
// This fixture exercises threat/buff spells, which have no crowd-control effects.
constexpr unsigned EFFECT_MASK_ALL=7;
namespace ai::partycontrol {unsigned Effects(SpellEntry const*){return 0;}}
static bool strategyAllowed=true;static unsigned nativeCastCalls=0;
namespace ai::targetadmission {bool Allows(Player*,SpellEntry const*,Unit*,unsigned,bool){return strategyAllowed;}}
struct Spell {Spell(Player*,SpellEntry const*,bool){}};
struct SpellMgr {uint32 GetFirstSpellInChain(uint32 id){return id;}}sSpellMgr;
static SpellEntry spell;
static bool spellAffects=true,spellAreaAllowed=true,spellPositive=false,spellChanneled=false,spellNextMelee=false;
static int spellCastTime=0;static SpellCastResult castResult=SPELL_CAST_OK;
struct Facade{SpellEntry const*LookupSpellInfo(uint32){return &spell;}}sServerFacade;
bool IsPositiveSpell(uint32){return spellPositive;}
bool IsPositiveSpell(SpellEntry const*,Player*,Player*){return spellPositive;}
int GetSpellCastTime(SpellEntry const*,Player*,Spell* =nullptr){return spellCastTime;}
bool IsChanneledSpell(SpellEntry const*){return spellChanneled;}bool IsNextMeleeSwingSpell(SpellEntry const*){return spellNextMelee;}
namespace ai::spelladmission{bool CanAffect(Player*,SpellEntry const*,Unit*){return spellAffects;}}
namespace ai::pullback{bool HoldDps(Player*,Unit*){return false;}}
namespace ai::bottrace{SpellCastResult Cast(Player*,char const*,Unit*,uint32,uint32){++nativeCastCalls;return castResult;}}
namespace ai::targetadmission{bool IsManualOpening(Player*,Player*,SpellEntry const*,Unit*){return false;}}
namespace ai::interrupts{bool AllowsSpellUse(PlayerbotAI*,uint32,Unit*){return true;}}
namespace ai::nalorakk{bool AllowsPainSuppression(Player*,Unit*){return true;}}
// These tests exercise ordinary carry movement, outside the Jan'alai encounter.
namespace ai::janalai{bool ActiveInstance(Player*){return false;}}
namespace ai::dpsfsm::policy{constexpr uint32 kSeedLearnedSpell=27243;}
namespace ai::dpsfsm {
struct BotMem{uint32 tankThreatSequence=0;bool castThisTick=false,tankMovingInstants=false;};static BotMem memory;
BotMem*Mem(uint32){return &memory;}
bool IsForbiddenRankOneHeal(uint32){return false;}
struct Snapshot{Player*bot=nullptr;float rage=100;};
bool CanStartDamageArea(Player*,SpellEntry const*,Unit*){return spellAreaAllowed;}
TankKind TankKindOf(PlayerbotAI*ai,BotMem*){return ai->bot->kind;}
bool TankIsBearForm(Player*b){return b->form==FORM_BEAR;}
char const*const BearChargeSpell="feral charge";
bool TankChargeInRange(PlayerbotAI*,Unit*,char const*){return chargeRange;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 100;}
bool Ready(Player*,uint32){return chargeReady;}float SpellCost(PlayerbotAI*,BotMem*,char const*){return 10;}
bool TryCastSelf(PlayerbotAI*,BotMem*m,Snapshot&,char const*spell){++stances;lastSpell=spell;m->castThisTick=true;return castSucceeds;}
bool TryCast(PlayerbotAI*,BotMem*m,Snapshot&,char const*spell,Unit*){++casts;lastSpell=spell;m->castThisTick=true;return castSucceeds;}
bool TankFocusTarget(PlayerbotAI*,BotMem*,Snapshot&s,Unit*t){++focuses;s.bot->victim=t;return true;}
// INSERT_DPS
}
namespace ai {
class PullStrategy
{
public:
    PlayerbotAI*ai;bool playerPullback=false,acceptedPlayerPull=true;ObjectGuid manualPullTarget{9},manualPullRequester{2};
    uint32 manualPullAt=100,manualPullSpline=0,manualPullDiagnosticAt=0,manualPullNoticeAt=0;
    enum class OpeningMode{Automatic,Push};OpeningMode openingMode=OpeningMode::Push;
    std::string openingSpell;ObjectGuid openingSpellTarget;
    bool playerPullbackReturning=false;struct Trail{void Clear(){}}playerPullbackTrail;
    void ClearManualPull();
    static PullStrategy* Get(PlayerbotAI*){return nullptr;}
    bool HasTarget()const{return false;}
    float GetRange()const{return 15;}
};
// INSERT_CLEAR
}
static int endCalls=0;struct Event{};
struct PullEndAction{explicit PullEndAction(PlayerbotAI*){}bool Execute(Event&){++endCalls;return true;}};
namespace ai::tankorders {
struct Rally {bool set=false;float x=0,y=0,z=0;};
struct GatherOrder {ObjectGuid owner,target;uint64 commandId=0;uint32 commandPart=0;Rally party,point;bool push=false;};
GatherOrder order;
Rally Seed(Player* tank){return {true,tank->x,tank->y,tank->z};}
GatherOrder GatherFor(Player*){return order;}
void UpdateGather(Player*,GatherOrder const&,Rally const& point={})
{
    if(point.set)order.point=point;else order.commandId=0;
}
}
struct {float combatMoveSafetyMargin=1;} sPlayerbotAIConfig;
namespace ai::dpsfsm {
bool PlayerPullMovement(PlayerbotAI*){return false;}
void StopFoodDrink(Player*){}
bool TickTankMovingInstants(PlayerbotAI*,BotMem*,Player*){return false;}
// INSERT_GATHER
}
using namespace ai;
bool StartCoordinatedPull(PlayerbotAI*,Unit*,Player*,std::string&){return false;}
static Map world,other;static Group group;static Player bot,requester,friendPlayer;static Unit target,old;
static PlayerbotAI botAi;static ai::dpsfsm::Snapshot snapshot;
static int checks=0,failures=0;
void check(bool yes,char const*label){++checks;if(!yes){++failures;std::cout<<"FAIL "<<label<<"\n";}}
void reset()
{
    strategyAllowed=true;nativeCastCalls=0;
    world=Map();other=Map();other.instance=2;group=Group();bot=Player();requester=Player();friendPlayer=Player();target=Unit();old=Unit();
    bot.movespline=&bot.spline;requester.movespline=&requester.spline;friendPlayer.movespline=&friendPlayer.spline;
    bot.guid={1};requester.guid={2};friendPlayer.guid={3};target.guid={4};old.guid={5};
    for(Unit*u:std::vector<Unit*>{&bot,&requester,&friendPlayer,&target,&old})u->map=&world;
    bot.group=&group;requester.group=&group;friendPlayer.group=&group;requester.real=true;requester.tank=false;
    world.players[requester.guid]=&requester;botAi=PlayerbotAI();botAi.bot=&bot;botAi.master=&requester;
    for(Unit*u:std::vector<Unit*>{&bot,&requester,&friendPlayer,&target,&old}){botAi.units[u->guid]=u;world.units[u->guid]=u;}
    target.x=20;old.victim=&bot;bot.victim=&old;bot.attackers.insert(&old);
    ai::combatmovement::state=ai::combatmovement::State();ai::dpsfsm::memory=ai::dpsfsm::BotMem();snapshot={&bot,100};
    nowMs=100;combatPickup=true;chargeRange=false;chargeReady=true;castSucceeds=true;casts=stances=focuses=0;lastSpell.clear();
    ai::pullback::allowed=true;ai::pullback::calls=0;ai::pullback::broad=false;ai::pullback::permitted=nullptr;Movement::launches=0;endCalls=0;
    spellAffects=spellAreaAllowed=true;spellPositive=spellChanneled=spellNextMelee=false;spellCastTime=0;castResult=SPELL_CAST_OK;
    ai::tanksplit::assignedOwner=nullptr;
    ai::tankorders::order={};ai::partypos::mechanicOwns=false;
    Movement::playerMovement=false;Movement::facingSet=false;Movement::facingTarget=nullptr;Movement::walking=true;Movement::facing=Movement::velocity=0;
}
bool start(){return ai::dpsfsm::StartCombatPush(&botAi,&target,&requester);}
bool tick(bool urgent=false,bool prep=false,bool stable=true)
{(void)stable;
#ifdef OLD_CARRY
return ai::dpsfsm::TickCombatPush(&botAi,&ai::dpsfsm::memory,snapshot,urgent,prep,stable);
#else
return ai::dpsfsm::TickCombatPush(&botAi,&ai::dpsfsm::memory,snapshot,urgent,prep,nullptr);
#endif
}
bool active(){return bool(ai::combatmovement::state.combatPushTarget);}
void finish(){bot.x=Movement::route.back().x;bot.y=Movement::route.back().y;bot.spline.finalized=true;bot.spline.elapsed=1;}
void validCase(char const*label){check(ai::dpsfsm::CombatPushTarget(&botAi)==&target,label);}
#ifdef HAS_TANK_GATHER
void CheckGather()
{
    using namespace ai;
    auto gather=[](){return dpsfsm::TickTankGather(&botAi);};
    auto order=[](Player& opener,bool push=false)
    {
        tankorders::order={opener.guid,target.guid,1,0,{true,0,0,0},{},push};
    };
    for(bool push:{false,true})
    {
        reset();bot.combat=false;bot.victim=nullptr;bot.attackers.clear();order(friendPlayer,push);
        check(gather()&&Movement::launches==1,"idle peer moves with either opening command");
        finish();
        check(!gather()&&bot.motion.reserved&&bot.GetDistance(&target)>target.GetAttackDistance(&bot)
            &&!tankorders::order.point.set,"idle peer holds outside detection before the opener engages");
    }
    reset();order(bot);bot.x=18;target.engaged=true;target.victim=&bot;target.threat.own=1;
    bot.attackers.insert(&target);
    check(gather()&&tankorders::order.point.set&&tankorders::order.point.x>target.x
        &&bot.victim==&old,"opener plans the far side on actual aggro while keeping its existing victim");
    check(ai::combatmovement::state.tankGatherCarry.threatBaseline.size()==2,"shared carry retains both held enemies");
    old.victim=&friendPlayer;bot.attackers.erase(&old);
    check(!gather()&&bot.motion.stopped==1,"aggro loss pauses the shared carry without forgetting the old target");
    finish();old.x=bot.x;old.victim=&bot;bot.attackers.insert(&old);
    check(!gather()&&!tankorders::order.commandId,"arrival consumes the order when the held targets catch up");

    reset();order(friendPlayer,true);tankorders::order.point={true,20,0,0};
    check(gather()&&bot.victim==&old,"engaged peer carries its own target to the published point");
    partypos::mechanicOwns=true;finish();
    check(!gather()&&Movement::launches==1,"encounter positioning retains movement priority");
    partypos::mechanicOwns=false;
    tankorders::order.commandId=2;tankorders::order.point.x=-10;
    check(gather()&&Movement::route.back().x<bot.x,"a newer accepted command replaces the old destination");
}
#endif
int main()
{
#ifdef HAS_TANK_GATHER
    CheckGather();
#endif
    {
        reset();old.threat.rival=10000.0f;
        old.threat.own=1.0f;
        auto const held=ai::tankcarry::CollectThreat(&bot);
        check(ai::tankcarry::BasicThreatSecured(&bot,held),"native holder carries without a numeric threat margin");
        old.victim=&friendPlayer;
        check(!ai::tankcarry::BasicThreatSecured(&bot,held),"numeric threat alone cannot carry a boss attacking another player");
        for (TankKind kind : {TankKind::WarriorProt,TankKind::Bear,TankKind::Paladin})
        {
            reset();bot.kind=kind;old.threat.rival=10000.0f;old.threat.own=1.0f;
            ai::tankcarry::State carry;
            check(ai::tankcarry::Launch(&bot,{{0,0,0},{0,5,0}},&old,MovementOwner::ManualPull,carry,0,
                nullptr,false,Movement::PathOrigin::Navmesh,false,true),"each tank class carries on native aggro without numeric threat gating");
            finish();
            check(ai::tankcarry::Poll(&bot,carry,MovementOwner::ManualPull,0,nullptr,false,true)==ai::tankcarry::Progress::Ready,
                "each tank class continues after arrival with unchanged hostile cast sequence");
        }
    }
    {
        reset();old.x=100;
        std::vector<ai::pullback::Point> const checked{{0,0,0},{0,1,0},{-3,1,0}};
        ai::tankcarry::State carry;
        check(ai::tankcarry::Launch(&bot,checked,nullptr,MovementOwner::ManualPull,carry,0),"checked carry with a bend launches");
        check(Movement::routeOrigin==Movement::PathOrigin::Unverified&&!Movement::routeComplete,
            "an arbitrary point array never invents navigation proof or completion");
        check(Movement::playerMovement&&Movement::route.size()==checked.size(),"bent carry submits the complete polyline through player movement dispatch");
        bool same=Movement::route.size()==checked.size();
        for(std::size_t i=0;same&&i<checked.size();++i)
            same=Movement::route[i].x==checked[i].x&&Movement::route[i].y==checked[i].y&&Movement::route[i].z==checked[i].z;
        check(same,"carry preserves the admitted corner instead of replacing it with an endpoint shortcut");
        std::vector<ai::tankcarry::Point> const facingPath{{0,0,0},{0,1,0},{-3,1,0}};
        check(Movement::facingSet&&!Movement::facingTarget&&!ai::tankcarry::RequiresBackward(facingPath,Movement::facing)&&!Movement::walking,
            "shared pullback executor selects a forward or strafe preference and retains run mode");
        check(Movement::velocity==bot.GetSpeed(MOVE_RUN),"bent carry retains normal run speed");
        check(ai::pullback::MoveFacingEnemy(&bot,checked,&old,false,Movement::PathOrigin::Unverified,false)
            &&Movement::facingTarget==&old&&Movement::playerMovement&&Movement::velocity==bot.GetSpeed(MOVE_RUN),
            "target-facing pullback passes its preferred target to the shared run executor");
    }
    {
        reset();old.x=100;
        bot.x=118.073f;bot.y=974.776f;bot.z=29.756f;
        std::vector<ai::pullback::Point> const projected{
            {118.07299805f,974.77600098f,29.87170029f},
            {119.5f,978.5f,30.0f}};
        ai::tankcarry::State carry;
        check(ai::tankcarry::Launch(&bot,projected,nullptr,MovementOwner::ManualPull,carry,0),
            "navmesh start 0.116 yards above the mover is handed to the core");
        check(Movement::launches==1&&Movement::route.size()==projected.size(),
            "projected start does not silently prevent spline dispatch");
    }
    {
        reset();old.x=100;bot.z=-0.099f;
        std::vector<ai::pullback::Point> const projected{{0,0,0},{3,0,4}};
        ai::tankcarry::State carry;
        check(ai::tankcarry::Launch(&bot,projected,nullptr,MovementOwner::ManualPull,carry,0),
            "replacing the projected start may extend a five-yard prefix without rejecting movement");
    }
    {
        reset();target.victim=&bot;target.threat.own=1;target.protectedControl=true;bot.attackers.insert(&target);
        ai::tankcarry::ThreatSample const protectedMob{target.guid.GetRawValue()};
        check(ai::tankcarry::ThreatEnemy(&bot,protectedMob)==nullptr,
            "reserved control target is excluded from an existing carried baseline");
        check(ai::tankcarry::CollectThreat(&bot).size()==1,
            "an approaching reserved control target cannot become a carried threat requirement");
        ai::tankcarry::State carry;carry.threatBaseline.push_back(protectedMob);
        check(ai::tankcarry::Launch(&bot,{{0,0,0},{0,5,0}},&old,MovementOwner::ManualPull,carry,0),
            "tank can keep pulling its boss clear of a low-threat reserved control target");
        reset();target.victim=&bot;target.threat.own=1;bot.attackers.insert(&target);
        ai::tankcarry::State normal;
        check(!ai::tankcarry::Launch(&bot,{{0,0,0},{0,5,0}},&old,MovementOwner::ManualPull,normal,0),
            "releasing the control task restores the ordinary carried-enemy threat requirement");
    }
    reset();check(start()&&bot.victim==&old&&ai::combatmovement::state.combatPushHeld.size()==1,"accept keeps old victim and snapshots held enemy");
    tick();check(Movement::launches==1&&bot.victim==&old,"first short step keeps old victim");
    check(Movement::playerMovement,"straight combat carry exposes the player direction protocol");
    check(Movement::facingSet&&!Movement::walking&&Movement::velocity>0,"combat carry retains explicit facing, run mode and velocity");
    check(ai::tankcarry::PathLength(Movement::route)<=5.001f,"short step at most five yards");
    check(ai::pullback::broad&&ai::pullback::permitted==nullptr,"explicit carry exempts idle adds without target idle admission");
    check(!tick()&&Movement::launches==1,"moving returns control for normal tank threat logic");
    finish();check(!tick()&&Movement::launches==1&&ai::combatmovement::state.combatPushCarry.needsThreat,"arrival starts threat beat");
    tick();check(Movement::launches==1,"no hostile spell sequence means no next step");
    ai::dpsfsm::FsmCast(&bot,"threat",&old,100,0);tick();check(Movement::launches==2,"actual successful hostile FsmCast unlocks next step");
    reset();start();tick();check(!tick(true)&&Movement::launches==1&&bot.motion.stopped==1&&active(),"urgent rescue pauses own spline and preserves intent");
    reset();start();old.victim=&friendPlayer;tick(false,false,false);
    check(Movement::launches==0,"held enemy OT pauses even if no admitted urgent rescue");
    reset();start();chargeRange=true;check(tick()&&casts==1&&lastSpell=="intercept","warrior combat intercept allowed");
    reset();start();bot.kind=TankKind::Bear;bot.form=FORM_BEAR;chargeRange=true;check(tick()&&casts==1&&lastSpell=="feral charge","bear combat charge allowed");
    reset();start();chargeRange=true;old.threat.own=999.0f;check(tick(false,false,false)&&casts==1,"manual merge accepts current tank victim below absolute threat lead");
    for (TankKind kind : {TankKind::WarriorProt,TankKind::Bear,TankKind::Paladin})
    {
        reset();bot.kind=kind;old.threat.own=1.0f;start();tick();
        check(Movement::launches==1,"all manual merge tank classes step with current victim and low threat lead");
        check(!ai::tankcarry::ThreatSecured(&bot,ai::tankcarry::CollectThreat(&bot))
            && ai::tankcarry::ThreatSecured(&bot,ai::tankcarry::CollectThreat(&bot),false),
            "automatic carry retains strict threat lead while explicit merge permits current victim");
        finish();old.x=bot.x;tick();ai::dpsfsm::FsmCast(&bot,"threat",&old,100,0);tick();
        check(Movement::launches==2,"manual low-lead merge continues after its normal threat beat");
    }
    reset();start();chargeRange=true;ai::pullback::allowed=false;check(!tick()&&casts==0&&Movement::launches==0,"unsafe path blocks charge and walk");
    reset();start();tick(false,true);check(Movement::launches==0,"prep holds walking");
    reset();start();botAi.movable=false;tick();check(Movement::launches==0,"cannot move does not launch");
    reset();start();bot.casting=true;tick();check(Movement::launches==0,"active cast does not launch");
    reset();start();bot.motion.allowed=false;tick();check(Movement::launches==0&&active(),"higher movement owner holds intent");
    reset();start();ai::tanksplit::assignedOwner=&friendPlayer;target.x=2;target.victim=&friendPlayer;target.engaged=true;tick();check(!active()&&focuses==0&&bot.victim==&old,"old pack joins assigned peer without stealing the new target");
    reset();start();ai::tanksplit::assignedOwner=&friendPlayer;chargeRange=true;tick();check(casts==0&&Movement::launches==1,"old pack side steps rather than charging the peer destination");
    reset();requester.real=false;check(!start(),"robot requester denied");
    reset();bot.tank=false;check(!start(),"non tank denied");
    reset();requester.group=nullptr;check(!start(),"different party requester denied");
    reset();botAi.master=&friendPlayer;group.leader={99};check(!start(),"non owner non leader denied");
    reset();botAi.master=&friendPlayer;check(start(),"party leader may direct push");
    reset();combatPickup=false;check(!start(),"no real party combat denied");
    reset();target.admitted=false;check(!start(),"protected target denied");
    reset();target.attackAdmitted=false;check(!start(),"extra native attack gate protection denied at acceptance");
    reset();target.map=&other;check(!start(),"cross instance target denied");
    reset();start();validCase("accepted intent remains valid");
    target.alive=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"target death cancels");
    reset();start();target.world=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"target leaves world cancels");
    reset();start();target.map=&other;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"target instance change cancels");
    reset();start();bot.map=&other;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"bot instance change cancels");
    reset();start();target.attackable=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"target becomes unattackable cancels");
    reset();start();target.admitted=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"target becomes protected cancels");
    reset();start();target.attackAdmitted=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"extra native attack gate protection cancels before melee focus");
    reset();start();nowMs+=45000;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"exact 45s deadline cancels");
    reset();start();requester.group=nullptr;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"requester leaves group cancels");
    reset();start();botAi.master=&friendPlayer;group.leader={99};check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"lost command authority cancels");
    reset();start();bot.teleport=true;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"teleport cancels");
    reset();start();bot.alive=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"tank death cancels");
    reset();start();botAi.stay=true;check(ai::dpsfsm::CombatPushTarget(&botAi)==&target&&active(),"manual carry overrides existing stay strategy");
    reset();start();bot.map=nullptr;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"mapless tank cancels before target lookup");
    reset();start();bot.world=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"tank outside world cancels");
    reset();start();botAi.units.erase(target.guid);check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"unresolvable target GUID cancels");
    reset();start();requester.world=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"unresolvable requester cancels");
    reset();start();bot.tank=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"loss of tank role cancels");
    reset();start();group.id=9;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"group identity change cancels");
    reset();start();combatPickup=false;check(!ai::dpsfsm::CombatPushTarget(&botAi)&&!active(),"party leaves real combat cancels");
    reset();start();target.x=2;tick();check(active()&&focuses==1,"melee proximity alone does not complete");
    target.victim=&bot;target.engaged=true;old.x=10;tick();check(active(),"engaged new target without gathered old mob does not complete");
    old.x=0;old.victim=&friendPlayer;tick();check(active(),"lost old mob threat prevents completion");
    old.victim=&bot;tick();check(!active(),"actual new engagement and gathered old mob complete");
    reset();start();target.x=2;target.victim=&bot;target.engaged=true;ai::pullback::allowed=false;tick();
    check(!active()&&!ai::pullback::calls,"near charge target completion precedes navigation CC gate");
    reset();start();tick();PullStrategy strategy;strategy.ai=&botAi;strategy.ClearManualPull();
    check(!active()&&bot.motion.stopped==1&&bot.victim==&old,"manual follow cleanup cancels only own carry");
    reset();start();tick();++bot.spline.id;bot.motion.owned=MovementOwner::Hazard;ai::dpsfsm::CancelCombatPush(&botAi);
    check(!active()&&!bot.motion.stopRequests&&bot.motion.owned==MovementOwner::Hazard,"cancel cannot stop superseding hazard spline");
    reset();start();tick();++bot.spline.id;bot.motion.owned=MovementOwner::ManualPull;ai::dpsfsm::CancelCombatPush(&botAi);
    check(!active()&&!bot.motion.stopRequests&&bot.motion.owned==MovementOwner::ManualPull,"cancel cannot stop another spline with same owner");
    // Clearing the whole manual command also releases its lease; that broader
    // cleanup may request a stop, while MotionMaster must preserve another owner.
    reset();start();tick();++bot.spline.id;bot.motion.owned=MovementOwner::Hazard;PullStrategy newer;newer.ai=&botAi;newer.ClearManualPull();
    check(!active()&&bot.motion.stopRequests==1&&!bot.motion.stopped&&bot.motion.owned==MovementOwner::Hazard,
        "manual command cleanup does not stop a superseding hazard owner");
    reset();start();tick();++bot.spline.id;bot.motion.owned=MovementOwner::ManualPull;PullStrategy sameOwner;sameOwner.ai=&botAi;sameOwner.ClearManualPull();
    check(!active()&&bot.motion.stopped==1&&bot.motion.owned==MovementOwner::Native,
        "manual command cleanup releases the current manual movement lease");
    reset();strategyAllowed=false;
    check(ai::dpsfsm::FsmCast(&bot,"rejected",&old,100,0)==SPELL_FAILED_NOT_READY
        && nativeCastCalls==0 && !ai::dpsfsm::TankThreatSequence(&bot),"strategy refusal prevents native spell attempts");
    reset();spellPositive=true;ai::dpsfsm::FsmCast(&bot,"buff",&bot,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"positive spell cannot pay threat beat");
    reset();castResult=SPELL_FAILED_OTHER;ai::dpsfsm::FsmCast(&bot,"failed",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"failed spell cannot pay threat beat");
    reset();spellCastTime=1000;ai::dpsfsm::FsmCast(&bot,"cast-time",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"cast-time start cannot pay threat beat");
    reset();spellChanneled=true;ai::dpsfsm::FsmCast(&bot,"channel",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"channel start cannot pay threat beat");
    reset();spellNextMelee=true;ai::dpsfsm::FsmCast(&bot,"queued",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"next swing queue cannot pay threat beat");
    reset();spellAffects=false;ai::dpsfsm::FsmCast(&bot,"immune",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"immune damage cannot pay threat beat");
    reset();spellAreaAllowed=false;ai::dpsfsm::FsmCast(&bot,"blocked area",&old,100,0);check(!ai::dpsfsm::TankThreatSequence(&bot),"blocked area cannot pay threat beat");

    reset();target.x=13;target.victim=&bot;target.engaged=true;target.threat.own=1;bot.attackers.insert(&target);start();tick(false,false,false);
    check(Movement::launches==1,"remote commanded target already attacking tank does not require melee threat before approach");
    check(ai::pullback::broad&&ai::tankcarry::PathLength(Movement::route)<=5.001f,"remote destination uses explicit add admission and five-yard lateral step");
    check(ai::combatmovement::state.combatPushCarry.threatBaseline.size()==1,"remote target is not recorded as a carried enemy");
    reset();start();target.victim=&friendPlayer;target.engaged=true;
#ifdef OLD_CARRY
    ai::dpsfsm::TickCombatPush(&botAi,&ai::dpsfsm::memory,snapshot,true,false,true);
#else
    ai::dpsfsm::TickCombatPush(&botAi,&ai::dpsfsm::memory,snapshot,false,false,&target);
#endif
    check(Movement::launches==1&&ai::pullback::broad,"rescue during explicit carry uses the same admitted lateral route");
    check(Movement::routeOrigin==Movement::PathOrigin::Navmesh&&!Movement::routeComplete,
        "a short carry preserves generated navigation proof and unfinished destination status");
    reset();target.x=13;target.victim=&bot;target.threat.own=1;bot.attackers.insert(&target);start();old.victim=&friendPlayer;tick(false,false,false);
    check(!Movement::launches,"excluding remote destination never exempts original pack attacking another player");
    reset();start();target.x=2;target.victim=&bot;target.threat.own=1;bot.attackers.insert(&target);tick(false,false,false);
    check(focuses==1&&!Movement::launches&&active(),"reached low-threat destination can receive ordinary melee threat rotation");
    reset();start();target.x=2;bot.motion.allowed=false;tick();
    check(!focuses&&!Movement::launches&&active(),"higher movement owner also blocks carry contact handling");
    reset();start();tick();auto &carry=ai::combatmovement::state.combatPushCarry;
    check(!carry.threatBaseline.empty(),"first step captures original carried enemy");
    old.victim=&friendPlayer;tick(false,false,false);
    check(!carry.threatBaseline.empty(),"threat pause retains already-carried baseline");
    old.x=20;bot.attackers.erase(&old);old.threat.own=999;tick(false,false,false);
    check(Movement::launches==1,"previously carried enemy remains protected after leaving attacker set");
    old.victim=&bot;tick(false,false,false);
    check(Movement::launches==2,"previously carried enemy back on tank resumes despite low absolute threat lead");
    reset();bot.kind=TankKind::Paladin;start();tick();finish();old.x=bot.x;tick();tick();
    check(Movement::launches==2,"protection paladin continues on secured threat without a fresh GCD");
    reset();target.victim=&bot;target.threat.own=1;bot.attackers.insert(&target);
    check(!ai::tankcarry::Launch(&bot,std::vector<ai::pullback::Point>{{0,0,0},{5,0,0}},&old,
        MovementOwner::Combat,ai::combatmovement::state.combatPushCarry,0),
        "ordinary boss carry retains full threat checks without a commanded approach exemption");

    reset();bot.kind=TankKind::Paladin;target.x=13;target.victim=&bot;target.engaged=true;target.threat.own=1;bot.attackers.insert(&target);start();
    bool shortSteps=true;int loops=0;
    while(active()&&loops++<12){
#ifndef OLD_CARRY
        ai::tankcarry::Poll(&bot,ai::combatmovement::state.combatPushCarry,MovementOwner::ManualPull,ai::dpsfsm::TankThreatSequence(&bot),&target,false);
#endif
        tick();
        if(!bot.spline.finalized){shortSteps=shortSteps&&ai::tankcarry::PathLength(Movement::route)<=5.001f;finish();old.x=bot.x;}
    }
    check(!active()&&bot.CanReachWithMeleeAttack(&target)&&Movement::launches==2&&shortSteps,
        "13-yard weak-threat destination reaches real melee and completes with two bounded lateral steps");
    reset();start();Unit extra;extra.guid={6};extra.map=&world;extra.victim=&bot;extra.x=1;botAi.units[extra.guid]=&extra;world.units[extra.guid]=&extra;bot.attackers.insert(&extra);tick();
    old.victim=&friendPlayer;tick();old.victim=&bot;extra.victim=&friendPlayer;extra.threat.own=999;bot.attackers.erase(&extra);tick();
    auto const& retained=ai::combatmovement::state.combatPushCarry.threatBaseline;
    check(Movement::launches==1&&retained.size()==2,
        "pause retains a newly picked-up enemy absent from original command snapshot and attacker set");
    {
        reset();old.threat.own=500;ai::tankcarry::State carry;
        std::vector<ai::pullback::Point> path{{0,0,0},{0,5,0}};
        check(ai::tankcarry::Launch(&bot,path,&old,MovementOwner::ManualPull,carry,0,nullptr,false,Movement::PathOrigin::Navmesh,true,true),"continuous carry launches with basic secured threat");
        bot.spline.finalized=true;
        check(ai::tankcarry::Poll(&bot,carry,MovementOwner::ManualPull,0,nullptr,false,true)==ai::tankcarry::Progress::Ready,"continuous arrival does not require another hostile instant");
        check(ai::tankcarry::Launch(&bot,path,&old,MovementOwner::ManualPull,carry,0,nullptr,false,Movement::PathOrigin::Navmesh,true,true),"continuous next leg launches without an extra spell");
        old.threat.rival=500;
        check(ai::tankcarry::Poll(&bot,carry,MovementOwner::ManualPull,0,nullptr,false,true)==ai::tankcarry::Progress::Moving&&!bot.motion.stopped,"rival threat pressure does not stop the native holder's live carry");
        old.victim=&friendPlayer;bot.attackers.erase(&old);
        check(!ai::tankcarry::BasicThreatSecured(&bot,carry.threatBaseline),"saved enemy remains guarded after OT removes the attacker");
        check(ai::tankcarry::Poll(&bot,carry,MovementOwner::ManualPull,0,nullptr,false,true)==ai::tankcarry::Progress::Threat&&bot.motion.stopped,"actual victim change stops the live carry");
    }
    std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
