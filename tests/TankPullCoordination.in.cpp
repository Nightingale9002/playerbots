#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TankPullPolicy.h"
using uint32=std::uint32_t;
struct ObjectGuid
{
    uint32 value=0;
    explicit operator bool()const{return value!=0;}bool IsEmpty()const{return value==0;}
    bool operator==(ObjectGuid b)const{return value==b.value;}bool operator!=(ObjectGuid b)const{return value!=b.value;}
    bool operator<(ObjectGuid b)const{return value<b.value;}
};
static uint32 now=100;
struct WorldTimer{static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
enum{TYPEID_UNIT=1,CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,TRIGGERED_NONE=0,DIST_CALC_NONE=0,
     FORCED_MOVEMENT_RUN=0,UNIT_STAT_FOLLOW=1,UNIT_STAT_CHASE=2,INVENTORY_SLOT_BAG_0=0,EQUIPMENT_SLOT_RANGED=17,REACT_PASSIVE=0};
constexpr float M_PI_F=3.14159265358979323846f;
enum class MovementOwner{Opening,ManualPull,Combat};
enum class PlayerbotSecurityLevel{PLAYERBOT_SECURITY_ALLOW_ALL};
class Player;class PlayerbotAI;struct Group;struct Map;
struct Unit
{
    ObjectGuid guid;Map*map=nullptr;Unit*victim=nullptr;bool alive=true,world=true,los=true;float x=0,lead=1000;
    virtual ~Unit()=default;bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit const*u)const{return u&&map&&map==u->map;}bool IsWithinLOSInMap(Unit const*,bool)const{return los;}
    Unit*GetVictim()const{return victim;}ObjectGuid GetObjectGuid()const{return guid;}uint32 GetGUIDLow()const{return guid.value;}
    int GetTypeId()const{return TYPEID_UNIT;}float GetDistance(Unit const*u)const{return std::fabs(x-u->x);}
    float GetDistance(Unit const*u,bool,int)const{float d=GetDistance(u);return d*d;}
    float GetPositionX()const{return x;}float GetPositionY()const{return 0;}float GetPositionZ()const{return 0;}
    virtual char const*GetName()const{return "new pack";}
};
struct MotionMaster
{
    int holds=0,moves=0,clears=0;struct MovementScope{MovementScope(MotionMaster&,MovementOwner){}};
    void HoldBotPosition(MovementOwner){++holds;}void MovePoint(int,float,float,float,int){++moves;}void Clear(bool){++clears;}
};
struct UnitAI{int GetReactState(){return 0;}void SetReactState(int){}};
struct Creature{UnitAI*AI(){return nullptr;}};struct Pet:Creature{};
struct Player:Unit
{
    Group*group=nullptr;PlayerbotAI*ai=nullptr;std::set<Unit*>attackers;MotionMaster motion;
    bool tank=true,healer=false,real=false,teleport=false,gcd=false,casting=false;int cls=CLASS_WARRIOR,attackStops=0;
    Group*GetGroup()const{return group;}PlayerbotAI*GetPlayerbotAI()const{return ai;}
    bool isRealPlayer()const{return real;}bool IsBeingTeleported()const{return teleport;}
    std::set<Unit*>const&getAttackers()const{return attackers;}Map*GetMap()const{return map;}Map*FindMap()const{return map;}
    uint32 GetMapId()const{return 1;}uint32 GetInstanceId()const{return 1;}int getClass()const{return cls;}
    char const*GetName()const override{return healer?"healer":real?"requester":cls==CLASS_PALADIN?"pal":"war";}
    MotionMaster*GetMotionMaster(){return &motion;}bool HasGCD(void const*)const{return gcd;}bool IsFriend(Unit const*u)const{return IsInMap(u);}
    bool IsNonMeleeSpellCasted(bool,bool,bool)const{return casting;}void*GetItemByPos(int,int){return this;}
    void clearUnitState(int){}Pet*GetPet(){return nullptr;}void AttackStop(){++attackStops;victim=nullptr;}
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
    float GetHeight(float,float,float){return 0;}bool IsInLineOfSight(float,float,float,float,float,float,bool){return true;}
};
struct SpellEntry{};static SpellEntry entry;
struct Facade{SpellEntry const*LookupSpellInfo(uint32 id){return id?&entry:nullptr;}}sServerFacade;
enum SpellCastResult{SPELL_CAST_OK,SPELL_FAILED_IMMUNE};
static bool ready=true,canCast=true,castAccepted=true,issued=false,partyCombat=true,pushAccepted=true;
static bool targetValid=true,openerAvailable=true,preparedAllowed=true;
static float spellMaximum=30,spellMinimum=5;
static Unit*castTarget=nullptr;static std::string castName,lastReply;
static int castCalls=0,recorded=0,replies=0,starts=0,requests=0,pickups=0,ordinaryAttacks=0,foodStops=0;
struct Position{void Set(float,float,float,uint32){}};using PositionMap=std::map<std::string,Position>;static PositionMap positions;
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
    bool DoSpecificAction(std::string const&,struct Event&,bool){return true;}
};
struct Logger{template<class...T>void outError(char const*,T...) {}}sLog;
struct Event{Player*owner=nullptr;std::string source="pull";Player*getOwner()const{return owner;}std::string getSource()const{return source;}};
struct PullStrategy
{
    enum class OpeningMode{Automatic,Ranged,Push};enum{TRACE_START_ACTION};
    bool returning=false,pending=false,failure=false,refresh=true;Unit*target=nullptr;Player*requester=nullptr;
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
    char const*GetManualPullFailure()const{return failure?"failure":nullptr;}
    bool HasSavedPetReactState()const{return false;}void SetPetReactState(int){}void TracePull(int,Unit*,bool,int){}
};
std::map<PlayerbotAI*,PullStrategy>PullStrategy::states;
struct PullEndAction{PlayerbotAI*ai;explicit PullEndAction(PlayerbotAI*p):ai(p){}void Execute(Event&){PullStrategy::Get(ai)->ClearManualPull();}};
struct AttackAction{AttackAction(PlayerbotAI*,char const*){}void MakeVerbose(bool){}bool AttackOrdered(Player*,Unit*){++ordinaryAttacks;return true;}};
struct PullRequestAction
{
    PlayerbotAI*ai;Player*bot;Unit*requested;PullRequestAction(PlayerbotAI*p,Unit*t):ai(p),bot(p->bot),requested(t){}
    Player*GetMaster(){return ai->master;}Unit*GetTarget(Event&){return requested;}bool Execute(Event&);
};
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
namespace ai::dungeonroute
{
struct State{ObjectGuid combatPushTarget;uint32 manualPullbackUntil=0;};static std::map<Player*,State>states;
State&StateOf(Player*p){return states[p];}
}
namespace ai::dpsfsm
{
enum class TankKind{WarriorProt,Bear,PaladinProt};
struct BotMem
{
    int castCount=0,tankTauntRd=0,tankTauntRdHelp=0;char const*tankLastTauntSrc="";
    bool castThisTick=false;uint32 lastCastId=0;std::map<uint32,time_t>lastOk;
};
struct Snapshot{Player*bot=nullptr;};uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 17;}
bool Ready(Player*,uint32){return ready;}
SpellCastResult FsmCast(Player*,char const*,Unit*target,uint32,uint32)
{++castCalls;castTarget=target;return castAccepted?SPELL_CAST_OK:SPELL_FAILED_IMMUNE;}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const*name,Unit*target)
{castName=name;castTarget=target;++castCalls;return castAccepted;}
bool StartCombatPush(PlayerbotAI*ai,Unit*target,Player*)
{++starts;if(pushAccepted)dungeonroute::StateOf(ai->bot).combatPushTarget=target->guid;return pushAccepted;}
void CancelCombatPush(PlayerbotAI*ai){dungeonroute::StateOf(ai->bot).combatPushTarget={};}
bool CanRequestPreparedPull(PlayerbotAI*,Unit*){return preparedAllowed;}
// INSERT_MAINTAIN
// INSERT_TAUNT
}
using namespace ai;
// INSERT_COMMAND
// INSERT_REQUEST
// INSERT_REACH_USEFUL
// INSERT_START
static Map world;static Group group;static Player war,pal,requester,healer;static PlayerbotAI warAI,palAI;
static Unit old[5],next;static int checks=0,failures=0;
void check(bool condition,char const*name){++checks;if(!condition){++failures;std::cout<<"FAIL "<<name<<'\n';}}
void reset()
{
    world=Map();group=Group();war=Player();pal=Player();requester=Player();healer=Player();warAI=PlayerbotAI();palAI=PlayerbotAI();
    war.guid={1};pal.guid={2};healer.guid={3};requester.guid={9};next=Unit();next.guid={10};next.x=30;
    pal.cls=CLASS_PALADIN;warAI.bot=&war;palAI.bot=&pal;warAI.master=palAI.master=&requester;war.ai=&warAI;pal.ai=&palAI;
    requester.real=true;requester.tank=false;healer.tank=false;healer.healer=true;
    for(Player*p:{&war,&pal,&requester,&healer}){p->group=&group;p->map=&world;world.players[p->guid]=p;world.units[p->guid]=p;}
    next.map=&world;world.units[next.guid]=&next;
    for(int i=0;i<5;++i){old[i]=Unit();old[i].guid={uint32(20+i)};old[i].map=&world;world.units[old[i].guid]=&old[i];}
    group.refs[0]={&war,&group.refs[1]};group.refs[1]={&pal,nullptr};
    tanksplit::PullPlans().clear();dungeonroute::states.clear();PullStrategy::states.clear();positions.clear();
    akilzon::assigned=nullptr;tankpullhealer::selection={};now=100;
    starts=replies=castCalls=recorded=requests=pickups=ordinaryAttacks=foodStops=0;
    ready=canCast=castAccepted=partyCombat=pushAccepted=targetValid=openerAvailable=preparedAllowed=true;
    spellMaximum=30;spellMinimum=5;issued=false;castTarget=nullptr;castName.clear();lastReply.clear();
}
void held(Unit&mob,Player&by){war.attackers.erase(&mob);pal.attackers.erase(&mob);mob.victim=&by;by.attackers.insert(&mob);}
bool command(PlayerbotAI&ai){std::string feedback;return StartCoordinatedPull(&ai,&next,&requester,feedback);}
bool request(PlayerbotAI&ai,char const*source="pull"){Event e{&requester,source};PullRequestAction action(&ai,&next);return action.Execute(e);}
void tick(PlayerbotAI&ai){dpsfsm::MaintainCoordinatedPull(&ai);}
bool rangedPending(PlayerbotAI&ai)
{auto*p=PullStrategy::Get(&ai);return p->GetTarget()==&next&&p->HasPendingPlayerOpening()&&p->GetOpeningMode()==PullStrategy::OpeningMode::Ranged;}
void expectStarted(char const*name)
{
    auto plan=tanksplit::GetPullPlan(&war);check(plan.started&&requests==1&&starts==1,name);
    check(rangedPending(*world.GetPlayer(plan.puller)->ai),"assigned fetcher has one pending ranged opening");
    check(dungeonroute::StateOf(world.GetPlayer(plan.holder)).combatPushTarget==next.guid
        &&!dungeonroute::StateOf(world.GetPlayer(plan.puller)).combatPushTarget,"only holder carries old pack toward new target");
    check(world.GetPlayer(plan.puller)->attackStops==1&&world.GetPlayer(plan.holder)->attackStops==0,
        "assigned fetcher stops old automatic attack once while holder is untouched");
}
int main()
{
    using dpsfsm::TankKind;
    reset();held(old[0],pal);check(command(warAI),"party command accepted");auto plan=tanksplit::GetPullPlan(&war);
    check(plan.puller==war.guid&&plan.holder==pal.guid&&!plan.handoff,"empty warrior fetches while paladin holds");
    expectStarted("idle peer starts ranged opening and holder carry immediately");
    tick(warAI);check(requests==1&&starts==1,"maintenance does not restart assigned roles");
    check(command(palAI),"second direct broadcast acknowledged");tick(palAI);check(requests==1&&starts==1,"direct broadcast does not restart either tank");
    check(war.attackStops==1&&pal.attackStops==0,"broadcast and maintenance do not repeat attack stop");
    reset();held(old[0],war);check(command(warAI),"whisper loaded tank schedules peer");plan=tanksplit::GetPullPlan(&war);
    check(plan.puller==pal.guid&&plan.holder==war.guid&&!plan.handoff,"empty paladin fetches ahead of loaded warrior");
    expectStarted("paladin can open at range while warrior carries");
    reset();held(old[0],war);held(old[1],pal);held(old[2],war);war.victim=&old[0];pal.victim=&old[1];
    check(command(palAI),"both loaded accepted");
    plan=tanksplit::GetPullPlan(&war);check(plan.puller==war.guid&&plan.holder==pal.guid&&plan.handoff,"paladin receives while warrior opens");
    expectStarted("both loaded issue ranged request and holder push before any transfer");
    check(!war.GetVictim()&&pal.GetVictim()==&old[1],"old automatic attack ends for fetcher immediately and holder keeps its victim");
    int holds=war.motion.holds;tick(warAI);tick(palAI);
    check(starts==1&&requests==1&&war.motion.holds==holds,"unfinished handoff never stops or restarts ranged opening");
    check(dungeonroute::StateOf(&pal).combatPushTarget==next.guid,"handoff does not replace holder destination with old victim");
    check(tanksplit::Decide(&pal,&old[0]).take,"recipient may take peer mob despite ordinary balance");
    check(!tanksplit::AllowsPullAttack(&war,&old[0]),"fetcher engine cannot renew threat on old pack");
    dpsfsm::BotMem memory;dpsfsm::Snapshot snapshot{&pal};
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0])&&castTarget==&war,"righteous defense targets friendly tank");
    tick(warAI);check(starts==1&&requests==1&&tanksplit::GetPullPlan(&war).handoff,"accepted taunt alone neither completes handoff nor delays opening");
    held(old[0],pal);tick(warAI);check(tanksplit::GetPullPlan(&war).handoff&&starts==1,"partial victim transfer leaves bookkeeping pending only");
    held(old[2],pal);old[2].lead=1;tick(warAI);
    check(starts==1&&requests==1&&!tanksplit::GetPullPlan(&war).handoff,"all victims transferred clears bookkeeping without second launch");
    check(tanksplit::PullOwner(&war,&old[0])==&pal&&tanksplit::PullOwner(&war,&next)==&war,"ownership reserves old and new waves separately");
    check(!tanksplit::Decide(&war,&old[0]).take,"fetcher cannot steal old pack back");check(!tanksplit::Decide(&pal,&next).take,"holder cannot steal new target");
    check(!tanksplit::AllowsPullAttack(&war,&old[0])&&tanksplit::AllowsPullAttack(&war,&next),"engine attack preserves old/new ownership");
    check(tanksplit::AllowsPullAttack(&requester,&old[0]),"dps attack unaffected by assignment");
    held(next,pal);check(tanksplit::PullOwner(&war,&next)==&war,"new target ownership precedes current victim");
    tick(palAI);check(starts==1&&requests==1,"handoff completion starts exactly once");
    reset();held(old[0],war);held(old[1],pal);command(warAI);held(old[0],pal);held(old[3],war);tick(warAI);
    check(starts==1&&requests==1&&tanksplit::GetPullPlan(&war).handoff,"late attacker cannot block already running opening");
    plan=tanksplit::GetPullPlan(&war);check(std::find(plan.oldPack.begin(),plan.oldPack.end(),old[3].guid)!=plan.oldPack.end(),"late attacker joins receiving assignment");
    held(old[3],pal);tick(warAI);check(starts==1&&!tanksplit::GetPullPlan(&war).handoff,"late transfer completes without restart");
    reset();held(old[0],war);held(old[1],pal);command(warAI);PullStrategy::Get(&warAI)->pending=false;
    held(old[0],pal);held(old[3],war);tick(warAI);plan=tanksplit::GetPullPlan(&war);
    check(!plan.handoff&&std::find(plan.oldPack.begin(),plan.oldPack.end(),old[3].guid)==plan.oldPack.end(),"new wave attacker after emission is not assigned to old pack");
    check(!tanksplit::PullOwner(&war,&old[3]),"new wave adds remain available to fetching tank");
    reset();held(old[0],war);held(old[1],pal);command(warAI);dungeonroute::StateOf(&war).manualPullbackUntil=1;tick(palAI);
    check(!tanksplit::GetPullPlan(&war).target&&!dungeonroute::StateOf(&pal).combatPushTarget,"pullback cancels assignment and holder carry");
    check(!rangedPending(warAI),"pullback cancels fetcher pending opening");
    reset();held(old[0],war);held(old[1],pal);command(warAI);pal.alive=false;tick(warAI);
    check(!tanksplit::GetPullPlan(&war).target&&!dungeonroute::StateOf(&pal).combatPushTarget,"holder death cancels assignment and carry");
    check(!rangedPending(warAI),"holder death cancels fetcher pending opening");
    reset();held(old[0],war);held(old[1],pal);command(warAI);war.teleport=true;tick(warAI);
    check(starts==1&&requests==1,"teleporting tank does not resolve map owned handoff units");tick(palAI);
    check(!tanksplit::GetPullPlan(&pal).target,"peer cancels when fetcher teleports");
    reset();held(old[0],war);held(old[1],pal);command(warAI);now+=45000;tick(warAI);
    check(!tanksplit::GetPullPlan(&war).target&&replies==1&&starts==1,"expired handoff cancels job and replies once");
    check(!rangedPending(warAI),"expiry clears pending opening");
    reset();held(old[0],war);held(old[1],pal);command(warAI);next.alive=false;tick(palAI);
    check(!tanksplit::GetPullPlan(&war).target&&!rangedPending(warAI),"dead new target cancels opening");
    reset();held(old[0],war);held(old[1],pal);command(warAI);
    PullStrategy::Get(&warAI)->AllowManualPull(&old[4],&requester,PullStrategy::OpeningMode::Ranged);
    PullStrategy::Get(&warAI)->RequestPull(&old[4]);dungeonroute::StateOf(&pal).combatPushTarget=old[4].guid;
    now+=45000;tick(palAI);
    check(!tanksplit::GetPullPlan(&war).target&&PullStrategy::Get(&warAI)->GetTarget()==&old[4]
        &&PullStrategy::Get(&warAI)->HasPendingPlayerOpening(),"cancelling old plan preserves replacement manual opening");
    check(dungeonroute::StateOf(&pal).combatPushTarget==old[4].guid,"cancelling old plan preserves replacement holder destination");
    reset();held(old[0],war);held(old[1],pal);command(warAI);PullStrategy::Get(&warAI)->returning=true;tick(palAI);
    check(!tanksplit::GetPullPlan(&war).target&&PullStrategy::Get(&warAI)->returning&&rangedPending(warAI),"cancelling old plan preserves newly requested pullback");
    reset();requester.group=nullptr;check(!command(warAI)&&!requests&&!starts,"unrelated requester cannot assign tanks");
    reset();palAI.stay=true;check(!command(warAI),"stay peer excluded");reset();pal.real=true;check(!command(warAI),"human tank not controlled");
    reset();openerAvailable=false;check(!command(warAI)&&!requests&&!tanksplit::GetPullPlan(&war).target,"missing ranged opener leaves no request or assignment");
    reset();pushAccepted=false;check(!command(warAI)&&!requests&&!rangedPending(warAI)&&!tanksplit::GetPullPlan(&war).target,"failed carry rolls back opening and assignment");
    reset();held(old[0],war);snapshot.bot=&pal;memory=dpsfsm::BotMem();castAccepted=false;
    check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0])&&!recorded,"taunt immunity is not success");
    castAccepted=true;ready=false;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"native cooldown respected");
    ready=true;pal.gcd=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"native gcd respected");
    pal.gcd=false;issued=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"one skill per tick respected");
    issued=false;check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::WarriorProt,&old[0])&&castName=="taunt","warrior taunt");
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::Bear,&old[0])&&castName=="growl","bear growl");
    using tankpull::Candidate;std::vector<Candidate>candidates{{1,3,false,10},{2,1,true,20}};
    auto roles=tankpull::Choose(candidates);check(roles.holder==2&&roles.puller==1&&roles.handoff,"paladin priority beats fewer transfers");
    std::reverse(candidates.begin(),candidates.end());auto reversed=tankpull::Choose(candidates);
    check(reversed.holder==roles.holder&&reversed.puller==roles.puller,"member order cannot alter roles");
    roles=tankpull::Choose({{1,1,false,20},{2,3,false,10}});check(roles.puller==1&&roles.holder==2,"without paladin free lighter tank");
    roles=tankpull::Choose({{1,0,false,20},{2,0,true,10}});check(roles.puller!=roles.holder&&!roles.handoff,"idle tanks remain distinct");
    check(!tankpull::Choose({{1,1,false,1}}).puller,"single tank has no coordinated assignment");
    reset();akilzon::assigned=&pal;check(!tanksplit::Decide(&war,&next).take&&tanksplit::Decide(&pal,&next).take,"gauntlet ownership before ordinary balance");
    held(old[0],war);held(old[1],pal);command(warAI);check(tanksplit::Decide(&war,&next).take,"explicit pull overrides gauntlet assignment");
    for(bool holderFirst:{false,true})
    {
        reset();held(old[0],war);held(old[1],pal);war.victim=&old[0];pal.victim=&old[1];
        check(request(holderFirst?palAI:warAI),"real first broadcast command accepted");check(request(holderFirst?warAI:palAI),"real second broadcast acknowledged");
        check(rangedPending(warAI)&&requests==1&&starts==1,"real broadcast preserves fetcher pending command in either order");
        tick(warAI);tick(palAI);check(rangedPending(warAI)&&requests==1&&starts==1,"real broadcast stable on both maintenance ticks");
        check(war.attackStops==1&&!war.GetVictim()&&pal.attackStops==0&&pal.GetVictim()==&old[1],
            "real broadcast stops only fetcher old attack exactly once in either order");
    }
    reset();held(old[0],war);held(old[1],pal);tankpullhealer::selection={&healer,false};check(request(palAI),"command with dedicated healer accepted");
    plan=tanksplit::GetPullPlan(&war);check(plan.healer==healer.guid&&!plan.sharedHealer,"dedicated healer persisted in shared plan");
    check(lastReply.find("跟着开怪坦克加血")!=std::string::npos,"dedicated healer feedback describes escort");
    reset();held(old[0],war);held(old[1],pal);tankpullhealer::selection={&healer,true};request(warAI);
    check(tanksplit::GetPullPlan(&war).sharedHealer&&lastReply.find("照顾两边坦克")!=std::string::npos,"single healer feedback describes both tanks");
    reset();group.refs[0].n=nullptr;held(old[0],war);preparedAllowed=false;
    check(request(warAI),"single tank already fighting accepts explicit ranged pull");
    check(rangedPending(warAI)&&requests==1&&starts==0&&pickups==0&&ordinaryAttacks==0,"single combat tank queues ranged opening instead of pickup or push");
    check(warAI.unmounts==1&&warAI.combatStarts==1&&foodStops==1,"single ranged command starts promptly and stops eating");
    check(!tanksplit::GetPullPlan(&war).target,"single tank creates no dual tank plan");
    Event event{&requester,"pull"};PullStartAction start(&warAI);check(start.Execute(event)&&pickups==0,"pending ranged start bypasses combat pickup");
    PullStrategy*pull=PullStrategy::Get(&warAI);ReachPullAction reach(&warAI);
    next.x=29;check(reach.isUseful(),"ranged reach remains useful in combat above effective range");
    next.x=28;check(!reach.isUseful(),"exact shortened maximum needs no extra movement");
    next.x=5;check(!reach.isUseful(),"exact minimum stays in ranged band");next.x=4;check(reach.isUseful(),"inside minimum requests movement");
    next.x=20;war.los=false;check(reach.isUseful(),"LOS obstruction requests movement in combat");
    war.los=true;check(!reach.isUseful(),"clear LOS and ranged band need no movement");
    warAI.stay=true;next.x=40;check(reach.isUseful(),"explicit pull overrides automatic stay for reach");
    war.casting=true;check(!reach.isUseful(),"active cast prevents reach");
    war.casting=false;pull->failure=true;check(!reach.isUseful()&&!start.Execute(event),"failed opening cannot reach or restart");
    pull->failure=false;pull->mode=PullStrategy::OpeningMode::Automatic;check(!reach.isUseful(),"automatic pull still yields to existing combat");
    check(start.Execute(event)&&pickups==1,"automatic pull start retains combat pickup");
    reset();group.refs[0].n=nullptr;held(old[0],war);next.x=181;
    check(!request(warAI)&&requests==0&&starts==0,"command distance limit rejects remote target");
    reset();group.refs[0].n=nullptr;held(old[0],war);openerAvailable=false;
    check(!request(warAI)&&requests==0&&!rangedPending(warAI),"single combat tank missing opener cannot enqueue");
    reset();group.refs[0].n=nullptr;held(old[0],war);targetValid=false;
    check(!request(warAI)&&requests==0&&pickups==0,"explicit ranged pull retains target admission");
    std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
