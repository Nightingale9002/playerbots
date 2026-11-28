#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <mutex>
#include <queue>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "playerbot/TankPullPolicy.h"
using uint32=std::uint32_t;using int32=std::int32_t;
struct ObjectGuid
{
    uint32 value=0;
    explicit operator bool()const{return value!=0;}bool IsEmpty()const{return value==0;}
    bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}
    bool operator<(ObjectGuid b)const{return value<b.value;}
};
static uint32 now=100;
struct WorldTimer{static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
enum{TYPEID_UNIT=1,TYPEID_PLAYER=2,CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,TRIGGERED_NONE=0,DIST_CALC_NONE=0,
     FORCED_MOVEMENT_RUN=0,UNIT_STAT_FOLLOW=1,UNIT_STAT_CHASE=2,INVENTORY_SLOT_BAG_0=0,EQUIPMENT_SLOT_RANGED=17,REACT_PASSIVE=0};
constexpr int UNIT_STAT_STUNNED=4,CHAT_MSG_WHISPER=0;
constexpr float M_PI_F=3.14159265358979323846f;
enum class MovementOwner{Opening,ManualPull,ManualPullback,Combat};
enum class PlayerbotSecurityLevel{PLAYERBOT_SECURITY_ALLOW_ALL};
class Player;class PlayerbotAI;class ChatCommandHolder;struct Group;struct Map;
namespace ai{class Event;}using ai::Event;
struct WorldPacket{template<class T>WorldPacket&operator<<(T const&){return *this;}};
struct Unit
{
    ObjectGuid guid;Map*map=nullptr;Unit*victim=nullptr;bool alive=true,world=true,los=true,combat=false;float x=0,y=0,z=0,lead=1000;
    virtual ~Unit()=default;bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit const*u)const{return u&&map&&map==u->map;}bool IsWithinLOSInMap(Unit const*,bool)const{return los;}
    Unit*GetVictim()const{return victim;}ObjectGuid GetObjectGuid()const{return guid;}uint32 GetGUIDLow()const{return guid.value;}
    virtual int GetTypeId()const{return TYPEID_UNIT;}bool IsUnit()const{return true;}
    float GetDistance(Unit const*u)const{return std::fabs(x-u->x);}
    float GetDistance(Unit const*u,bool,int)const{float d=GetDistance(u);return d*d;}
    float GetDistance(float a,float b,float c)const{return std::sqrt((x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c));}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    bool IsInCombat()const{return combat;}bool IsWithinDistInMap(Unit const*u,float d)const{return IsInMap(u)&&GetDistance(u)<=d;}
    virtual char const*GetName()const{return "new pack";}
};
struct MotionMaster
{
    int holds=0,moves=0,clears=0,combatStops=0;struct MovementScope{MovementScope(MotionMaster&,MovementOwner){}};
    void HoldBotPosition(MovementOwner){++holds;}void MovePoint(int,float,float,float,int){++moves;}void Clear(bool){++clears;}
    void StopOwnedBotMovement(MovementOwner owner){if(owner==MovementOwner::Combat)++combatStops;}void ReserveBotMovement(MovementOwner){}
};
struct UnitAI{int GetReactState(){return 0;}void SetReactState(int){}};
struct Creature{UnitAI*AI(){return nullptr;}};struct Pet:Creature{};
struct Player:Unit
{
    Group*group=nullptr;PlayerbotAI*ai=nullptr;std::set<Unit*>attackers;MotionMaster motion;
    bool tank=true,healer=false,real=false,teleport=false,gcd=false,casting=false,stunned=false;int cls=CLASS_WARRIOR,attackStops=0;
    ObjectGuid selection;uint32 mapId=1,instanceId=1;
    Group*GetGroup()const{return group;}PlayerbotAI*GetPlayerbotAI()const{return ai;}
    bool isRealPlayer()const{return real;}bool IsBeingTeleported()const{return teleport;}
    std::set<Unit*>const&getAttackers()const{return attackers;}Map*GetMap()const{return map;}Map*FindMap()const{return map;}
    uint32 GetMapId()const{return mapId;}uint32 GetInstanceId()const{return instanceId;}int getClass()const{return cls;}
    char const*GetName()const override{return healer?"healer":real?"requester":cls==CLASS_PALADIN?"pal":"war";}
    MotionMaster*GetMotionMaster(){return &motion;}bool HasGCD(void const*)const{return gcd;}
    bool IsFriend(Unit const*u)const{return u&&u->GetTypeId()==TYPEID_PLAYER&&IsInMap(u);}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}void*GetItemByPos(int,int){return this;}
    void clearUnitState(int){}Pet*GetPet(){return nullptr;}void AttackStop(){++attackStops;victim=nullptr;}
    bool hasUnitState(int)const{return stunned;}ObjectGuid GetSelectionGuid()const{return selection;}
    bool IsStunned()const{return stunned;}
    int GetTypeId()const override{return TYPEID_PLAYER;}bool CanAttack(Unit const*u)const{return u&&!IsFriend(u);}
};
struct GroupReference{Player*p=nullptr;GroupReference*n=nullptr;Player*getSource(){return p;}GroupReference*next(){return n;}};
struct Group
{
    GroupReference refs[2];uint32 id=1;ObjectGuid leader{9};
    GroupReference*GetFirstMember(){return &refs[0];}ObjectGuid GetLeaderGuid()const{return leader;}uint32 GetId()const{return id;}
};
struct Map
{
    std::map<ObjectGuid,Player*>players;std::map<ObjectGuid,Unit*>units;
    Player*GetPlayer(ObjectGuid guid){auto it=players.find(guid);return it==players.end()||!it->second->world?nullptr:it->second;}
    Unit*GetUnit(ObjectGuid guid){auto it=units.find(guid);return it==units.end()?nullptr:it->second;}
    float GetHeight(float,float,float){return 0;}bool IsInLineOfSight(float,float,float,float,float,float,bool){return true;}
};
namespace ObjectAccessor{static std::map<ObjectGuid,Player*>players;Player*FindPlayer(ObjectGuid guid){auto it=players.find(guid);return it==players.end()?nullptr:it->second;}}
struct SpellEntry{};static SpellEntry entry;
struct Facade{SpellEntry const*LookupSpellInfo(uint32 id){return id?&entry:nullptr;}}sServerFacade;
enum SpellCastResult{SPELL_CAST_OK,SPELL_FAILED_IMMUNE};
static bool ready=true,canCast=true,castAccepted=true,issued=false,partyCombat=true,pushAccepted=true;
static bool targetValid=true,openerAvailable=true,preparedAllowed=true;
static float spellMaximum=30,spellMinimum=5;
static Unit*castTarget=nullptr;static std::string castName,lastReply;
static int castCalls=0,recorded=0,replies=0,starts=0,requests=0,pickups=0,ordinaryAttacks=0,foodStops=0;
struct PositionEntry{bool set=false;void Set(float,float,float,uint32){set=true;}bool isSet()const{return set;}void Reset(){set=false;}};
using PositionMap=std::map<std::string,PositionEntry>;static PositionMap positions;
namespace ai{using ::PositionEntry;using ::PositionMap;}
struct Context{struct Value{PositionMap&Get(){return positions;}};template<class T>Value*GetValue(char const*){static Value v;return &v;}};
static Context contextInstance;
#define BOT_TEXT(s) s
std::vector<std::string> split(std::string const&s,char delimiter){std::vector<std::string>v;std::istringstream in(s);std::string token;while(std::getline(in,token,delimiter))v.push_back(token);return v;}
#define AI_VALUE(type,name) positions
struct PlayerbotAI
{
    Player*bot=nullptr;Player*master=nullptr;bool stay=false;int unmounts=0,combatStarts=0;
    Player*GetBot()const{return bot;}Player*GetMaster()const{return master;}int GetState()const{return 0;}
    bool HasStrategy(char const*,int)const{return stay;}bool SkillIssuedThisTick()const{return issued;}
    bool CanCastSpell(uint32,Unit*,int){return canCast;}
    static bool IsTank(Player*p){return p&&p->tank;}static bool IsHeal(Player*p){return p&&p->healer;}
    static void RecordSpellCast(ObjectGuid,uint32){++recorded;}
    Unit*GetUnit(ObjectGuid guid){auto it=bot->map->units.find(guid);return it==bot->map->units.end()?nullptr:it->second;}
    void TellPlayerNoFacing(Player*,std::string const&text,PlayerbotSecurityLevel=PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,bool=true,bool=false)
    {++replies;lastReply=text;}
    void Unmount(){++unmounts;}void OnCombatStarted(){++combatStarts;}void StopMoving(){}
    bool GetSpellRange(std::string const&,float*maximum,float*minimum=nullptr,Unit* =nullptr)
    {if(maximum)*maximum=spellMaximum;if(minimum)*minimum=spellMinimum;return openerAvailable;}
    bool HasSpell(std::string const&){return openerAvailable;}void TracePullAdmission(char const*){}
    bool DoSpecificAction(std::string const&,Event&,bool);
    void ProcessQueued(ChatCommandHolder);
    Unit*GetCreature(ObjectGuid guid){return GetUnit(guid);}
    Context*GetAiObjectContext(){return &contextInstance;}
    void TellPlayer(Player*p,std::string const&s){TellPlayerNoFacing(p,s);}void TellPlayer(Player*p,std::ostringstream const&s){TellPlayer(p,s.str());}
};
struct Logger{template<class...T>void outError(char const*,T...) {}}sLog;
// INSERT_EVENT
// INSERT_CHAT_HOLDER
ObjectGuid ai::Event::getObject(){return {};}
struct PullStrategy
{
    enum class OpeningMode{Automatic,Ranged,Push};enum{TRACE_START_ACTION};
    bool returning=false,pending=false,failure=false,refresh=true,started=false;Unit*target=nullptr;Player*requester=nullptr;
    OpeningMode mode=OpeningMode::Automatic;int requestCount=0,clearCount=0;
    static std::map<PlayerbotAI*,PullStrategy>states;static PullStrategy*Get(PlayerbotAI*ai){return &states[ai];}
    bool IsPlayerPullback()const{return returning;}
    void AllowManualPull(Unit*t,Player*p,OpeningMode m){ClearManualPull();target=t;requester=p;mode=m;}
    void RequestPull(Unit*t){++requests;++requestCount;target=t;pending=true;}
    void ClearManualPull(){++clearCount;target=nullptr;requester=nullptr;pending=false;mode=OpeningMode::Automatic;}
    std::string GetSpellName()const{return "shoot";}std::string GetPreActionName()const{return "";}
    OpeningMode GetOpeningMode()const{return mode;}bool HasTarget()const{return target!=nullptr;}
    Unit*GetTarget()const{return target;}float GetRange()const{return 30;}bool IsCloseBossPull(Unit* =nullptr)const{return false;}
    bool IsPlayerRangedPullTarget(Unit*t)const{return requester&&target==t&&mode==OpeningMode::Ranged;}
    bool IsPlayerPushTarget(Unit*t)const{return requester&&target==t&&mode==OpeningMode::Push;}
    bool IsPullPendingToStart()const{return pending;}bool HasPendingManualPull()const{return pending&&requester;}
    bool HasPendingPlayerOpening()const{return HasPendingManualPull()&&mode!=OpeningMode::Automatic;}
    bool CanDoPullAction(Unit*)const{return true;}void BeginFeedback(Player*,Unit*){}std::string TakeFeedback(){return "";}
    void RecordPlayerPullbackPath(){}bool RefreshManualPullOpener(){return refresh;}
    void RequestPlayerPullback(){returning=true;}
    bool HasPullStarted()const{return started;}void OnPullStarted(){started=true;pending=false;}
    char const*GetManualPullFailure()const{return failure?"failure":nullptr;}
    bool HasSavedPetReactState()const{return false;}void SetPetReactState(int){}void TracePull(int,Unit*,bool,int){}
};
std::map<PlayerbotAI*,PullStrategy>PullStrategy::states;
struct PullEndAction{PlayerbotAI*ai;explicit PullEndAction(PlayerbotAI*p):ai(p){}void Execute(Event&){PullStrategy::Get(ai)->ClearManualPull();}};
struct AttackAction{AttackAction(PlayerbotAI*,char const*){}void MakeVerbose(bool){}bool AttackOrdered(Player*,Unit*){++ordinaryAttacks;return true;}};
struct PullRequestAction
{
    PlayerbotAI*ai;Player*bot;Unit*requested;PullRequestAction(PlayerbotAI*p,Unit*t):ai(p),bot(p->bot),requested(t){}
    Player*GetMaster(){return ai->master;}Unit*GetTarget(Event&);bool Execute(Event&);
};
struct PositionAction
{
    PlayerbotAI*ai;Player*bot;Context*context=&contextInstance;explicit PositionAction(PlayerbotAI*p):ai(p),bot(p->bot){}
    Player*GetMaster(){return ai->master;}bool Execute(Event&);
};
namespace ai{using ::PositionAction;}
void TellPosition(PlayerbotAI*,Player*,std::string,PositionEntry){}
struct ReachPullAction{PlayerbotAI*ai;Player*bot;explicit ReachPullAction(PlayerbotAI*p):ai(p),bot(p->bot){}bool isUseful();};
struct PullStartAction
{
    PlayerbotAI*ai;Player*bot;int duration=0;explicit PullStartAction(PlayerbotAI*p):ai(p),bot(p->bot){}
    Player*GetMaster(){return ai->master;}void SetDuration(int d){duration=d;}bool Execute(Event&);
};
struct Config{float reactDistance=60;int reactDelay=100;}sPlayerbotAIConfig;
struct PossibleTargetsValue{static bool IsValid(Unit*,Player*,bool,bool){return targetValid;}};
struct AttackersValue{static bool IsValid(Unit*,Player*,void*,bool,bool=true){return targetValid;}};
struct PossibleAttackTargetsValue
{
    static bool IsPossibleTarget(Unit*,Player*,float,bool){return targetValid;}
    static bool CanReachTarget(Unit*,Player*){return true;}
};
void ClearStalePartyCombat(Player*){}bool IsTankCombatPickup(PlayerbotAI*){return partyCombat;}
bool ExecuteTankCombatPickup(PlayerbotAI*,Unit*,Player*){++pickups;return true;}
namespace ai{void StopFoodDrink(Player*){++foodStops;}}
namespace ai{void SyncAssignedPullback(PlayerbotAI*);}
namespace ai::tankpullhealer
{
struct Selection{Player*healer=nullptr;bool sharedHealer=false;};static Selection selection;
Selection Select(Player*,Player*){return selection;}
}
namespace ai::akilzon
{
Player*assigned=nullptr;bool GauntletActive(Player*){return false;}Player*GauntletAssignedTank(Player*,Unit*){return assigned;}
Player*GauntletTank(Player*){return nullptr;}void*GauntletConsecration(Player*){return nullptr;}bool InsideConsecration(Unit*,void*){return false;}
}
namespace ai::dungeonroute
{
struct State
{
    ObjectGuid combatPushTarget,manualPullbackOwner;uint32 manualPullbackUntil=0,manualPullbackMap=0,manualPullbackInstance=0,manualPullbackMoveAt=0;
    bool manualPullbackSet=false;float manualPullbackX=0,manualPullbackY=0,manualPullbackZ=0,manualPullbackRadius=4;
    std::vector<ObjectGuid>manualPullbackHeld;
};static std::map<Player*,State>states;
State&StateOf(Player*p){return states[p];}
}
// INSERT_ORDERS
namespace tanksplit
{
constexpr float kPeerRange=45,kMinimumThreatLead=1000;constexpr int kOverload=2;
bool UsableTank(Player*p){return p&&p->alive&&p->world&&p->tank;}
float ThreatLead(Unit const&mob,Unit const&){return mob.lead;}
bool HasSecuredMob(Unit const&mob,Unit const&tank,float lead){return mob.victim==&tank&&lead>=1000;}
Player*HeldByPeer(Player*bot,Unit*mob){Player*p=dynamic_cast<Player*>(mob->victim);return p!=bot&&UsableTank(p)?p:nullptr;}
int HeldCount(Player*,Player*tank){return int(tank->attackers.size());}bool HasPeerTankNear(Player*){return true;}
void LogSplit(Player*,Unit*,char const*,Player*){}
// INSERT_PLAN
}
namespace ai::dpsfsm
{
enum class TankKind{WarriorProt,Bear,PaladinProt};
struct BotMem
{
    int castCount=0,tankTauntRd=0,tankTauntRdHelp=0;char const*tankLastTauntSrc="";
    bool castThisTick=false;uint32 lastCastId=0;std::map<uint32,time_t>lastOk;
};
struct Snapshot{Player*bot=nullptr;Unit*target=nullptr;};uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 17;}
void TankFocusTarget(PlayerbotAI*,BotMem*,Snapshot&s,Unit*target){s.target=target;s.bot->victim=target;}
bool Ready(Player*,uint32){return ready;}
SpellCastResult FsmCast(Player*,char const*,Unit*target,uint32,uint32)
{++castCalls;castTarget=target;return castAccepted?SPELL_CAST_OK:SPELL_FAILED_IMMUNE;}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const*name,Unit*target)
{castName=name;castTarget=target;++castCalls;return castAccepted;}
bool StartCombatPush(PlayerbotAI*ai,Unit*target,Player*)
{++starts;if(pushAccepted)dungeonroute::StateOf(ai->bot).combatPushTarget=target->guid;return pushAccepted;}
void CancelCombatPush(PlayerbotAI*ai){dungeonroute::StateOf(ai->bot).combatPushTarget={};}
bool CanRequestPreparedPull(PlayerbotAI*,Unit*){return preparedAllowed;}

