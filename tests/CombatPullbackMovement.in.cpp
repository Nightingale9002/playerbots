#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "playerbot/TankCarryPolicy.h"
using uint32=std::uint32_t; using uint64=std::uint64_t; using int32=std::int32_t;
constexpr float M_PI_F=3.14159265358979323846f;
struct ObjectGuid {
    uint64 v=0; ObjectGuid(uint64 n=0):v(n){} void Clear(){v=0;} uint64 GetRawValue()const{return v;}
    explicit operator bool()const{return v!=0;} bool operator==(ObjectGuid b)const{return v==b.v;}
    bool operator!=(ObjectGuid b)const{return v!=b.v;} bool operator<(ObjectGuid b)const{return v<b.v;}
};
class Player; class Unit; class PlayerbotAI;
namespace G3D { struct Vector3 { float x=0,y=0,z=0; Vector3()=default; Vector3(float a,float b,float c):x(a),y(b),z(c){}
    Vector3 operator-(Vector3 const&p)const{return {x-p.x,y-p.y,z-p.z};} float squaredLength()const{return x*x+y*y+z*z;} }; }
enum class MovementOwner { Native,Combat,Opening,ManualPullback,Hazard };
enum { CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,CURRENT_AUTOREPEAT_SPELL=1,
    UNIT_STAT_CHASE=1,UNIT_STAT_FOLLOW=2,UNIT_STAT_CHASE_MOVE=4,UNIT_STAT_FOLLOW_MOVE=8,
    UNIT_STAT_MELEE_ATTACKING=16,UNIT_STAT_STUNNED=32,MOVE_RUN_BACK=0,MOVE_RUN=1,
    PATHFIND_NOPATH=1,PATHFIND_INCOMPLETE=2,PATHFIND_SHORTCUT=4,PATHFIND_NOT_USING_PATH=8,PATHFIND_SHORT=16,
    DIST_CALC_NONE=0,DIST_CALC_BOUNDING_RADIUS=1,TYPEID_UNIT=3,TYPEID_PLAYER=4 };
