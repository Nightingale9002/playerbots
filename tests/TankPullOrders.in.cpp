#include <algorithm>
#include <atomic>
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
using uint32=std::uint32_t;using uint64=std::uint64_t;using int32=std::int32_t;
struct ObjectGuid
{
    uint32 value=0;
    ObjectGuid()=default;ObjectGuid(uint32 value):value(value){}ObjectGuid(int,uint32 value):value(value){}
    explicit operator bool()const{return value!=0;}bool IsEmpty()const{return value==0;}
    bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}
    bool operator<(ObjectGuid b)const{return value<b.value;}
};
static uint32 now=100;
struct WorldTimer{static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
enum{TYPEID_UNIT=1,TYPEID_PLAYER=2,CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,TRIGGERED_NONE=0,DIST_CALC_NONE=0,
     FORCED_MOVEMENT_RUN=0,UNIT_STAT_FOLLOW=1,UNIT_STAT_CHASE=2,INVENTORY_SLOT_BAG_0=0,EQUIPMENT_SLOT_RANGED=17,REACT_PASSIVE=0};
constexpr int UNIT_STAT_STUNNED=4,CHAT_MSG_WHISPER=0;
constexpr int HIGHGUID_PLAYER=0,NPC_JANALAI=23578;
enum {CHAT_MSG_SAY=1,CHAT_MSG_YELL=2,CHAT_MSG_GUILD=3,CHAT_MSG_PARTY=4,CHAT_MSG_RAID=5,CHAT_MSG_RAID_LEADER=6,
      CHAT_MSG_RAID_WARNING=7,LANG_ADDON=99,LANG_UNIVERSAL=0};
using Team=int;constexpr int TEAM_BOTH_ALLOWED=-1;
constexpr float M_PI_F=3.14159265358979323846f;
enum class MovementOwner{Opening,ManualPull,ManualPullback,Combat};
enum class PlayerbotSecurityLevel{PLAYERBOT_SECURITY_ALLOW_ALL};
class Player;class PlayerbotAI;class ChatCommandHolder;struct Group;struct Map;struct PlayerbotMgr;
namespace ai{class Event;}using ai::Event;
struct WorldPacket{template<class T>WorldPacket&operator<<(T const&){return *this;}};
struct SpellEntry;
struct Unit
{
    ObjectGuid guid;Map*map=nullptr;Unit*victim=nullptr;bool alive=true,world=true,los=true,combat=false;float x=0,y=0,z=0,lead=1000;
    std::set<Unit*>attackers;unsigned combatClears=0;
    std::set<Unit*>const&getAttackers()const{return attackers;}
    void ClearInCombat(){combat=false;++combatClears;}
    uint32 entryId=0,unitMapId=1;bool tauntImmune=false;
    bool IsImmuneToSpellEffect(SpellEntry const*,int,bool){return tauntImmune;}
    uint32 GetEntry()const{return entryId;}uint32 GetMapId()const{return unitMapId;}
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
    Group*group=nullptr;PlayerbotAI*ai=nullptr;MotionMaster motion;
    bool tank=true,healer=false,real=false,teleport=false,gcd=false,casting=false,stunned=false;int cls=CLASS_WARRIOR,attackStops=0;
    ObjectGuid selection;uint32 mapId=1,instanceId=1;
    Group*GetGroup()const{return group;}PlayerbotAI*GetPlayerbotAI()const{return ai;}
    bool isRealPlayer()const{return real;}bool IsBeingTeleported()const{return teleport;}
    Map*GetMap()const{return map;}Map*FindMap()const{return map;}
    uint32 GetMapId()const{return mapId;}uint32 GetInstanceId()const{return instanceId;}int getClass()const{return cls;}
    char const*GetName()const override{return healer?"healer":real?"requester":cls==CLASS_PALADIN?"pal":"war";}
    MotionMaster*GetMotionMaster(){return &motion;}bool HasGCD(void const*)const{return gcd;}
    bool IsFriend(Unit const*u)const{return u&&u->GetTypeId()==TYPEID_PLAYER&&IsInMap(u);}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}void*GetItemByPos(int,int){return this;}
    void clearUnitState(int){}Pet*GetPet(){return nullptr;}void AttackStop(){++attackStops;victim=nullptr;}
    bool hasUnitState(int)const{return stunned;}ObjectGuid GetSelectionGuid()const{return selection;}
    bool IsStunned()const{return stunned;}
    bool CanReachWithMeleeAttack(Unit const*u)const{return u&&GetDistance(u)<=5;}
    PlayerbotMgr*mgr=nullptr;PlayerbotMgr*GetPlayerbotMgr(){return mgr;}uint32 GetGuildId()const{return 1;}Team GetTeam()const{return 0;}
    int GetTypeId()const override{return TYPEID_PLAYER;}bool CanAttack(Unit const*u)const{return u&&!IsFriend(u);}
};
struct GroupReference{Player*p=nullptr;GroupReference*n=nullptr;Player*getSource(){return p;}GroupReference*next(){return n;}};
struct Group
{
    GroupReference refs[3];uint32 id=1;ObjectGuid leader{9};
    GroupReference*GetFirstMember(){return &refs[0];}ObjectGuid GetLeaderGuid()const{return leader;}uint32 GetId()const{return id;}
    bool IsLeader(ObjectGuid guid)const{return guid==leader;}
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
constexpr int EFFECT_INDEX_0=0;
struct SpellTemplate {template<class T>T const* LookupEntry(unsigned id){return id==355?&entry:nullptr;}}sSpellTemplate;
namespace ai::combatcontrol {
// INSERT_TAUNT_IMMUNITY
}
struct Facade{SpellEntry const*LookupSpellInfo(uint32 id){return id?&entry:nullptr;}float GetDistance2d(Unit*a,Unit*b){return a->GetDistance(b);}}sServerFacade;
enum SpellCastResult{SPELL_CAST_OK,SPELL_FAILED_IMMUNE};
static bool ready=true,canCast=true,castAccepted=true,issued=false,partyCombat=true,pushAccepted=true;
static bool targetValid=true,openerAvailable=true,preparedAllowed=true,manualPullSeen=false;
static float spellMaximum=30,spellMinimum=5;
static Unit*castTarget=nullptr;static std::string castName,lastReply;
static int castCalls=0,recorded=0,replies=0,starts=0,requests=0,pickups=0,ordinaryAttacks=0,foodStops=0,kicks=0;
static bool kickoffAccepted=false;
struct PositionEntry{bool set=false;void Set(float,float,float,uint32){set=true;}bool isSet()const{return set;}void Reset(){set=false;}};
using PositionMap=std::map<std::string,PositionEntry>;static PositionMap positions;
namespace ai{using ::PositionEntry;using ::PositionMap;}
struct Context{struct Value{PositionMap&Get(){return positions;}};template<class T>Value*GetValue(char const*){static Value v;return &v;}};
static Context contextInstance;
#define BOT_TEXT(s) s
std::vector<std::string> split(std::string const&s,char delimiter){std::vector<std::string>v;std::istringstream in(s);std::string token;while(std::getline(in,token,delimiter))v.push_back(token);return v;}
void split(std::vector<std::string>&v,std::string const&s,char const*delimiter){v=split(s,*delimiter);}
#define AI_VALUE(type,name) positions
struct PlayerbotAI
{
    Player*bot=nullptr;Player*master=nullptr;bool stay=false;int unmounts=0,combatStarts=0;
    int updateResets=0,kickCount=0;uint64 lastKickId=0,lastEventId=0;uint32 lastKickPart=0,lastEventPart=0;Unit*kickedTarget=nullptr;int kickedMode=-1;
    std::vector<int>kickModes;std::vector<uint32>kickParts;
    void WakeForManualCommand(){++updateResets;}bool IsRealPlayer()const{return bot->real;}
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
    bool DoSpecificAction(std::string const&,Event&,bool=true);
    void ProcessQueued(ChatCommandHolder);
    void HandleCommand(uint32,std::string const&,Player&,uint32=LANG_UNIVERSAL,uint64=0,uint32=0);
    void HandleDo(std::string const&,Player&,uint64,uint32);
    std::queue<ChatCommandHolder>*commands=nullptr;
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
    bool UsesMeleeFallback(Unit* =nullptr)const{return false;}
    bool HasAcceptedPlayerPull()const{return requester&&target;}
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
struct PullAction{PlayerbotAI*ai;explicit PullAction(PlayerbotAI*p):ai(p){}bool Execute(Event&e){++kicks;++ai->kickCount;
    ai->kickedTarget=PullStrategy::Get(ai)->GetTarget();ai->kickedMode=int(PullStrategy::Get(ai)->GetOpeningMode());
    ai->lastKickId=e.getCommandId();ai->lastKickPart=e.getCommandPart();ai->kickModes.push_back(ai->kickedMode);ai->kickParts.push_back(ai->lastKickPart);return kickoffAccepted;}};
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
struct Config{float reactDistance=60;int reactDelay=100;bool enabled=true;std::string commandSeparator=";",commandPrefix;}sPlayerbotAIConfig;
static int legacyCommands=0;static bool legacyAccepted=true;
struct ExternalEventHelper
{
    explicit ExternalEventHelper(Context*){}
    bool ParseChatCommand(std::string const&,Player*){++legacyCommands;return legacyAccepted;}
};
struct PlayerbotHolder{std::string HandleConsoleCmd(Player*,Player*,std::string);};
struct PlayerbotMgr
{
    Player*master=nullptr;std::vector<Player*>bots;Player*GetMaster(){return master;}
    template<class F>void ForEachPlayerbot(F f){for(Player*p:bots)f(p);}
    void HandleCommand(uint32,std::string const&,uint32=LANG_UNIVERSAL,uint64=0,uint32=0);
};
struct Channel{};struct ChannelMgr{Channel*GetChannel(std::string const&,Player*){return nullptr;}};
ChannelMgr*channelMgr(Team){return nullptr;}
struct RandomPlayerbotMgr
{
    std::vector<Player*>bots;template<class F>void ForEachPlayerbot(F f){for(Player*p:bots)f(p);}
    void HandleCommand(uint32,std::string const&,Player&,std::string,Team,uint32=LANG_UNIVERSAL,uint64=0,uint32=0);
}sRandomPlayerbotMgr;
struct WorldSession{Player*_player;Player*GetPlayer(){return _player;}void DispatchGuild(std::string const&);};
struct PossibleTargetsValue{static bool IsValid(Unit*,Player*,bool,bool){return targetValid;}};
struct AttackersValue{static bool IsValid(Unit*,Player*,void*,bool,bool=true){return targetValid;}};
struct PossibleAttackTargetsValue
{
    // [2026-12-06 站长口径] 第五个参数是 manualPull：真人 pull 命令要能拉 idle 的 ignore-threat 目标。
    static bool IsPossibleTarget(Unit*,Player*,float,bool,bool manualPull=false){manualPullSeen=manualPull;return targetValid;}
    static bool CanReachTarget(Unit*,Player*){return true;}
};
// INSERT_COMBAT_HELPERS
bool IsTankCombatPickup(PlayerbotAI*){return partyCombat;}
bool ExecuteTankCombatPickup(PlayerbotAI*,Unit*,Player*){++pickups;return true;}
namespace ai::gruul{bool EntranceReady(Player*,Unit*){return true;}}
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
namespace ai::janalai
{
    struct Tanks{Player* main=nullptr;Player* adds=nullptr;};
// INSERT_JANALAI_TANKS
}
namespace ai::encountergroup
{
    static Unit* target=nullptr;static std::set<Player*> owners;static Player* planned=nullptr;
    bool HasAssignedOwner(Player*,Unit* mob){return mob==target;}
    std::mutex mutex;
    struct Runtime{};struct Plan{bool valid=false;std::map<uint32,uint32> owners;};
    bool Eligible(Player* bot){return bot&&bot->IsInWorld()&&bot->GetMap()&&bot->GetGroup()&&!bot->IsBeingTeleported();}
    Runtime const* Current(Player*){return nullptr;}
    Player* ResolveOwner(Player*,Runtime const&,uint32){return nullptr;}
    bool ReadyPlan(Player* bot,Plan& plan)
    {
        if(!planned)return false;
        plan.valid=true;
        for(auto const& pair:bot->GetMap()->units)plan.owners[pair.second->GetEntry()]=planned->GetGUIDLow();
        return true;
    }
// INSERT_PLANNED_OWNER
    Player* Owner(Player* bot,Unit*){return owners.count(bot)?bot:nullptr;}
    bool AllowsTarget(Player* bot,Unit* mob){return !HasAssignedOwner(bot,mob)||owners.count(bot);}
}
namespace ai::combatmovement
{
struct State
{
    ObjectGuid combatPushTarget,manualPullbackOwner;uint32 manualPullbackUntil=0,manualPullbackMap=0,manualPullbackInstance=0,manualPullbackMoveAt=0;
    bool manualPullbackSet=false;float manualPullbackX=0,manualPullbackY=0,manualPullbackZ=0,manualPullbackRadius=4;
    float manualPullbackStopX=0,manualPullbackStopY=0,manualPullbackStopZ=0;uint32 manualPullbackSettleTicks=0;
    std::vector<ObjectGuid>manualPullbackHeld;
    bool manualPullbackRecovering=false;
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
{++starts;if(pushAccepted)ai::combatmovement::StateOf(ai->bot).combatPushTarget=target->guid;return pushAccepted;}
void CancelCombatPush(PlayerbotAI*ai){ai::combatmovement::StateOf(ai->bot).combatPushTarget={};}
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
bool ExecutePullLeaf(PlayerbotAI* ai, std::string const& name, Event& event)
{ return ai->DoSpecificAction(name, event, true); }
// INSERT_START
// INSERT_PRODUCTIONAPPROACHGUARD
// INSERT_FSM_GUARD
// INSERT_QUEUE_PROCESS
// INSERT_CHAT_CHAIN
// INSERT_CONSOLE_COMMAND
static Map world,elsewhere;static Group group,otherGroup;
static Player war,pal,requester,healer;static PlayerbotAI warAI,palAI;
static Unit mobs[8];static int checks=0,failures=0,forwards=0;static ObjectGuid switchSelection;
static std::queue<ChatCommandHolder>warCommands,palCommands;
static PlayerbotMgr manager;
bool PlayerbotAI::DoSpecificAction(std::string const&name,Event&e,bool)
{
    lastEventId=e.getCommandId();lastEventPart=e.getCommandPart();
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
    tankorders::Orders().clear();tankorders::Rallies().clear();tankorders::Claims().clear();tanksplit::PullPlans().clear();
    ai::combatmovement::states.clear();PullStrategy::states.clear();positions.clear();tankpullhealer::selection={};akilzon::assigned=nullptr;
    encountergroup::target=nullptr;encountergroup::owners.clear();encountergroup::planned=nullptr;
    starts=replies=castCalls=recorded=requests=pickups=ordinaryAttacks=foodStops=forwards=0;
    ready=canCast=castAccepted=pushAccepted=targetValid=openerAvailable=preparedAllowed=true;partyCombat=false;
    spellMaximum=30;spellMinimum=5;now=100;issued=false;switchSelection={};lastReply.clear();castName.clear();castTarget=nullptr;
    kicks=0;kickoffAccepted=false;warCommands={};palCommands={};warAI.commands=&warCommands;palAI.commands=&palCommands;
    manager=PlayerbotMgr{};manager.master=&requester;manager.bots={&war,&pal};requester.mgr=&manager;sRandomPlayerbotMgr.bots={&war,&pal};
    legacyCommands=0;legacyAccepted=true;sPlayerbotAIConfig.commandPrefix.clear();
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
{return tankorders::Assign(&war,&requester,mobs[target].guid,kind,Event::NextCommandId(),0,returning);}
std::size_t countOrders(){auto it=tankorders::Orders().find(group.id);return it==tankorders::Orders().end()?0:it->second.size();}
void drain(PlayerbotAI&ai){while(!ai.commands->empty()){ChatCommandHolder holder=ai.commands->front();ai.commands->pop();ai.ProcessQueued(holder);}}
void drainBoth(bool reverse=false){drain(reverse?palAI:warAI);drain(reverse?warAI:palAI);}
int main()
{
    for(char const*verb:{"pull","push"})
        for(int outcome=0;outcome<4;++outcome)
        {
            reset();war.combat=pal.combat=requester.combat=true;
            group.refs[1].n=&group.refs[2];group.refs[2]={&requester,nullptr};
            // Real core combat can have only threat references or an active timer,
            // with no melee victim/attacker links. Command admission must preserve it.
            if(outcome==1)mobs[0].combat=true;
            if(outcome==2)mobs[0].x=1000;
            if(outcome==3)targetValid=false;
            request(warAI,0,verb);
            check(war.combat&&pal.combat&&requester.combat
                &&!war.combatClears&&!pal.combatClears&&!requester.combatClears,
                "pull and push preserve tank party and human combat on acceptance pickup or rejection");
        }
    using Mode=PullStrategy::OpeningMode;
    PlayerbotHolder holder;
    for(std::string const prefix:{std::string(),std::string("!")})
        for(char const*verb:{"pull","push","pull rti","push rti"})
        {
            reset();sPlayerbotAIConfig.commandPrefix=prefix;
            auto reply=holder.HandleConsoleCmd(&war,&requester,verb);
            check(!reply.empty()&&warCommands.size()==1&&!legacyCommands&&!kicks,
                "console opening queues native command without relying on blocked legacy engine");
            requester.selection=mobs[1].guid;drain(warAI);
            bool marked=std::string(verb).find("rti")!=std::string::npos;
            check(kicks==1&&warAI.kickedTarget==&mobs[marked?1:0]
                &&warAI.kickedMode==int(std::string(verb).find("push")==0?Mode::Push:Mode::Ranged),
                "console opening executes exactly once on owner update and preserves target rules and mode");
        }
    reset();holder.HandleConsoleCmd(&war,&requester,"pulling");
    check(legacyCommands==1&&warCommands.empty(),"non-opening console command retains legacy parser");
    reset();holder.HandleConsoleCmd(&war,nullptr,"pull");
    check(legacyCommands==1&&warCommands.empty(),"console without a player requester retains legacy semantics");
    reset();legacyAccepted=false;
    check(holder.HandleConsoleCmd(&war,&requester,"follow")=="command failed"&&legacyCommands==1,
        "legacy console parse rejection remains visible");
    reset();check(holder.HandleConsoleCmd(nullptr,&requester,"pull")=="do requires a bot",
        "console opening rejects missing bot");
    war.ai=nullptr;check(holder.HandleConsoleCmd(&war,&requester,"pull")=="Bot has no AI",
        "console opening rejects missing AI");
    reset();request(warAI);held(mobs[0],war);mobs[0].entryId=19044;mobs[0].unitMapId=565;
    encountergroup::target=&mobs[0];encountergroup::owners={&war,&pal};
    check(tanksplit::Decide(&pal,&mobs[0]).take && tanksplit::AllowsPullAttack(&pal,&mobs[0]),
        "Gruul off tank builds threat despite main tank manual pull order");
    check(tanksplit::Decide(&war,&mobs[0]).take && tanksplit::AllowsPullAttack(&war,&mobs[0]),
        "Gruul main tank retains shared threat ownership");
    encountergroup::owners.erase(&pal);
    check(!tanksplit::Decide(&pal,&mobs[0]).take && !tanksplit::AllowsPullAttack(&pal,&mobs[0]),
        "Gruul shared ownership does not admit an unassigned tank");
    reset();request(warAI);held(mobs[0],war);
    encountergroup::target=&mobs[0];encountergroup::owners={&war,&pal};
    check(tanksplit::Decide(&pal,&mobs[0]).take && tanksplit::AllowsPullAttack(&pal,&mobs[0]),
        "encounter co-owner supersedes manual opening claim without boss-specific IDs");
    encountergroup::owners={&pal};
    check(!tanksplit::Decide(&war,&mobs[0]).take && !tanksplit::AllowsPullAttack(&war,&mobs[0])
        && tanksplit::Decide(&pal,&mobs[0]).take && tanksplit::AllowsPullAttack(&pal,&mobs[0]),
        "encounter handoff supersedes the old puller in both selection and pursuit");
    Unit* assignedFocus=&mobs[0];ProductionFsmGuard(&war,assignedFocus);
    check(!assignedFocus,"old puller stops combat target after encounter duty handoff");
    assignedFocus=&mobs[0];ProductionFsmGuard(&pal,assignedFocus);
    check(assignedFocus==&mobs[0],"assigned tank retains combat target despite another tank opening");
    for(bool reverse:{false,true})
    {
        reset();war.x=0;pal.x=20;
        encountergroup::target=&mobs[0];encountergroup::planned=&war;
        Event first("pull","",&requester);first.SetPullTarget(mobs[0].guid);first.SetCommandIdentity(Event::NextCommandId());Event second=first;
        check(request(reverse?palAI:warAI,first)&&request(reverse?warAI:palAI,second),"ready main tank accepts either broadcast order");
        check(kicks==1&&warAI.kickCount==1&&!palAI.kickCount,"ready main tank takes precedence over nearer off tank");
        check(tankorders::Owner(&pal,&mobs[0])==&war,"ready main tank owns the opening order");
    }
    reset();war.x=0;pal.x=20;request(warAI);
    encountergroup::target=&mobs[0];encountergroup::planned=&war;
    check(request(palAI)&&warAI.kickCount==1&&palAI.kickCount==1,"new ready duties supersede an old off tank order");
    reset();encountergroup::target=&mobs[0];encountergroup::planned=&war;war.alive=false;
    check(!request(palAI)&&!kicks,"unavailable ready main tank does not silently delegate to off tank");
    // [2026-12-12 站长口径] 玩家主T：议会 18831 的职责坦克是真人时，pull 命令由最近的 bot 坦克
    //   代持，MaulgarOpening 用统一读秒把法师坦先手、猎人误导（接收者=真人）跑起来。真人不进
    //   bot 的拉怪队列，也不接收自动移动/施法；其它遭遇保持"只认职责坦克"的原有语义。
    for(bool reverse:{false,true})
    {
        reset();war.x=0;pal.x=20;war.mapId=pal.mapId=requester.mapId=565;
        mobs[0].entryId=18831;mobs[0].unitMapId=565;encountergroup::planned=&requester;
        Event humanPull("pull","",&requester);humanPull.SetPullTarget(mobs[0].guid);
        humanPull.SetCommandIdentity(Event::NextCommandId());Event humanCopy=humanPull;
        check(request(reverse?palAI:warAI,humanPull)&&request(reverse?warAI:palAI,humanCopy)
            &&palAI.kickCount==1&&!warAI.kickCount&&tankorders::Owner(&war,&mobs[0])==&pal,
            "human main tank council pull is taken by the nearest bot tank");
    }
    reset();war.x=0;pal.x=20;war.mapId=pal.mapId=requester.mapId=565;
    mobs[0].entryId=19044;mobs[0].unitMapId=565;encountergroup::planned=&requester;
    check(!assign().tank&&!countOrders(),"human owner outside the council keeps the no-delegation rule");
    reset();war.x=0;pal.x=20;war.mapId=pal.mapId=requester.mapId=565;
    mobs[0].entryId=18831;mobs[0].unitMapId=565;mobs[0].combat=true;encountergroup::planned=&requester;
    check(!assign().tank,"engaged council target never delegates a fresh opening");
    for(bool reverse:{false,true})
    {
        reset();war.x=0;pal.x=20;encountergroup::planned=&war;
        Event first("pull","",&requester);first.SetPullTarget(mobs[0].guid);first.SetCommandIdentity(Event::NextCommandId());Event second=first;
        check(request(reverse?palAI:warAI,first)&&request(reverse?warAI:palAI,second),"pre-pull ready duties accept either delivery order without combat runtime");
        check(kicks==1&&warAI.kickCount==1&&!palAI.kickCount,"pre-pull ready duties override nearest tank before combat");
        reset();war.cls=CLASS_DRUID;war.x=0;pal.x=20;
        war.mapId=pal.mapId=requester.mapId=mobs[0].unitMapId=568;mobs[0].entryId=NPC_JANALAI;
        group.leader=pal.guid;
        Event bossPull("pull","",&requester);bossPull.SetPullTarget(mobs[0].guid);bossPull.SetCommandIdentity(Event::NextCommandId());Event copy=bossPull;
        check(request(reverse?palAI:warAI,bossPull)&&request(reverse?warAI:palAI,copy),"Janalai pull follows encounter duties without ready check");
        check(kicks==1&&warAI.kickCount==1&&!palAI.kickCount,"Janalai bear opens while nearer paladin leader keeps adds duty");
        check(janalai::AssignTanks(&pal).adds==&pal,"Janalai pull keeps the existing paladin collector assignment");
    }
    // Every combination of zero, one and several held mobs; delivery order is independent.
    for(char const*verb:{"pull","push"})for(int ownHeld:{0,1,3})for(int peerHeld:{0,1,3})for(bool reverse:{false,true})
    {
        reset();war.x=20;pal.x=0;
        for(int i=0;i<ownHeld;++i)held(mobs[1+i],war);
        for(int i=0;i<peerHeld;++i)held(mobs[4+i],pal);
        war.combat=ownHeld!=0;pal.combat=peerHeld!=0;partyCombat=war.combat||pal.combat;
        warAI.stay=palAI.stay=true;
        for(PlayerbotAI*a:{&warAI,&palAI}){auto*p=PullStrategy::Get(a);p->target=&mobs[7];p->pending=true;p->requester=&requester;p->mode=Mode::Push;}
        ai::combatmovement::StateOf(&pal).manualPullbackUntil=900;ai::combatmovement::StateOf(&pal).combatPushTarget=mobs[6].guid;
        Event first(verb,"",&requester);first.SetPullTarget(mobs[0].guid);first.SetCommandIdentity(Event::NextCommandId());Event second=first;
        check(request(reverse?palAI:warAI,first)&&request(reverse?warAI:palAI,second),"same chat broadcast is acknowledged in either delivery order");
        check(manualPullSeen,"manual pull admission carries the ignore-threat exemption");
        auto* opener=ownHeld&&!peerHeld?&palAI:&warAI;
        auto* peer=opener==&warAI?&palAI:&warAI;
        check(kicks==1&&opener->kickCount==1&&!peer->kickCount&&opener->updateResets==1&&!starts&&!pickups,
            "one tank opens, preferring an idle tank while peers hold enemies");
        check(PullStrategy::Get(opener)->target==&mobs[0]&&PullStrategy::Get(opener)->mode==(std::string(verb)=="push"?Mode::Push:Mode::Ranged)
            &&PullStrategy::Get(opener)->pending,"opener receives the requested native mode");
        auto const gather=tankorders::GatherFor(peer->bot);
        check(gather.owner==opener->bot->guid&&gather.target==mobs[0].guid&&gather.commandId==first.getCommandId()
            &&gather.push==(std::string(verb)=="push")&&tankorders::GatherFor(opener->bot).commandId==gather.commandId,
            "both idle and engaged tanks get the same accepted gathering order");
        tankorders::UpdateGather(opener->bot,gather,{true,34,2,0,4});
        check(tankorders::GatherFor(peer->bot).point.x==34,"peer uses the opener's checked common point");
        tankorders::UpdateGather(opener->bot,gather);
        check(!tankorders::GatherFor(opener->bot).commandId&&tankorders::GatherFor(peer->bot).commandId==gather.commandId,
            "arrival releases one tank while peers finish bringing their packs");
        check(countOrders()==1&&tankorders::Owner(&pal,&mobs[0])==opener->bot
            &&!tankorders::HasActiveReturn(&war)&&!tankorders::HasActiveReturn(&pal)
            &&!tankorders::GetRally(&war).set,
            "pull and push gathering share a target without creating a pullback return");
    }
    reset();war.x=0;pal.x=20;held(mobs[4],pal);held(mobs[5],pal);held(mobs[6],pal);partyCombat=true;
    check(request(warAI)&&palAI.kickCount==1&&!warAI.kickCount,"nearest tank is selected without held mob load balancing");
    war.x=29;pal.x=0;check(request(warAI)&&palAI.kickCount==1&&warAI.kickCount==1,"new idle target command selects the nearest idle opener");
    check(kicks==2,"different chat identities for same target both execute immediately");
    // [2026-12-09 站长口径 v4] 普通 pull 不再产生回位订单，所以不再移动共享集结点；
    //   集结点只由 pullback 建立，取该坦最近一次"到达开怪距离开始施法"的位置。
    reset();war.x=3;request(warAI);war.x=7;request(warAI,1);war.x=0;mobs[1].x=9;
    check(kicks==2&&countOrders()==1&&PullStrategy::Get(&warAI)->target==&mobs[1]&&!tankorders::Owner(&pal,&mobs[0]),
        "new target replaces selected tank old order without assigning an additional tank");
    SyncAssignedPullback(&warAI);SyncAssignedPullback(&palAI);
    check(!tankorders::GetRally(&war).set&&!tankorders::GetRally(&pal).set,
        "repeated ordinary pulls create no return order and no gather point");
    // [2026-12-10 站长口径 v5] pullback 回到**下令者站的位置**（发送命令的位置），
    //   与坦克的开怪施法点无关：pull 开新怪是就地接，不需要回开怪点。
    reset();war.x=3;request(warAI);war.x=12;tankorders::MarkPullOrigin(&war);war.x=0;requester.x=25;
    check(!tankorders::GetRally(&war).set,
        "pull itself records the opening position without creating a gather point");
    auto pullbackReturn = assign(0, "pullback", true);
    check(pullbackReturn.fresh&&pullbackReturn.rally.set&&pullbackReturn.rally.x==25
        &&tankorders::HasActiveReturn(&war)&&tankorders::GetRally(&war).x==25,
        "pullback returns to the command sender's position, not the tank opening position");
    reset();war.x=3;mobs[0].x=9;request(warAI,0,"push");war.x=12;tankorders::MarkPullOrigin(&war);
    check(!tankorders::GetRally(&war).set,
        "push keeps no pull gather point and ignores the opening mark");
    reset();auto id=Event::NextCommandId();Event old("pull","",&requester);old.SetCommandIdentity(id);old.SetPullTarget(mobs[0].guid);
    Event oldLate=old;request(warAI,old);Event newer("push","",&requester);newer.SetCommandIdentity(Event::NextCommandId());newer.SetPullTarget(mobs[1].guid);request(warAI,newer);
    check(request(palAI,oldLate)&&kicks==2&&PullStrategy::Get(&warAI)->target==&mobs[1],"late older chat identity cannot resurrect replaced target");
    oldLate.SetCommandIdentity(id,99);check(request(palAI,oldLate)&&kicks==2,"unseen subpart of old chat identity remains obsolete");
    tankorders::Cancel(&war);check(request(palAI,oldLate)&&!countOrders()&&kicks==2,"cancelling order preserves chat high water mark");
    reset();id=Event::NextCommandId();auto first=tankorders::Assign(&war,&requester,mobs[0].guid,"pull",id,1);
    auto second=tankorders::Assign(&pal,&requester,mobs[1].guid,"push",id,2);
    auto duplicate=tankorders::Assign(&pal,&requester,mobs[0].guid,"pull",id,1);
    check(first.fresh&&second.fresh&&!duplicate.fresh&&countOrders()==1&&tankorders::Owner(&pal,&mobs[1])==&war,
        "same chat distinct separator parts execute while repeated old part is ignored");
    tankorders::Release(&war,mobs[1].guid);duplicate=tankorders::Assign(&pal,&requester,mobs[1].guid,"push",id,2);
    check(!duplicate.fresh&&!countOrders(),"releasing order does not revive duplicate broadcast");
    reset();id=Event::NextCommandId();tankorders::Assign(&war,&requester,mobs[0].guid,"pull",id);mobs[0].alive=false;
    check(!tankorders::Owner(&pal,&mobs[0]),"dead target prunes its exact active order");mobs[0].alive=true;
    check(!tankorders::Assign(&war,&requester,mobs[0].guid,"pull",id).fresh&&!countOrders(),"pruned order does not erase processed chat identity");
    reset();assign();now+=45000;
    check(tankorders::Owner(&pal,&mobs[0])==&war&&countOrders()==1,"live manual command ownership survives former forty five second lease");
    reset();id=Event::NextCommandId();tankorders::Assign(&war,&requester,mobs[0].guid,"pull",id,7);
    healer.real=true;warAI.master=palAI.master=&healer;
    check(tankorders::Assign(&pal,&healer,mobs[1].guid,"push",id,1).fresh,"chat high water marks are independent per requester");
    group.id=2;requester.real=true;warAI.master=palAI.master=&requester;
    check(tankorders::Assign(&war,&requester,mobs[2].guid,"pull",id,1).fresh,"chat high water marks are independent per group");
    reset();WorldSession session{&requester};session.DispatchGuild("pull");
    check(warCommands.size()==2&&palCommands.size()==2&&warCommands.front().GetCommandId()!=0
        &&warCommands.front().GetCommandId()==palCommands.front().GetCommandId(),"real chat opcode shares one identity across owned and random bot deliveries");
    requester.selection=mobs[1].guid;drainBoth(true);
    check(kicks==1&&warAI.kickedTarget==&mobs[0]&&!palAI.kickCount,"actual chat queue and Event preserve target snapshot and deduplicate broadcast");
    reset();session._player=&requester;session.DispatchGuild("pull;push");drainBoth();
    check(kicks==2&&warAI.kickModes==std::vector<int>{int(Mode::Ranged),int(Mode::Push)}&&warAI.kickParts==std::vector<uint32>{1,2},
        "one real chat with two separator commands executes both parts exactly once");
    reset();manager.HandleCommand(CHAT_MSG_PARTY,"pull;push");drainBoth(true);
    check(kicks==2&&warAI.kickParts==std::vector<uint32>{1,2}&&!palAI.kickCount,"actual manager split forwards one identity and distinct parts through both bot lists");
    reset();id=Event::NextCommandId();warAI.HandleCommand(CHAT_MSG_PARTY,"queue pull",requester,LANG_UNIVERSAL,id,4);
    auto queued=warCommands.front();ChatCommandHolder copied=queued;
    check(queued.GetTime()>time(nullptr)&&copied.GetCommandId()==id&&copied.GetCommandPart()==4,"delayed holder copy retains original chat identity and separator part");
    requester.selection=mobs[1].guid;drain(warAI);
    check(kicks==1&&warAI.kickedTarget==&mobs[0]&&warAI.lastKickId==id&&warAI.lastKickPart==4,"ready delayed queue processing retains original target and identity");
    reset();id=Event::NextCommandId();warAI.HandleDo("do probe",requester,id,3);
    check(warAI.lastEventId==id&&warAI.lastEventPart==3,"actual immediate do Event preserves chat identity");
    reset();id=Event::NextCommandId();warAI.HandleCommand(CHAT_MSG_PARTY,"pullback",requester,LANG_UNIVERSAL,id,6);
    check(warCommands.size()==1&&warCommands.front().GetCommandId()==id&&warCommands.front().GetCommandPart()==6,"actual pullback fast queue preserves chat identity");
    reset();Event original("push","",&requester);original.SetCommandIdentity(Event::NextCommandId(),8);original.SetPullTarget(mobs[0].guid);Event copiedEvent=original;
    check(copiedEvent.getCommandId()==original.getCommandId()&&copiedEvent.getCommandPart()==8&&copiedEvent.getPullTarget()==mobs[0].guid,"production Event copy preserves identity part and explicit target");
    reset();request(warAI);held(mobs[4],war);held(mobs[5],war);
    check(!tankorders::Owner(&pal,&mobs[4])&&!tankorders::Owner(&pal,&mobs[5]),"exact target command does not infer ownership of whole held pack");
    check(!tanksplit::AllowsPullAttack(&pal,&mobs[0])&&tanksplit::AllowsPullAttack(&war,&mobs[0])&&tanksplit::AllowsPullAttack(&healer,&mobs[0]),"exact commanded target guard applies only to competing tanks");
    pal.victim=&mobs[0];check(!ProductionApproachGuard(&pal,&mobs[0])&&pal.victim==&mobs[0],
        "production combat approach guard stops competing tank only on exact commanded target");
    reset();tankpullhealer::selection={&healer,false};request(warAI);
    auto plan=tanksplit::GetPullPlan(&war);
    check(plan.puller==war.guid&&plan.holder==war.guid&&plan.healer==healer.guid&&!plan.sharedHealer,"healer escort plan contains only commanded tank and independent healer");
    reset();requester.x=3;tankorders::SetRally(&war,&requester,7);requester.x=8;auto returned=assign(0,"pullback",true);
    check(returned.fresh&&returned.rally.set&&returned.rally.x==3&&tankorders::ShouldReturn(&war)&&!tankorders::ShouldReturn(&pal),"explicit return remains scoped to its selected tank and configured rally");
    reset();held(mobs[0],war);partyCombat=war.combat=true;
    check(position(palAI)&&!requests&&ai::combatmovement::StateOf(&war).manualPullbackUntil&&!ai::combatmovement::StateOf(&pal).manualPullbackUntil,"explicit held target pullback moves only actual owner");
    ai::combatmovement::StateOf(&war).manualPullbackUntil=0;SyncAssignedPullback(&warAI);
    check(!ai::combatmovement::StateOf(&war).manualPullbackUntil,"completed explicit return is not restarted");
    reset();openerAvailable=false;check(!request(warAI)&&!requests&&!kicks,"unavailable ranged opener cannot enqueue or kick");openerAvailable=true;
    check(request(warAI)&&kicks==1&&requests==1,"new command can retry corrected ranged opener immediately");
    reset();openerAvailable=false;partyCombat=true;
    check(request(warAI,0,"push")&&kicks==1&&!starts&&!pickups&&PullStrategy::Get(&warAI)->mode==Mode::Push,"combat push without spell range kicks explicit melee opening instead of carry");
    reset();mobs[0].alive=false;Event invalid("pull","",&requester);invalid.SetCommandIdentity(Event::NextCommandId());invalid.SetPullTarget(mobs[0].guid);Event repeatedInvalid=invalid;
    check(!request(warAI,invalid)&&request(palAI,repeatedInvalid)&&replies==1&&!kicks&&!requests&&!countOrders(),"dead target fails once with feedback and duplicate chat never repeats failure or execution");
    reset();targetValid=false;check(!request(warAI)&&!requests&&!kicks,"invalid hostile target admission is preserved");
    reset();mobs[0].x=181;check(!request(warAI)&&!kicks,"command maximum distance admission is preserved");
    reset();war.stunned=pal.stunned=true;check(!assign().tank,"native stunned tank availability remains required");
    reset();requester.group=&otherGroup;check(!assign().tank,"unrelated requester cannot allocate a tank");
    reset();request(warAI);mobs[0].x=29;ReachPullAction reach(&warAI);check(reach.isUseful(),"ranged reach above shortened maximum remains useful");
    mobs[0].x=28;check(!reach.isUseful(),"ranged exact shortened maximum keeps position");mobs[0].x=4;check(reach.isUseful(),"ranged below minimum still repositions");
    reset();held(mobs[0],war);dpsfsm::Snapshot snapshot{&pal};dpsfsm::BotMem memory;castAccepted=false;
    mobs[0].tauntImmune=true;
    for(auto kind:{dpsfsm::TankKind::WarriorProt,dpsfsm::TankKind::Bear,dpsfsm::TankKind::PaladinProt})
        check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,kind,&mobs[0])&&!castCalls,
              "taunt immune target never enters a cast path");
    mobs[0].tauntImmune=false;
    check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,dpsfsm::TankKind::PaladinProt,&mobs[0])&&!recorded,"native taunt failure never records success");
    castAccepted=true;ready=false;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,dpsfsm::TankKind::PaladinProt,&mobs[0]),"native taunt cooldown respected");
    ready=true;pal.gcd=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,dpsfsm::TankKind::PaladinProt,&mobs[0]),"native taunt global cooldown respected");
    pal.gcd=false;issued=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,dpsfsm::TankKind::PaladinProt,&mobs[0]),"native one skill per tick remains respected");
    issued=false;check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,dpsfsm::TankKind::PaladinProt,&mobs[0])&&castTarget==&war,"righteous defense retains friendly victim target");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production chat identity/order/request functions, explicit kickoff interface stub\n";
    return failures?1:0;
}