// INSERT_TAUNT
}
using namespace ai;
template<class T>void AiSetValue(Context*,char const*,T){}
using dpsfsm::TankFocusTarget;
// INSERT_COMMAND
// INSERT_REQUEST
// INSERT_GET_TARGET
// INSERT_POSITION
// INSERT_SYNC_RETURN
// INSERT_REACH_USEFUL
// INSERT_START
// INSERT_PRODUCTIONAPPROACHGUARD
// INSERT_PRODUCTIONCHASEGUARD
// INSERT_FSM_GUARD
// INSERT_QUEUE_PROCESS
static Map world,elsewhere;static Group group,otherGroup;
static Player war,pal,requester,healer;static PlayerbotAI warAI,palAI;
static Unit mobs[8];static int checks=0,failures=0,forwards=0;static ObjectGuid switchSelection;
bool PlayerbotAI::DoSpecificAction(std::string const&name,Event&e,bool)
{
    if(name=="pull my target"||name=="pull rti target")
    {
        ++forwards;if(switchSelection)master->selection=switchSelection;
        PullRequestAction action(this,nullptr);return action.Execute(e);
    }
    if(name=="position"){PositionAction action(this);return action.Execute(e);}
    return true;
}
void check(bool ok,char const*name){++checks;if(!ok){++failures;std::cout<<"FAIL "<<name<<'\n';}}
void reset()
{
    world=Map();elsewhere=Map();group=Group();otherGroup=Group();otherGroup.id=2;
    war=Player();pal=Player();requester=Player();healer=Player();warAI=PlayerbotAI();palAI=PlayerbotAI();
    war.guid={1};pal.guid={2};requester.guid={9};healer.guid={8};pal.cls=CLASS_PALADIN;
    requester.real=true;requester.tank=false;healer.tank=false;healer.healer=true;
    warAI.bot=&war;palAI.bot=&pal;warAI.master=palAI.master=&requester;war.ai=&warAI;pal.ai=&palAI;
    ObjectAccessor::players.clear();
    for(Player*p:{&war,&pal,&requester,&healer}){p->group=&group;p->map=&world;world.players[p->guid]=p;world.units[p->guid]=p;ObjectAccessor::players[p->guid]=p;}
    for(int i=0;i<8;++i){mobs[i]=Unit();mobs[i].guid={uint32(20+i)};mobs[i].map=&world;mobs[i].x=30;world.units[mobs[i].guid]=&mobs[i];}
    requester.selection=mobs[0].guid;group.refs[0]={&war,&group.refs[1]};group.refs[1]={&pal,nullptr};
    tankorders::Orders().clear();tankorders::Rallies().clear();tanksplit::PullPlans().clear();
    dungeonroute::states.clear();PullStrategy::states.clear();positions.clear();tankpullhealer::selection={};akilzon::assigned=nullptr;
    starts=replies=castCalls=recorded=requests=pickups=ordinaryAttacks=foodStops=forwards=0;
    ready=canCast=castAccepted=pushAccepted=targetValid=openerAvailable=preparedAllowed=true;partyCombat=false;
    spellMaximum=30;spellMinimum=5;now=100;issued=false;switchSelection={};lastReply.clear();castName.clear();castTarget=nullptr;
}
void held(Unit&mob,Player&player)
{war.attackers.erase(&mob);pal.attackers.erase(&mob);healer.attackers.erase(&mob);mob.victim=&player;player.attackers.insert(&mob);}
bool request(PlayerbotAI&ai,Event&e){PullRequestAction action(&ai,nullptr);return action.Execute(e);}
bool request(PlayerbotAI&ai,int target=0,char const*source="pull")
{requester.selection=mobs[target].guid;Event event(source,"",&requester);return request(ai,event);}
bool position(PlayerbotAI&ai,char const*param="pullback")
{Event event("position",param,&requester);PositionAction action(&ai);return action.Execute(event);}
bool pending(PlayerbotAI&ai,Unit*target)
{auto*p=PullStrategy::Get(&ai);return p->GetTarget()==target&&p->HasPendingPlayerOpening()&&p->mode==PullStrategy::OpeningMode::Ranged;}
tankorders::Assignment assign(int target=0,char const*kind="pull",bool returning=false)
{return tankorders::Assign(&war,&requester,mobs[target].guid,kind,returning);}
std::size_t countOrders(){auto it=tankorders::Orders().find(group.id);return it==tankorders::Orders().end()?0:it->second.size();}
int main()
{
    using dpsfsm::TankKind;
    for(bool reverse:{false,true})for(bool combatAfterFirst:{false,true})
    {
        reset();if(reverse){group.refs[0]={&pal,&group.refs[1]};group.refs[1]={&war,nullptr};}
        Event first("pull","",&requester),second=first;
        check(request(reverse?palAI:warAI,first),"first broadcast accepted");
        if(combatAfterFirst){held(mobs[0],war);war.combat=partyCombat=true;}
        check(request(reverse?warAI:palAI,second),"second broadcast acknowledged after changed combat state");
        check(requests==1&&starts==0&&pickups==0&&ordinaryAttacks==0,"broadcast starts exactly one ranged opener");
        check(pending(warAI,&mobs[0])&&!PullStrategy::Get(&palAI)->HasPendingManualPull(),"stable single owner independent of delivery and group order");
        check(countOrders()==1&&tankorders::Owner(&pal,&mobs[0])==&war,"broadcast records exactly one shared ownership");
        pal.victim=&mobs[0];
        check(!ProductionApproachGuard(&pal,&mobs[0])&&!ProductionChaseGuard(&pal,&mobs[0]),"nonowner production approach and chase guards reject target");
        check(pal.victim==nullptr&&pal.attackStops==1&&pal.motion.combatStops==1,
            "nonowner chase guard stops existing peer-wave attack and combat movement");
        check(ProductionApproachGuard(&war,&mobs[0])&&ProductionChaseGuard(&war,&mobs[0]),"owner production movement guards admit target");
        check(war.attackStops==0&&war.motion.combatStops==0,"owner movement gate preserves existing attack and movement");
    }
    reset();held(mobs[4],war);check(request(palAI),"loaded and idle tanks accept one command");
    check(pending(palAI,&mobs[0])&&!PullStrategy::Get(&warAI)->HasPendingManualPull()&&starts==0,"idle tank opens and loaded tank is not given carry order");
    reset();held(mobs[4],war);held(mobs[5],pal);partyCombat=true;war.combat=pal.combat=true;
    check(request(palAI)&&requests==1&&starts==0,"both loaded tanks still allocate exactly one ranged opening");
    reset();request(warAI);held(mobs[0],war);held(mobs[4],war);held(mobs[5],war);
    check(tankorders::Owner(&pal,&mobs[4])==&war&&!tanksplit::Decide(&pal,&mobs[4]).take,
        "single ordered wave adds cannot be stolen by idle peer load balancing");
    reset();switchSelection=mobs[1].guid;check(request(palAI),"nonowner delivery forwards to selected owner");
    check(requester.selection==mobs[1].guid&&pending(warAI,&mobs[0]),"forwarded command retains original target when selection changes");
    for(std::string command:{"pull","pullback","position pullback"})for(bool reverse:{false,true})
    {
        reset();ChatCommandHolder first(command,&requester),second(first);requester.selection=mobs[1].guid;
        (reverse?palAI:warAI).ProcessQueued(first);requester.selection=mobs[2].guid;
        (reverse?warAI:palAI).ProcessQueued(second);
        check(requests==1&&countOrders()==1&&pending(warAI,&mobs[0]),"queued broadcast retains original target after selection changes");
        check(!PullStrategy::Get(&palAI)->HasPendingManualPull(),"queued target changes cannot create a second tank order");
        reset();requester.selection={};ChatCommandHolder empty(command,&requester);requester.selection=mobs[1].guid;
        warAI.ProcessQueued(empty);
        check(requests==0&&(!countOrders()||!tankorders::Orders()[group.id].front().target),"queued empty selection never acquires a later selected enemy");
    }
    reset();request(warAI);pal.victim=&mobs[0];Unit*stale=&mobs[0];
    ProductionFsmGuard(&pal,stale);
    check(!stale&&!pal.victim&&pal.attackStops==1&&pal.motion.combatStops==1,"real tank FSM clears in-flight peer-owned target and combat chase");
    reset();request(warAI);held(mobs[4],pal);pal.victim=&mobs[0];stale=&mobs[0];
    ProductionFsmGuard(&pal,stale);
    check(stale==&mobs[4]&&pal.victim==&mobs[4],"real tank FSM switches back to its own held mob after rejecting peer target");
    reset();requester.x=6;requester.y=2;requester.z=1;
    check(request(palAI),"first target routed to first tank");
    check(!tankorders::HasActiveReturn(&war)&&!tankorders::ShouldReturn(&war),"single ordinary pull does not force return");
    requester.x=15;requester.y=7;requester.z=2;check(request(warAI,1),"second target accepted while first opener pending");
    check(pending(warAI,&mobs[0])&&pending(palAI,&mobs[1])&&requests==2&&starts==0,"second target is assigned to second tank");
    check(tankorders::Owner(&pal,&mobs[0])==&war&&tankorders::Owner(&war,&mobs[1])==&pal&&countOrders()==2,"two targets retain independent ownership");
    auto rally=tankorders::GetRally(&pal);
    check(rally.set&&rally.x==6&&rally.y==2&&rally.z==1,"two pulls retain first command rally after requester moves");
    check(tankorders::ShouldReturn(&war)&&tankorders::ShouldReturn(&pal),"second ordinary pull promotes both orders to shared return");
    SyncAssignedPullback(&warAI);SyncAssignedPullback(&palAI);
    check(PullStrategy::Get(&warAI)->IsPlayerPullback()&&PullStrategy::Get(&palAI)->IsPlayerPullback(),"real return sync activates both assigned pullbacks");
    auto&a=dungeonroute::StateOf(&war);auto&b=dungeonroute::StateOf(&pal);
    check(a.manualPullbackX==6&&b.manualPullbackX==6&&a.manualPullbackY==2&&b.manualPullbackY==2
        &&a.manualPullbackZ==1&&b.manualPullbackZ==1&&a.manualPullbackRadius==b.manualPullbackRadius,"real return sync initializes same XYZ and radius for both tanks");
    held(mobs[4],war);held(mobs[5],pal);
    check(tanksplit::PullOwner(&pal,&mobs[4])==&war&&tanksplit::PullOwner(&war,&mobs[5])==&pal,"returning packs follow their assigned tanks");
    check(!tanksplit::Decide(&pal,&mobs[0]).take&&!tanksplit::AllowsPullAttack(&pal,&mobs[0]),"nonowner cannot select or attack assigned wave");
    check(tanksplit::AllowsPullAttack(&healer,&mobs[0]),"non-tank damage unchanged by tank orders");
    held(mobs[0],healer);
    check(!tankorders::Owner(&pal,&mobs[0])&&tanksplit::Decide(&pal,&mobs[0]).take,"actual threat on non-tank teammate remains rescuable");
    check(ProductionApproachGuard(&pal,&mobs[0])&&ProductionChaseGuard(&pal,&mobs[0]),"real movement ownership guards admit teammate rescue");
    mobs[0].victim=nullptr;war.attackers.erase(&mobs[0]);mobs[0].alive=false;
    check(!tankorders::Owner(&war,&mobs[0])&&countOrders()==1&&tankorders::Owner(&war,&mobs[1])==&pal,"dead target releases only its own order");
    tankorders::Cancel(&war);check(countOrders()==1,"cancel other tank cannot remove peer order");
    tankorders::Cancel(&pal);check(countOrders()==0&&!tankorders::GetRally(&war).set,"last cancellation clears automatic rally");
    reset();assign();war.group=&otherGroup;
    check(!tankorders::Owner(&pal,&mobs[0])&&countOrders()==0,"owner leaving group releases stale order");
    reset();assign();requester.group=&otherGroup;check(!tankorders::Owner(&pal,&mobs[0]),"requester leaving group releases order");
    reset();assign();war.teleport=true;check(!tankorders::Owner(&pal,&mobs[0]),"teleport releases order without resolving target on old map");
    reset();assign();war.alive=false;check(!tankorders::Owner(&pal,&mobs[0]),"owner death releases order");
    reset();assign();now+=45000;check(!tankorders::Owner(&pal,&mobs[0])&&countOrders()==0,"order expires at forty-five seconds");
    reset();assign();tankorders::Release(&pal,mobs[0].guid);check(tankorders::Owner(&pal,&mobs[0])==&war,"release requires matching owner");
    tankorders::Release(&war,mobs[1].guid);check(countOrders()==1,"release requires matching target");
    tankorders::Release(&war,mobs[0].guid);check(countOrders()==0,"exact owner target release succeeds");
    reset();requester.x=2;request(warAI);held(mobs[0],war);war.x=20;war.combat=partyCombat=true;
    PullStrategy::Get(&warAI)->ClearManualPull();now+=600;requester.x=7;
    check(request(palAI,1),"second pull accepted after first tank completed opening");
    SyncAssignedPullback(&warAI);SyncAssignedPullback(&palAI);
    check(dungeonroute::StateOf(&war).manualPullbackUntil!=0&&dungeonroute::StateOf(&war).manualPullbackX==2
        &&dungeonroute::StateOf(&pal).manualPullbackX==2,"holding first tank and second opener return to same rally");
    check(requests==2&&starts==0,"holding first tank return does not create third opening or holder push");
    check(tankorders::HasActiveReturn(&war)&&!tankorders::ShouldReturn(&war)
        &&tankorders::HasActiveReturn(&pal)&&!tankorders::ShouldReturn(&pal),"return initialization is consumed once while ownership remains active");
    dungeonroute::StateOf(&war).manualPullbackUntil=0;now+=500;SyncAssignedPullback(&warAI);
    check(dungeonroute::StateOf(&war).manualPullbackUntil==0,"completed holding return is not restarted next tick");
    for(int mode=0;mode<6;++mode)
    {
        reset();
        for(PlayerbotAI*ai:{&warAI,&palAI})
        {
            if(mode==0){auto*p=PullStrategy::Get(ai);p->requester=&requester;p->pending=true;}
            if(mode==1)dungeonroute::StateOf(ai->bot).manualPullbackUntil=now+5000;
            if(mode==2)dungeonroute::StateOf(ai->bot).combatPushTarget=mobs[5].guid;
            if(mode==4){auto*p=PullStrategy::Get(ai);p->mode=PullStrategy::OpeningMode::Ranged;p->target=&mobs[5];}
            if(mode==5)PullStrategy::Get(ai)->returning=true;
        }
        if(mode==3){assign(4,"reservation-a");assign(5,"reservation-b");}
        check(!assign().tank,"both busy tanks reject a new allocation");
    }
    reset();war.stunned=true;palAI.stay=true;check(!assign().tank,"stunned or stay tanks are not allocated");
    reset();war.real=true;pal.x=61;check(!assign().tank,"real or distant tanks are not allocated");
    reset();requester.group=&otherGroup;check(!assign().tank,"unrelated requester cannot allocate tanks");
    reset();requester.x=3;tankorders::SetRally(&war,&requester,7);requester.x=12;
    assign(0,"pullback",true);rally=tankorders::GetRally(&war);
    check(rally.set&&rally.x==3&&rally.radius==7,"configured rally is retained for new return");
    tankorders::Cancel(&war);check(tankorders::GetRally(&war).set,"configured rally survives last order cancellation");
    for(int invalid=0;invalid<4;++invalid)
    {
        reset();tankorders::SetRally(&war,&requester,7);
        if(invalid==0)requester.alive=false;
        if(invalid==1)requester.group=&otherGroup;
        if(invalid==2)requester.mapId=2;
        if(invalid==3)requester.teleport=true;
        check(!tankorders::GetRally(&war).set,"configured rally without orders is pruned when requester leaves context");
    }
    reset();warAI.master=palAI.master=&healer;requester.x=4;
    check(request(warAI)&&request(palAI,1),"group leader can order tanks owned by another master");
    check(tankorders::Requester(&war)==&requester&&tankorders::Requester(&pal)==&requester,"return orders retain actual leader requester");
    SyncAssignedPullback(&warAI);SyncAssignedPullback(&palAI);
    check(dungeonroute::StateOf(&war).manualPullbackOwner==requester.guid
        &&dungeonroute::StateOf(&pal).manualPullbackOwner==requester.guid,"real return sync uses issuer rather than tank master");
    reset();auto first=assign();auto stamp=tankorders::Orders()[group.id].front().at;now+=600;requester.x=10;
    auto repeat=assign();check(first.fresh&&!repeat.fresh&&repeat.tank==first.tank&&countOrders()==1,"exact duplicate is idempotent after reservation window");
    check(tankorders::Orders()[group.id].front().at==stamp,"duplicate does not extend order lease");
    auto upgrade=assign(0,"pullback",true);check(upgrade.tank==first.tank&&upgrade.fresh&&tankorders::ShouldReturn(first.tank),"pullback upgrade stays with existing target owner");
    for(bool reverse:{false,true})for(bool fighting:{false,true})
    {
        reset();requester.x=4;if(fighting){war.combat=pal.combat=partyCombat=true;held(mobs[4],war);held(mobs[5],pal);}
        Event firstEvent("position","pullback",&requester),secondEvent=firstEvent;
        PositionAction firstAction(reverse?&palAI:&warAI),secondAction(reverse?&warAI:&palAI);
        check(firstAction.Execute(firstEvent)&&secondAction.Execute(secondEvent),"pullback broadcast acknowledged in either order and combat state");
        check(requests==1&&starts==0&&pending(warAI,&mobs[0])&&!PullStrategy::Get(&palAI)->HasPendingManualPull(),"pullback broadcast starts one ranged opener only");
        check(PullStrategy::Get(&warAI)->IsPlayerPullback()&&!PullStrategy::Get(&palAI)->IsPlayerPullback(),"only assigned tank receives return intent");
        check(tankorders::HasActiveReturn(&war)&&tankorders::Requester(&war)==&requester
            &&!tankorders::Requester(&pal)&&tankorders::GetRally(&war).x==4,"first pullback immediately uses one shared return order");
    }
    reset();assign();now+=600;war.combat=pal.combat=partyCombat=true;held(mobs[0],war);requester.x=5;
    check(position(palAI),"combat pullback of already held target accepted");
    check(requests==0&&dungeonroute::StateOf(&war).manualPullbackUntil!=0&&dungeonroute::StateOf(&pal).manualPullbackUntil==0,"combat pullback moves only owning tank");
    check(!tankorders::ShouldReturn(&war),"immediate combat return consumes shared return initialization");
    dungeonroute::StateOf(&war).manualPullbackUntil=0;SyncAssignedPullback(&warAI);
    check(!dungeonroute::StateOf(&war).manualPullbackUntil,"completed immediate combat return is not restarted by sync");
    reset();tankorders::SetRally(&war,&requester,4);
    check(!position(warAI,"pullback go")&&countOrders()==0,"out-of-combat go failure releases its allocation");
    held(mobs[0],war);war.combat=partyCombat=true;
    check(position(palAI,"pullback go")&&dungeonroute::StateOf(&war).manualPullbackUntil!=0
        &&dungeonroute::StateOf(&pal).manualPullbackUntil==0,
        "combat go retry assigns held combat tank instead of idle peer");
    check(!tankorders::ShouldReturn(&war),"successful go consumes shared return initialization");
    dungeonroute::StateOf(&war).manualPullbackUntil=0;SyncAssignedPullback(&warAI);
    check(!dungeonroute::StateOf(&war).manualPullbackUntil,"completed go return is not restarted by sync");
    reset();akilzon::assigned=&pal;
    check(!tanksplit::Decide(&war,&mobs[0]).take&&tanksplit::Decide(&pal,&mobs[0]).take,"gauntlet ownership still precedes ordinary tank balance");
    request(warAI);check(tanksplit::Decide(&war,&mobs[0]).take,"explicit player order overrides gauntlet tank selection");
    reset();tankpullhealer::selection={&healer,false};check(request(warAI),"pull with dedicated healer accepted");
    auto escort=tanksplit::GetPullPlan(&war);
    check(escort.healer==healer.guid&&!escort.sharedHealer&&starts==0,"dedicated healer escort persists without moving second tank");
    check(escort.puller==war.guid&&escort.holder==pal.guid,"dedicated healer escort follows the actual command owner");
    reset();tankpullhealer::selection={&healer,true};request(warAI);
    check(tanksplit::GetPullPlan(&war).sharedHealer&&requests==1&&starts==0,"single healer selection persists without a second tank command");
    reset();held(mobs[0],war);war.combat=partyCombat=true;
    check(position(palAI)&&!requests&&dungeonroute::StateOf(&war).manualPullbackUntil!=0
        &&dungeonroute::StateOf(&pal).manualPullbackUntil==0,"immediate held target chooses actual holder before idle peer without registry");
    reset();group.refs[0].n=nullptr;held(mobs[4],war);partyCombat=true;war.combat=true;preparedAllowed=false;
    check(request(warAI)&&pending(warAI,&mobs[0])&&requests==1&&!starts&&!pickups,"single combat tank retains ranged semantics");
    check(warAI.unmounts==1&&warAI.combatStarts==1&&foodStops==1,"single ranged command starts promptly and stops eating");
    Event event("pull","",&requester);PullStartAction start(&warAI);ReachPullAction reach(&warAI);
    check(start.Execute(event)&&!pickups,"pending ranged start bypasses combat pickup");
    mobs[0].x=29;check(reach.isUseful(),"combat ranged reach above shortened maximum");
    mobs[0].x=28;check(!reach.isUseful(),"exact shortened maximum does not move");
    mobs[0].x=5;check(!reach.isUseful(),"exact minimum does not move");mobs[0].x=4;check(reach.isUseful(),"inside minimum requests movement");
    mobs[0].x=20;war.los=false;check(reach.isUseful(),"LOS obstruction requests movement despite combat");
    war.los=true;check(!reach.isUseful(),"valid ranged band and LOS do not move");
    warAI.stay=true;mobs[0].x=40;check(reach.isUseful(),"explicit pending opener overrides automatic stay");
    war.casting=true;check(!reach.isUseful(),"casting blocks reach");war.casting=false;
    auto*pull=PullStrategy::Get(&warAI);pull->failure=true;check(!reach.isUseful()&&!start.Execute(event),"failed opener cannot restart or move");
    pull->failure=false;pull->mode=PullStrategy::OpeningMode::Automatic;
    check(!reach.isUseful()&&start.Execute(event)&&pickups==1,"automatic opener retains existing combat pickup");
    reset();held(mobs[0],war);dpsfsm::Snapshot snapshot{&pal};dpsfsm::BotMem memory;castAccepted=false;
    check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&mobs[0])&&!recorded,"taunt immunity never records success");
    castAccepted=true;ready=false;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&mobs[0]),"taunt cooldown respected");
    ready=true;pal.gcd=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&mobs[0]),"taunt GCD respected");
    pal.gcd=false;issued=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&mobs[0]),"one skill per tick respected");
    issued=false;check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&mobs[0])&&castTarget==&war,"righteous defense retains friendly victim target");
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::WarriorProt,&mobs[0])&&castName=="taunt","warrior rescue taunt preserved");
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::Bear,&mobs[0])&&castName=="growl","bear rescue growl preserved");
    reset();openerAvailable=false;check(!request(warAI)&&!requests,"unavailable opener cannot enqueue");
    openerAvailable=true;check(request(warAI)&&requests==1,"restored opener can retry same target immediately");
    reset();mobs[0].x=181;check(!request(warAI)&&!requests,"command range admission retained");
    mobs[0].x=30;check(request(warAI)&&requests==1,"corrected distance can retry same target immediately");
    reset();targetValid=false;check(!request(warAI)&&!requests,"hostile target admission retained");
    targetValid=true;check(request(warAI)&&requests==1,"corrected attackability can retry same target immediately");
    std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