struct Spline {
    uint32 id=1; bool finalized=true,initialized=true; float elapsed=1;
    bool faceTarget=false;struct Facing {uint64 target=0;float angle=0;}facing;G3D::Vector3 destination;
    bool Finalized()const{return finalized;} bool Initialized()const{return initialized;} uint32 GetId()const{return id;}
    uint32 Duration()const{return 100;} float GetElapsedValue()const{return elapsed;}
    bool isFacingTarget()const{return faceTarget;}bool isFacingAngle()const{return !faceTarget;}Facing const&GetFacing()const{return facing;}
    G3D::Vector3 FinalDestination()const{return destination;}
};
struct MotionMaster {
    MovementOwner owned=MovementOwner::Native,scope=MovementOwner::Native;
    bool allowed=true; int stopRequests=0,stopped=0,reserved=0,cleared=0; Spline* spline=nullptr;
    bool CanChangeMovement()const{return allowed;} bool OwnsBotMovement(MovementOwner o)const{return owned==o;}
    void StopOwnedBotMovement(MovementOwner o){++stopRequests;if(owned==o&&allowed){++stopped;owned=MovementOwner::Native;if(spline){spline->finalized=true;spline->elapsed=0;}}}
    void ReserveBotMovement(MovementOwner o){++reserved;if(allowed)owned=o;}
    void HoldBotPosition(MovementOwner o){ReserveBotMovement(o);} void Clear(bool,bool){++cleared;} void MoveIdle(){} void AdoptBotSpline(){owned=scope;}
    struct MovementScope { MotionMaster& m; MovementOwner previous;
        MovementScope(MotionMaster& x,MovementOwner o):m(x),previous(x.scope){m.scope=o;} ~MovementScope(){m.scope=previous;} };
};
struct GroupReference { Player* player=nullptr; GroupReference* nextRef=nullptr; Player*getSource(){return player;} GroupReference*next(){return nextRef;} };
struct Group { ObjectGuid leader{2}; GroupReference* first=nullptr; uint32 GetId()const{return 1;}ObjectGuid GetLeaderGuid()const{return leader;} GroupReference*GetFirstMember(){return first;} };
struct Map { uint32 id=1,instance=1; std::map<ObjectGuid,Player*>players; std::map<ObjectGuid,Unit*>units; Player*GetPlayer(ObjectGuid); Unit*GetUnit(ObjectGuid); uint32 GetCurrentMSTime()const; };
struct HostileReference { ObjectGuid guid; float threat=0; ObjectGuid getUnitGuid()const{return guid;} float getThreat()const{return threat;} };
struct ThreatManager {
    float getThreat(Player*) const{return own;} float own=2000,rival=0; mutable HostileReference ownRef,rivalRef; mutable std::vector<HostileReference const*>refs;
    std::vector<HostileReference const*>const&getThreatList()const {ownRef={{1},own};rivalRef={{2},rival};refs={&ownRef,&rivalRef};return refs;}
};
struct CombatManager { bool evade=false; bool IsInEvadeMode()const{return evade;} };
class Unit {
public:
    uint32 GetEntry()const{return 0;}uint32 GetMapId()const{return map?map->id:0;}
    ObjectGuid guid; Map*map=nullptr; Unit*victim=nullptr; ThreatManager threat; CombatManager combatManager;
    float x=0,y=0,z=0; bool alive=true,world=true,melee=true,meleeAttacking=false,stunned=false;int type=TYPEID_UNIT;std::set<Unit*>attackers;
    bool IsAlive()const{return alive;} bool IsInWorld()const{return world;} bool IsInMap(Unit const*b)const{return b&&map&&map==b->map;}
    bool IsInCombat()const{return victim!=nullptr;}
    Unit*GetVictim()const{return victim;} ObjectGuid GetObjectGuid()const{return guid;} uint32 GetGUIDLow()const{return guid.v;}
    ThreatManager const&getThreatManager()const{return threat;} CombatManager&GetCombatManager(){return combatManager;}
    float GetPositionX()const{return x;} float GetPositionY()const{return y;} float GetPositionZ()const{return z;}
    bool CanReachWithMeleeAttack(Unit const*b)const{return b&&std::hypot(x-b->x,y-b->y)<=3;}
    int GetTypeId()const{return type;}bool hasUnitState(int state)const{return state==UNIT_STAT_STUNNED?stunned:meleeAttacking;} std::set<Unit*>const&getAttackers()const{return attackers;}
};
class Player:public Unit {
public:
    Player(){type=TYPEID_PLAYER;}Group*group=nullptr;PlayerbotAI*ai=nullptr;ObjectGuid selection;bool real=false,tank=true,teleport=false,combat=true,casting=false,los=true,autoRepeat=false;
    int klass=CLASS_WARRIOR,interrupts=0; float health=100; MotionMaster motion; Spline spline; Spline*movespline=&spline;
    Group*GetGroup()const{return group;} bool IsBeingTeleported()const{return teleport;} bool IsInCombat()const{return combat;}
    PlayerbotAI*GetPlayerbotAI()const{return ai;}bool isRealPlayer()const{return real;}Map*FindMap()const{return map;}
    ObjectGuid GetSelectionGuid()const{return selection;}bool CanAttack(Unit*unit)const{return unit&&unit->type==TYPEID_UNIT;}
    bool IsWithinDistInMap(Unit const*unit,float distance)const{return IsInMap(unit)&&GetDistance(unit)<=distance;}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;} void*GetCurrentSpell(int)const{return autoRepeat?(void*)this:nullptr;}
    bool IsWithinLOSInMap(Unit const*,bool)const{return los;} Map*GetMap()const{return map;} uint32 GetMapId()const{return map?map->id:0;}
    uint32 GetInstanceId()const{return map?map->instance:0;} MotionMaster*GetMotionMaster(){return &motion;} void*GetTransport()const{return nullptr;}
    void UpdateSplinePosition(){} void clearUnitState(int){} float GetOrientation()const{return 0;} float GetSpeed(int t)const{return t?7:4.5f;}
    int getClass()const{return klass;} bool IsMoving()const{return !spline.finalized;} float GetHealthPercent()const{return health;}
    float boundingRadius=0.4f;
    float GetDistance(float a,float b,float c,int calculation=DIST_CALC_BOUNDING_RADIUS)const{
        float const squared=(x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);
        return calculation==DIST_CALC_NONE?squared:std::max(0.0f,std::sqrt(squared)-boundingRadius);}
    float GetDistance(Unit const*b)const{return GetDistance(b->x,b->y,b->z);} void InterruptNonMeleeSpells(bool){++interrupts;casting=false;autoRepeat=false;}
    void SetFacingTo(float angle){spline.faceTarget=false;spline.facing.angle=angle;}
    float GetAngle(float ax,float ay)const{return std::atan2(ay-y,ax-x);}
};
Player*Map::GetPlayer(ObjectGuid g){auto p=players.find(g);return p==players.end()||!p->second->world?nullptr:p->second;}
Unit*Map::GetUnit(ObjectGuid g){auto u=units.find(g);return u==units.end()?nullptr:u->second;}
class PlayerbotAI {
public:
    Player*bot=nullptr,*master=nullptr; bool movable=true,acceptPull=true,admitPull=true,startPullImmediately=false,stay=false; std::map<ObjectGuid,Unit*>units; std::vector<std::string>messages;
    Player*GetBot()const{return bot;} Player*GetMaster()const{return master;} bool CanMove()const{return movable;}
    static bool IsTank(Player*p){return p&&p->tank;} Unit*GetUnit(ObjectGuid g){auto i=units.find(g);return i==units.end()?nullptr:i->second;}
    bool HasStrategy(char const*,int)const{return stay;}int GetState()const{return 0;}
    void TellPlayer(Player*,std::string const&s){messages.push_back(s);}template<class T>bool DoSpecificAction(char const*,T&,bool);
};
namespace tanksplit {
// INSERT_TANKSPLIT_CONSTANT
// INSERT_TANKSPLIT
}
namespace Movement {
enum class PathOrigin {Unverified,Navmesh};
static PathOrigin routeOrigin=PathOrigin::Unverified;static bool routeComplete=false;
using PointsArray=std::vector<G3D::Vector3>; static int launches=0,rejectLaunches=0; static bool rejectAllLaunches=false;static PointsArray route;static bool walking=false;static float velocity=0;
class MoveSplineInit { Player&bot; public: explicit MoveSplineInit(Player&b):bot(b){}
    void MovebyPath(PointsArray const&p,PathOrigin origin=PathOrigin::Unverified,bool complete=false)
    {route=p;routeOrigin=origin;routeComplete=complete;} void SetFacing(float a){bot.spline.faceTarget=false;bot.spline.facing.angle=a;}
    void SetFacing(Unit*u){bot.spline.faceTarget=true;bot.spline.facing.target=u->guid.v;}void SetWalk(bool b){walking=b;} void SetVelocity(float v){velocity=v;}
    bool Launch(){++launches;if(rejectAllLaunches||rejectLaunches>0){if(rejectLaunches>0)--rejectLaunches;return false;}++bot.spline.id;bot.spline.finalized=false;bot.spline.elapsed=0;bot.spline.destination=route.back();return true;} };
}
static bool navAllowed=true,navBend=false; static uint32 navFlags=0; static int navCalls=0;
class PathFinder { Player*bot; Movement::PointsArray path; public: explicit PathFinder(Player*b):bot(b){}
    bool calculate(float x,float y,float z){++navCalls;path={{bot->x,bot->y,bot->z}};if(navBend)path.push_back({5,2,0});path.push_back({x,y,z});return navAllowed;}
    bool IsPathExecutable()const{return navAllowed && !(navFlags&(PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return navAllowed && !(navFlags&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE|PATHFIND_SHORT));}
    uint32 getPathType()const{return navFlags;} Movement::PointsArray const&getPath()const{return path;} };
namespace ai {
namespace botmove {
struct PathOptions {
    Movement::PathOrigin origin=Movement::PathOrigin::Unverified;
    bool complete=false,playerMovement=false;
    Unit* face=nullptr;
    std::optional<float> orientation;
};
bool ExecutePath(Player* tank, Movement::PointsArray const& path, PathOptions const& options)
{
    auto& motion=*tank->GetMotionMaster();
    Movement::MoveSplineInit move(*tank);
    move.MovebyPath(path,options.origin,options.complete);
    if (options.orientation) move.SetFacing(*options.orientation);
    else if (options.face) move.SetFacing(options.face);
    move.SetWalk(false);
    move.SetVelocity(tank->GetSpeed(MOVE_RUN));
    if (!move.Launch()) return false;
    motion.AdoptBotSpline();
    return true;
}
}
struct PossibleAttackTargetsValue {static bool IsMeleeAttacker(Unit*u){return u->melee;} static bool ShouldKeepCrowdControlDistance(Unit*,Player*){return false;}};
// This suite supplies encounter geometry; JanalaiFormationTest exercises the
// real firewall geometry and route classifier.
namespace janalai { static bool firewallSafe=true; template<class Points>bool FirewallPathSafe(Player*,Points const&){return firewallSafe;} }
namespace kargath { struct Bounds {float x=0;};static bool bounded=false; std::optional<Bounds>OccupiedBounds(Player*){return bounded?std::optional<Bounds>(Bounds{}):std::nullopt;} }
namespace bossarena { static bool allowed=true;bool Inside(kargath::Bounds const&,float,float){return allowed;} }
namespace pullback {
struct Point {float x=0,y=0,z=0;};static bool hazardSafe=true,idleAdd=false;static int hazardCalls=0;
bool LiveHazardRouteSafe(Player*,Movement::PointsArray const&){++hazardCalls;return hazardSafe;}
// INSERT_PATH_ALLOWED
bool MoveFacingEnemy(Player*,std::vector<Point>const&,Unit* =nullptr,bool=false,
 Movement::PathOrigin=Movement::PathOrigin::Unverified,bool=false);
// INSERT_MOVE_FACING
}
namespace encountergroup {
bool HumanMainTankCouncilPull(Player*,Unit*){return false;}
    bool HasAssignedOwner(Player*,Unit*){return false;}
    Player* PlannedOwner(Player*,uint32){return nullptr;}
    Player* Owner(Player*,Unit*){return nullptr;}
    bool AllowsTarget(Player*,Unit*){return true;}
}
namespace combatmovement {struct State {
    bool manualPullbackRecovering=false;bool manualPullbackSet=false; uint32 manualPullbackUntil=0,manualPullbackMap=0,manualPullbackInstance=0,manualPullbackMoveAt=0;
    ObjectGuid manualPullbackOwner,combatPushTarget;float manualPullbackX=20,manualPullbackY=0,manualPullbackZ=0,manualPullbackRadius=4;
    float manualPullbackStopX=0,manualPullbackStopY=0,manualPullbackStopZ=0;uint32 manualPullbackSettleTicks=0,manualPullbackSettleAt=0;
    std::vector<ObjectGuid>manualPullbackHeld;
};static State state;State&StateOf(Player*){return state;} }
}
namespace ai::tankcarry {
// INSERT_CARRY_THREAT
}
static uint32 nowMs=100;
uint32 Map::GetCurrentMSTime()const{return nowMs;}
struct WorldTimer {static uint32 getMSTime(){return nowMs;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
struct Logger {template<class...T>void outError(char const*,T...) {}}sLog;
enum SpellCastResult {SPELL_CAST_OK,SPELL_FAILED_IMMUNE,SPELL_FAILED_OTHER,SPELL_FAILED_SPELL_UNAVAILABLE};struct SpellEntry{};static SpellEntry spell;
static bool spellAffects=true,spellAreaAllowed=true,spellPositive=false,spellChanneled=false,spellNextMelee=false;static int spellCastTime=0;
static SpellCastResult castResult=SPELL_CAST_OK;
struct Facade {SpellEntry const*LookupSpellInfo(uint32){return &spell;}}sServerFacade;
bool IsPositiveSpell(uint32){return spellPositive;}int GetSpellCastTime(SpellEntry const*,Player*){return spellCastTime;}
bool IsChanneledSpell(SpellEntry const*){return spellChanneled;}bool IsNextMeleeSwingSpell(SpellEntry const*){return spellNextMelee;}
namespace ai::spelladmission {bool CanAffect(Player*,SpellEntry const*,Unit*){return spellAffects;}}
namespace ai::bottrace {SpellCastResult Cast(Player*,char const*,Unit*,uint32,uint32){return castResult;}}
namespace ai {
class PullStrategy {public:
    enum class OpeningMode{Automatic,Ranged,Push};OpeningMode opening=OpeningMode::Automatic;static PullStrategy*installed;bool playerPullback=false,pending=false,accepted=false,started=false,boundAtStart=false,hasRoute=true;int pullbackRequests=0;Unit*target=nullptr;std::vector<pullback::Point>route;
    static PullStrategy*Get(PlayerbotAI*){return installed;}bool IsPlayerPullback()const{return playerPullback;}Unit*GetTarget()const{return target;}
    bool GetPlayerPullbackReturnPath(std::vector<pullback::Point>&out){out=route;return hasRoute;}
    bool HasTarget()const{return target!=nullptr;}bool HasPendingManualPull()const{return pending;}bool HasAcceptedPlayerPull()const{return accepted&&target;}bool HasPullStarted()const{return started;}bool IsPullPendingToStart()const{return pending;}
    OpeningMode GetOpeningMode()const{return opening;}void RequestPlayerPullback(){++pullbackRequests;playerPullback=true;}
    void OnPullStarted(){boundAtStart=playerPullback;pending=false;started=true;if(playerPullback)ai::combatmovement::state.manualPullbackUntil=WorldTimer::getMSTime()+30000;}
    void ClearManualPull(){playerPullback=pending=accepted=started=false;}
};PullStrategy*PullStrategy::installed=nullptr;
bool TickPlayerPullback(PlayerbotAI*);
bool TickCombatPlayerPullback(PlayerbotAI*);
void SyncAssignedPullback(PlayerbotAI*);
}
static int endCalls=0,pickupCalls=0,pullCalls=0;static ObjectGuid lastPullTarget,lastPullAssignee;
namespace ObjectAccessor {static std::map<ObjectGuid,Player*>players;Player*FindPlayer(ObjectGuid guid){auto p=players.find(guid);return p==players.end()||!p->second->world?nullptr:p->second;}}
#include "playerbot/TankPullOrders.h"
namespace tanksplit {
// INSERT_PULL_OWNER
}
struct WorldPacket {template<class T>WorldPacket&operator<<(T const&){return *this;}};
#include "playerbot/strategy/Event.h"
using ai::Event;
// INSERT_SYNC_ASSIGNED
template<class T>bool PlayerbotAI::DoSpecificAction(char const*,T&event,bool){
    ++pullCalls;lastPullTarget=event.getPullTarget();lastPullAssignee=event.getPullAssignee();
    if(acceptPull&&admitPull&&ai::PullStrategy::installed){
        auto&pull=*ai::PullStrategy::installed;pull.target=GetUnit(event.getPullTarget());pull.pending=pull.accepted=pull.started=true;pull.opening=ai::PullStrategy::OpeningMode::Ranged;
        ai::SyncAssignedPullback(this);
        if(startPullImmediately)pull.OnPullStarted();
    }
    return acceptPull;
}
struct PullEndAction {explicit PullEndAction(PlayerbotAI*){}bool Execute(Event&){++endCalls;if(ai::PullStrategy::installed)ai::PullStrategy::installed->playerPullback=false;return true;}};
bool ExecuteTankCombatPickup(PlayerbotAI*,Unit*,Player*){++pickupCalls;return true;}
using namespace ai;
namespace ai {class PositionAction {PlayerbotAI*ai;Player*bot;public:explicit PositionAction(PlayerbotAI*a):ai(a),bot(a->GetBot()){}
bool Execute(Event&event){Player*requester=event.getOwner()?event.getOwner():ai->GetMaster();std::string param=event.getParam();auto GetMaster=[&](){return ai->GetMaster();};
// INSERT_COMMAND
return false;}};}
bool Command(PlayerbotAI*ai,Player*requester,std::string param,uint64 commandId=0){Event event("position",param,requester);if(commandId)event.SetCommandIdentity(commandId);PositionAction action(ai);return action.Execute(event);}
// INSERT_TICK
// INSERT_EARLY_GATE
static Map world,other;static Group group;static GroupReference botRef,ownerRef,mateRef;static Player bot,owner,mate;static Unit enemy,second;static PlayerbotAI botAi;static PullStrategy strategy;
static int checks=0,failures=0;void check(bool b,char const*label){++checks;std::cout<<(b?"PASS ":"FAIL ")<<label<<"\n";if(!b)++failures;}
void reset(){world=Map();other=Map();other.instance=2;group=Group();bot=Player();owner=Player();mate=Player();enemy=Unit();second=Unit();
    tankorders::Orders().clear();tankorders::Rallies().clear();ObjectAccessor::players.clear();
    bot.movespline=&bot.spline;owner.movespline=&owner.spline;mate.movespline=&mate.spline;bot.motion.spline=&bot.spline;owner.motion.spline=&owner.spline;mate.motion.spline=&mate.spline;
    bot.guid={1};owner.guid={2};mate.guid={3};enemy.guid={4};second.guid={5};bot.group=owner.group=mate.group=&group;owner.tank=mate.tank=false;
    botRef={&bot,&ownerRef};ownerRef={&owner,&mateRef};mateRef={&mate,nullptr};group.first=&botRef;owner.x=20;
    botAi=PlayerbotAI();botAi.bot=&bot;botAi.master=&owner;bot.ai=&botAi;owner.real=mate.real=true;
    for(Unit*u:std::vector<Unit*>{&bot,&owner,&mate,&enemy,&second}){u->map=&world;world.units[u->guid]=u;botAi.units[u->guid]=u;}
    for(Player*p:std::vector<Player*>{&bot,&owner,&mate}){world.players[p->guid]=p;ObjectAccessor::players[p->guid]=p;}
    enemy.victim=&bot;enemy.x=1;bot.victim=&enemy;bot.attackers.insert(&enemy);second.x=8;
    ai::combatmovement::state=ai::combatmovement::State();auto&st=ai::combatmovement::state;st.manualPullbackSet=true;st.manualPullbackMap=st.manualPullbackInstance=1;st.manualPullbackOwner=owner.guid;
    nowMs=100;navAllowed=true;navBend=false;navFlags=0;navCalls=0;Movement::launches=Movement::rejectLaunches=0;Movement::rejectAllLaunches=false;Movement::route.clear();Movement::walking=false;Movement::velocity=0;endCalls=pickupCalls=0;
    pullCalls=0;lastPullTarget.Clear();lastPullAssignee.Clear();
    pullback::hazardSafe=true;pullback::idleAdd=false;pullback::hazardCalls=0;kargath::bounded=false;bossarena::allowed=true;
    strategy=PullStrategy();strategy.target=&enemy;strategy.route={{0,0,0},{4,1,0},{17,1,0}};PullStrategy::installed=&strategy;
    spellAffects=spellAreaAllowed=true;spellPositive=spellChanneled=spellNextMelee=false;spellCastTime=0;castResult=SPELL_CAST_OK;
}
bool start(){return Command(&botAi,&owner,"pullback go");}bool tick(){return TickPlayerPullback(&botAi);}bool active(){return ai::combatmovement::state.manualPullbackUntil!=0;}
void finishRoute(){bot.x=Movement::route.back().x;bot.y=Movement::route.back().y;bot.z=Movement::route.back().z;bot.spline.finalized=true;bot.spline.elapsed=1;nowMs+=600;}
void afterPull(){strategy.playerPullback=true;strategy.opening=PullStrategy::OpeningMode::Ranged;ai::combatmovement::state.manualPullbackUntil=nowMs+30000;enemy.x=10;}
int main(){
    reset();owner.selection=enemy.guid;uint64 const assignedCommand=Event::NextCommandId();
    check(Command(&botAi,&owner,"pullback go",assignedCommand)&&tankorders::Owner(&bot,&enemy)==&bot
        &&tankorders::Orders().at(group.GetId()).size()==1,"single tank command registers a real target assignment");
    tick();uint32 const assignedSpline=bot.spline.id,assignedUntil=ai::combatmovement::state.manualPullbackUntil,assignedMoveAt=ai::combatmovement::state.manualPullbackMoveAt;
    int const assignedEnds=endCalls,assignedStops=bot.motion.stopRequests;nowMs+=1000;
    // 2026-11-28: only copies of one delivery share an identity. A later human
    // command is a new order and may immediately replace the active route.
    check(Command(&botAi,&owner,"pullback go",assignedCommand)&&bot.spline.id==assignedSpline&&!bot.spline.finalized&&endCalls==assignedEnds
        &&bot.motion.stopRequests==assignedStops&&ai::combatmovement::state.manualPullbackUntil==assignedUntil
        &&ai::combatmovement::state.manualPullbackMoveAt==assignedMoveAt&&tankorders::Orders().at(group.GetId()).size()==1,
        "duplicate assigned command preserves active return without restarting");
    check(start()&&ai::combatmovement::state.manualPullbackUntil==nowMs+30000
        &&ai::combatmovement::state.manualPullbackUntil!=assignedUntil&&endCalls==assignedEnds+1
        &&bot.motion.stopRequests==assignedStops+1&&ai::combatmovement::state.manualPullbackMoveAt==0
        &&tankorders::Orders().at(group.GetId()).size()==1,
        "new command identity immediately replaces active return without waiting");
    int const previousLaunches=Movement::launches;
    check(!tick()&&Movement::launches==previousLaunches+1&&bot.spline.id!=assignedSpline&&!bot.spline.finalized,
        "new command starts exactly one replacement native route on its first tick");
    check(Command(&botAi,&owner,"pullback cancel")&&!tankorders::Owner(&bot,&enemy)
        &&!tankorders::HasActiveReturn(&bot),"cancel releases the actual single tank assignment");
    reset();bot.combat=false;owner.selection=enemy.guid;Event saved("position","pullback",&owner);
    // A dispatched Event accompanies the return order registered by assignment.
    auto const copiedAssignment=tankorders::Assign(&bot,&owner,enemy.guid,"pullback",saved.getCommandId(),saved.getCommandPart(),true);
    saved.SetPullAssignment(bot.guid,enemy.guid);Event copied(saved);owner.selection=second.guid;PositionAction assigned(&botAi);
    check(copiedAssignment.tank==&bot&&assigned.Execute(copied)&&pullCalls==1&&lastPullTarget==enemy.guid&&lastPullAssignee==bot.guid
        &&strategy.playerPullback,"copied production Event preserves the assigned opening target");
    reset();check(start()&&active(),"combat command accepted");
    check(!tick()&&Movement::launches==1,"combat first tick immediately launches");
    check(Movement::routeOrigin==Movement::PathOrigin::Navmesh&&Movement::routeComplete,
        "a complete generated return carries its real navigation origin");
    check(Movement::route.size()==2&&tankcarry::PathLength(Movement::route)>5&&Movement::route.back().x==20,"complete native route reaches the chosen center");
    check(!bot.spline.faceTarget&&!Movement::walking&&std::fabs(std::cos(bot.spline.facing.angle))<0.0001f,"combat route uses lateral facing and run mode");
    std::vector<tankcarry::Point> sampled;for(auto p:Movement::route)sampled.push_back({p.x,p.y,p.z});bool covered=true;
    for(auto p:tankcarry::Samples(sampled))covered=covered&&tankcarry::InFront(p,{enemy.x,enemy.y,enemy.z},bot.spline.facing.angle);
    check(covered,"enemy stays in front at sampled route positions");
    int initialNav=navCalls;nowMs+=1000;check(!tick()&&Movement::launches==1&&navCalls==initialNav,"active route continues without replanning or relaunch");
    reset();navBend=true;start();tick();check(Movement::launches==1&&Movement::route.size()==3&&Movement::route[1].x==5&&Movement::route[1].y==2,"complete route retains native bend");
    reset();enemy.threat.own=0;enemy.threat.rival=10000;start();tick();check(Movement::launches==1&&active()&&!ai::combatmovement::state.manualPullbackRecovering,"current holder keeps moving despite a low numeric threat lead");
    reset();start();tick();enemy.victim=&mate;bot.attackers.erase(&enemy);nowMs+=600;tick();
    check(Movement::launches==1&&bot.motion.stopped&&active()&&ai::combatmovement::state.manualPullbackRecovering,"saved carried enemy detects OT after attacker-list removal");
    enemy.victim=&bot;bot.attackers.insert(&enemy);tick();check(Movement::launches==2&&!ai::combatmovement::state.manualPullbackRecovering,"regaining the victim resumes immediately without a new spell sequence");
    for(int klass:{CLASS_WARRIOR,CLASS_DRUID,CLASS_PALADIN}){reset();bot.klass=klass;start();tick();check(!tick()&&Movement::launches==1&&tankcarry::PathLength(Movement::route)>5,"each tank class returns in one route without skill cadence");}
    reset();start();tick();finishRoute();bot.los=false;enemy.x=0;tick();check(active(),"tank arrival waits for the carried pack and LOS");
    bot.los=true;enemy.x=bot.x;tick();check(active()&&Movement::launches==1,"same tick neither settles nor replans");
    ++nowMs;tick();check(!active(),"return finishes once the pack is together with LOS on the next tick");
    reset();start();bot.x=15.8f;tick();check(active()&&Movement::launches==1,"center outside area does not arrive by subtracting bounding radius");
    reset();start();bot.x=20;enemy.x=20;tick();check(active()&&Movement::launches==0,"first sample at the destination does not replan");
    ++nowMs;tick();check(!active()&&Movement::launches==0,"second sample at the destination arrives");
    reset();pullback::idleAdd=true;pullback::hazardSafe=false;kargath::bounded=true;bossarena::allowed=false;start();tick();
    check(Movement::launches==1&&pullback::hazardCalls==0,"idle add hazard and arena business gates do not postpone explicit return");
    reset();navAllowed=false;start();tick();check(!Movement::launches&&navCalls==10&&!active(),"native nav failure still cannot launch a path");
    reset();start();Movement::rejectLaunches=1;
    check(!tick()&&Movement::launches==2&&navCalls==2&&!bot.spline.finalized&&active()
        &&Movement::route.back().x==16.5f,"combat return tries a nearby endpoint after the center launch is rejected");
    reset();start();Movement::rejectAllLaunches=true;
    check(!tick()&&Movement::launches==10&&navCalls==10&&!active()&&bot.spline.finalized,
        "combat return ends only after every native endpoint launch fails");
    for(uint32 f:{PATHFIND_NOPATH,PATHFIND_INCOMPLETE,PATHFIND_SHORTCUT,PATHFIND_NOT_USING_PATH,PATHFIND_SHORT}){reset();navFlags=f;start();tick();check(!Movement::launches&&navCalls==10,"native invalid path flags reject unreachable route");}
    reset();navFlags=PATHFIND_NOT_USING_PATH;PathFinder native(&bot);native.calculate(20,0,0);
    check(native.IsPathComplete()&&!native.IsPathExecutable(),"a complete native fallback is distinct from generated navigation proof");
    start();tick();check(!Movement::launches&&!active(),"a complete native fallback never receives invented Navmesh origin for return");
    reset();start();tick();int stops=bot.motion.stopRequests;int clears=bot.motion.cleared;++bot.spline.id;bot.motion.owned=MovementOwner::Hazard;bot.motion.allowed=false;
    check(!tick()&&Movement::launches==1&&bot.motion.stopRequests==stops&&bot.motion.cleared==clears&&active(),"native higher movement ownership remains intact");
    reset();start();bot.casting=true;bot.autoRepeat=true;tick();check(Movement::launches==1&&!bot.casting&&!bot.autoRepeat&&bot.interrupts>0,"active cast is interrupted and return launches immediately");
    reset();start();botAi.movable=false;tick();check(!Movement::launches&&active(),"physical cannot-move retains order without illegal movement");
    reset();start();second.victim=&bot;second.threat.own=0;bot.attackers.insert(&second);tick();check(Movement::launches==1,"new weak-threat add never blocks return");
    reset();start();enemy.victim=&mate;mate.attackers.insert(&enemy);mate.health=1;bot.health=1;tick();check(active()&&Movement::launches==0,"OT recovery preserves the return intent while prioritizing pickup");
    reset();start();tick();check(Command(&botAi,&owner,"pullback cancel")&&!active()&&!ai::combatmovement::state.manualPullbackSet&&bot.motion.stopped==1,"cancel stops own route and clears command");
    reset();start();tick();bot.motion.owned=MovementOwner::Hazard;bot.motion.allowed=false;++bot.spline.id;Command(&botAi,&owner,"pullback cancel");check(!active()&&bot.motion.owned==MovementOwner::Hazard&&!bot.motion.stopped,"cancel preserves superseding movement owner");
    reset();start();nowMs+=30000;check(!tick()&&!active(),"expired command ends");
    reset();start();owner.group=nullptr;check(!tick()&&!active(),"requester leaving party ends command");
    reset();bot.combat=false;afterPull();bot.casting=true;check(tick()&&!Movement::launches&&active(),"legacy afterPull waits for opening cast");
    reset();bot.combat=false;afterPull();bot.autoRepeat=true;check(tick()&&!Movement::launches&&active(),"legacy afterPull waits for first shot");
    reset();bot.combat=false;afterPull();check(tick()&&Movement::launches==1&&Movement::route.size()==3&&!bot.spline.faceTarget&&!Movement::walking,"after-pull retains the recorded route with run facing");
    check(Movement::routeOrigin==Movement::PathOrigin::Unverified&&Movement::routeComplete,
        "a complete recorded return preserves its requested completion without inventing navigation proof");
    check(tick()&&Movement::launches==1,"legacy active route avoids relaunch");
    reset();bot.combat=false;afterPull();strategy.hasRoute=false;check(tick()&&Movement::launches==1&&Movement::route.size()==2,"legacy native fallback route retained");
    reset();bot.combat=false;afterPull();Movement::rejectLaunches=1;
    check(tick()&&Movement::launches==2&&navCalls==1&&Movement::route.size()==2&&active(),
        "recorded return launch rejection falls through to native candidates");
    reset();afterPull();strategy.hasRoute=false;Movement::rejectLaunches=1;
    check(tick()&&Movement::launches==2&&navCalls==2&&active(),
        "after-pull return tries next native endpoint after launch rejection");
    reset();afterPull();Movement::rejectAllLaunches=true;
    check(!tick()&&Movement::launches==11&&navCalls==10&&!active()&&endCalls==1,
        "after-pull return ends after recorded route and all endpoint launches fail");
    reset();afterPull();enemy.x=1;check(tick()&&active()&&Movement::launches==1&&pickupCalls==0,"pulled enemy in tank melee before chosen area cannot finish return early");
    reset();afterPull();enemy.victim=&mate;enemy.x=1;mate.attackers.insert(&enemy);
    check(tick()&&active()&&Movement::launches==1&&pickupCalls==0,"nearby healthy teammate enemy cannot finish return outside chosen area");
    reset();afterPull();enemy.victim=&mate;mate.health=30;mate.attackers.insert(&enemy);
    check(!tick()&&!active()&&Movement::launches==0,"after-pull emergency rescue still interrupts return");
    reset();afterPull();bot.x=15.8f;enemy.x=0;check(tick()&&active()&&Movement::launches==1,"after-pull arrival also uses center distance");
    reset();bot.combat=false;afterPull();bot.x=20;enemy.x=0;check(!tick()&&active(),"arrival leaves the tank free to act");
    ++nowMs;check(!tick()&&active()&&Movement::launches==0,"settled tank waits without relaunching");
    enemy.x=20;++nowMs;check(tick()&&!active()&&endCalls==1&&pickupCalls==1,"arrival still finishes with combat pickup");
    reset();bot.combat=false;owner.selection=enemy.guid;
    check(Command(&botAi,&owner,"pullback")&&strategy.playerPullback&&!active()&&strategy.pullbackRequests==1,
        "noncombat command binds ranged return once before opening");
    reset();bot.combat=false;owner.selection=enemy.guid;botAi.startPullImmediately=true;
    check(Command(&botAi,&owner,"pullback")&&strategy.boundAtStart&&!strategy.pending&&active()
        &&strategy.pullbackRequests==1&&tankorders::Owner(&bot,&enemy)==&bot,
        "synchronous ranged opener preserves its prebound return after pending clears");
    reset();bot.combat=false;owner.selection=enemy.guid;botAi.admitPull=false;
    check(!Command(&botAi,&owner,"pullback")&&!strategy.playerPullback&&!tankorders::Owner(&bot,&enemy),
        "accepted action result alone cannot admit a pullback without a matching opening");
    reset();bot.combat=false;owner.selection=enemy.guid;botAi.acceptPull=false;
    check(!Command(&botAi,&owner,"pullback")&&!strategy.playerPullback&&!tankorders::Owner(&bot,&enemy),
        "rejected ranged opening releases its return assignment");
    reset();start();bot.casting=true;check(TickCombatPlayerPullback(&botAi)&&Movement::launches==1&&!bot.casting,"outer update immediately interrupts cast and launches full combat return");
    strategy.playerPullback=true;check(!TickCombatPlayerPullback(&botAi)&&Movement::launches==1,"legacy afterPull stays in existing executor");
    reset();check(!TickCombatPlayerPullback(nullptr)&&!TickCombatPlayerPullback(&botAi)&&Movement::launches==0,"outer executor ignores absent combat commands");
    start();TickCombatPlayerPullback(&botAi);finishRoute();enemy.x=bot.x;
    check(!TickCombatPlayerPullback(&botAi)&&active(),"outer executor releases normal AI on the first arrival sample");
    ++nowMs;check(!TickCombatPlayerPullback(&botAi)&&!active(),"outer executor completes after the second arrival sample");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"\n";return failures?1:0;
}
