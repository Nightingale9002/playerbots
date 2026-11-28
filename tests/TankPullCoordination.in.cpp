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
    explicit operator bool() const { return value!=0; }
    bool operator==(ObjectGuid b)const{return value==b.value;}
    bool operator!=(ObjectGuid b)const{return value!=b.value;}
    bool operator<(ObjectGuid b)const{return value<b.value;}
};
static uint32 now=100;
struct WorldTimer{static uint32 getMSTime(){return now;}static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
enum {TYPEID_UNIT=1,CLASS_WARRIOR=1,CLASS_PALADIN=2,CLASS_DRUID=11,TRIGGERED_NONE=0};
enum class MovementOwner{Opening,ManualPull};
enum class PlayerbotSecurityLevel{PLAYERBOT_SECURITY_ALLOW_ALL};
class Player;class PlayerbotAI;struct Group;struct Map;
struct Unit
{
    ObjectGuid guid;Map* map=nullptr;Unit* victim=nullptr;bool alive=true,world=true;float x=0;float lead=1000;
    virtual ~Unit()=default;
    bool IsAlive()const{return alive;}bool IsInWorld()const{return world;}
    bool IsInMap(Unit const* u)const{return u&&map&&map==u->map;}
    Unit*GetVictim()const{return victim;}ObjectGuid GetObjectGuid()const{return guid;}uint32 GetGUIDLow()const{return guid.value;}
    int GetTypeId()const{return TYPEID_UNIT;}float GetDistance(Unit const*u)const{return std::fabs(x-u->x);}
};
struct MotionMaster{int holds=0;void HoldBotPosition(MovementOwner){++holds;}};
struct Player:Unit
{
    Group*group=nullptr;PlayerbotAI*ai=nullptr;std::set<Unit*>attackers;MotionMaster motion;
    bool tank=true,real=false,teleport=false,gcd=false;int cls=CLASS_WARRIOR;
    Group*GetGroup()const{return group;}PlayerbotAI*GetPlayerbotAI()const{return ai;}
    bool isRealPlayer()const{return real;}bool IsBeingTeleported()const{return teleport;}
    std::set<Unit*>const&getAttackers()const{return attackers;}Map*GetMap()const{return map;}
    Map*FindMap()const{return map;}
    uint32 GetMapId()const{return 1;}uint32 GetInstanceId()const{return 1;}
    int getClass()const{return cls;}char const*GetName()const{return cls==CLASS_PALADIN?"pal":"war";}
    MotionMaster*GetMotionMaster(){return &motion;}bool HasGCD(void const*)const{return gcd;}
    bool IsFriend(Unit const*u)const{return IsInMap(u);}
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
};
struct SpellEntry{};static SpellEntry entry;
struct Facade{SpellEntry const*LookupSpellInfo(uint32 id){return id?&entry:nullptr;}}sServerFacade;
enum SpellCastResult{SPELL_CAST_OK,SPELL_FAILED_IMMUNE};
static bool ready=true,canCast=true,castAccepted=true,issued=false;
static Unit*castTarget=nullptr;static std::string castName;static int castCalls=0,recorded=0,replies=0,starts=0;
struct PlayerbotAI
{
    Player*bot=nullptr;Player*master=nullptr;bool stay=false;
    Player*GetBot()const{return bot;}Player*GetMaster()const{return master;}int GetState()const{return 0;}
    bool HasStrategy(char const*,int)const{return stay;}bool SkillIssuedThisTick()const{return issued;}
    bool CanCastSpell(uint32,Unit*,int){return canCast;}
    static bool IsTank(Player*p){return p&&p->tank;}
    static void RecordSpellCast(ObjectGuid,uint32){++recorded;}
    Unit*GetUnit(ObjectGuid guid){auto it=bot->map->units.find(guid);return it==bot->map->units.end()?nullptr:it->second;}
    void TellPlayerNoFacing(Player*,char const*,PlayerbotSecurityLevel,bool,bool){++replies;}
};
struct Logger{template<class...T>void outError(char const*,T...) {}}sLog;
struct Event{};
struct PullEndAction{explicit PullEndAction(PlayerbotAI*){}void Execute(Event&) {}};
struct PullStrategy
{
    bool returning=false;
    static std::map<PlayerbotAI*,PullStrategy>states;
    static PullStrategy*Get(PlayerbotAI*ai){return &states[ai];}
    bool IsPlayerPullback()const{return returning;}
};
std::map<PlayerbotAI*,PullStrategy>PullStrategy::states;
namespace ai::akilzon
{
Player* assigned=nullptr;
bool GauntletActive(Player*){return false;}
Player* GauntletAssignedTank(Player*,Unit*){return assigned;}
Player* GauntletTank(Player*){return nullptr;}
void* GauntletConsecration(Player*){return nullptr;}
bool InsideConsecration(Unit*,void*){return false;}
}
namespace tanksplit
{
constexpr float kPeerRange=45,kMinimumThreatLead=1000;
constexpr int kOverload=2;
bool UsableTank(Player*p){return p&&p->alive&&p->world&&p->tank;}
float ThreatLead(Unit const&mob,Unit const&){return mob.lead;}
bool HasSecuredMob(Unit const&mob,Unit const&tank,float lead){return mob.victim==&tank&&lead>=1000;}
Player*HeldByPeer(Player*bot,Unit*mob){Player*p=dynamic_cast<Player*>(mob->victim);return p!=bot&&UsableTank(p)?p:nullptr;}
int HeldCount(Player*,Player*tank){return int(tank->attackers.size());}
bool HasPeerTankNear(Player*){return true;}
void LogSplit(Player*,Unit*,char const*,Player*){}
// INSERT_PLAN
}
namespace ai::dungeonroute
{
struct State{ObjectGuid combatPushTarget;uint32 manualPullbackUntil=0;};
static std::map<Player*,State>states;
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
struct Snapshot{Player*bot=nullptr;};
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 17;}
bool Ready(Player*,uint32){return ready;}
SpellCastResult FsmCast(Player*,char const*,Unit*target,uint32,uint32)
{++castCalls;castTarget=target;return castAccepted?SPELL_CAST_OK:SPELL_FAILED_IMMUNE;}
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const*name,Unit*target)
{castName=name;castTarget=target;++castCalls;return castAccepted;}
bool StartCombatPush(PlayerbotAI*ai,Unit*target,Player*)
{++starts;dungeonroute::StateOf(ai->bot).combatPushTarget=target->guid;return true;}
void CancelCombatPush(PlayerbotAI*ai){dungeonroute::StateOf(ai->bot).combatPushTarget={};}
// INSERT_MAINTAIN
// INSERT_TAUNT
}
using namespace ai;
// INSERT_COMMAND
static Map world;static Group group;static Player war,pal,requester;static PlayerbotAI warAI,palAI;
static Unit old[5],next;static int checks=0,failures=0;
void check(bool condition,char const*name){++checks;if(!condition){++failures;std::cout<<"FAIL "<<name<<'\n';}}
void reset()
{
    world=Map();group=Group();war=Player();pal=Player();requester=Player();warAI=PlayerbotAI();palAI=PlayerbotAI();
    war.guid={1};pal.guid={2};requester.guid={9};next=Unit();next.guid={10};next.x=30;
    pal.cls=CLASS_PALADIN;warAI.bot=&war;palAI.bot=&pal;warAI.master=palAI.master=&requester;war.ai=&warAI;pal.ai=&palAI;
    requester.real=true;requester.tank=false;
    for(Player*p:{&war,&pal,&requester}){p->group=&group;p->map=&world;world.players[p->guid]=p;world.units[p->guid]=p;}
    next.map=&world;world.units[next.guid]=&next;
    for(int i=0;i<5;++i){old[i]=Unit();old[i].guid={uint32(20+i)};old[i].map=&world;world.units[old[i].guid]=&old[i];}
    group.refs[0]={&war,&group.refs[1]};group.refs[1]={&pal,nullptr};
    tanksplit::PullPlans().clear();dungeonroute::states.clear();PullStrategy::states.clear();
    akilzon::assigned=nullptr;
    now=100;starts=replies=castCalls=recorded=0;ready=canCast=castAccepted=true;issued=false;castTarget=nullptr;castName.clear();
}
void held(Unit&mob,Player&by)
{war.attackers.erase(&mob);pal.attackers.erase(&mob);mob.victim=&by;by.attackers.insert(&mob);}
bool command(PlayerbotAI&ai){std::string feedback;return StartCoordinatedPull(&ai,&next,&requester,feedback);}
void tick(PlayerbotAI&ai){dpsfsm::MaintainCoordinatedPull(&ai);}
int main()
{
    using dpsfsm::TankKind;
    reset();held(old[0],pal);check(command(warAI),"party command accepted");auto plan=tanksplit::GetPullPlan(&war);
    check(plan.puller==war.guid&&plan.holder==pal.guid&&!plan.handoff,"empty warrior fetches while paladin holds");
    tick(warAI);check(starts==2&&dungeonroute::StateOf(&war).combatPushTarget==next.guid,"both assigned roles start their carry");
    check(command(palAI),"second broadcast delivery acknowledged");tick(palAI);check(starts==2,"broadcast does not restart either tank");
    reset();held(old[0],war);check(command(warAI),"whisper loaded tank schedules peer");plan=tanksplit::GetPullPlan(&war);
    check(plan.puller==pal.guid&&plan.holder==war.guid&&!plan.handoff,"empty paladin fetches ahead of loaded warrior");
    reset();held(old[0],war);held(old[1],pal);held(old[2],war);check(command(palAI),"both loaded accepted");
    plan=tanksplit::GetPullPlan(&war);check(plan.puller==war.guid&&plan.holder==pal.guid&&plan.handoff,"paladin receives to free warrior");
    tick(warAI);check(starts==0&&war.motion.holds==1,"original tank waits for observed handoff");
    check(tanksplit::Decide(&pal,&old[0]).take,"manual recipient may take peer mob despite normal balancing");
    check(!tanksplit::AllowsPullAttack(&war,&old[0]),"outgoing tank's engine cannot restart threat during handoff");
    dpsfsm::BotMem memory;dpsfsm::Snapshot snapshot{&pal};
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0])&&castTarget==&war,"righteous defense targets the friendly tank");
    tick(warAI);check(starts==0&&tanksplit::GetPullPlan(&war).handoff,"accepted taunt without victim transfer cannot release");
    held(old[0],pal);tick(warAI);check(starts==0,"partial transfer cannot release");
    held(old[2],pal);old[2].lead=1;tick(warAI);
    check(starts==2&&!tanksplit::GetPullPlan(&war).handoff,"whole pack targeting assigned recipient releases warrior without absolute threat lead");
    check(tanksplit::PullOwner(&war,&old[0])==&pal&&tanksplit::PullOwner(&war,&next)==&war,"ownership reserves old and new waves separately");
    check(!tanksplit::Decide(&war,&old[0]).take,"freed tank cannot automatically steal its old pack back");
    check(!tanksplit::Decide(&pal,&next).take,"receiver cannot steal the puller's new target");
    check(!tanksplit::AllowsPullAttack(&war,&old[0])&&tanksplit::AllowsPullAttack(&war,&next),"engine attack preserves old/new wave ownership");
    check(tanksplit::AllowsPullAttack(&requester,&old[0]),"dps attacks unaffected by tank assignments");
    tick(palAI);check(starts==2,"handoff completion starts once");
    reset();held(old[0],war);held(old[1],pal);command(warAI);held(old[0],pal);held(old[3],war);tick(warAI);
    check(starts==0,"new attacker during handoff prevents false release");
    plan=tanksplit::GetPullPlan(&war);check(std::find(plan.oldPack.begin(),plan.oldPack.end(),old[3].guid)!=plan.oldPack.end(),"late attacker joins the receiving tank assignment");
    held(old[3],pal);tick(warAI);check(starts==2,"late attacker handoff can complete");
    reset();held(old[0],war);held(old[1],pal);command(warAI);dungeonroute::StateOf(&war).manualPullbackUntil=1;tick(palAI);
    check(!tanksplit::GetPullPlan(&war).target&&starts==0,"pullback cancels merge assignment immediately");
    reset();held(old[0],war);held(old[1],pal);command(warAI);pal.alive=false;tick(warAI);
    check(!tanksplit::GetPullPlan(&war).target&&starts==0,"receiving tank death cancels safely");
    reset();held(old[0],war);held(old[1],pal);command(warAI);war.teleport=true;tick(warAI);
    check(starts==0,"teleporting tank never resolves map-owned handoff units");tick(palAI);
    check(!tanksplit::GetPullPlan(&pal).target,"peer cancels handoff when original tank teleports");
    reset();held(old[0],war);held(old[1],pal);command(warAI);now+=45000;tick(warAI);
    check(!tanksplit::GetPullPlan(&war).target&&replies==1&&starts==0,"unfinished handoff expires with a reply");
    reset();requester.group=nullptr;check(!command(warAI),"unrelated requester cannot assign tanks");
    reset();palAI.stay=true;check(!command(warAI),"stay peer excluded from handoff");
    reset();pal.real=true;check(!command(warAI),"human tank not controlled automatically");
    reset();held(old[0],war);held(old[1],pal);pal.x=30;command(warAI);tick(palAI);
    check(starts==1&&dungeonroute::StateOf(&pal).combatPushTarget==old[0].guid,"receiver can close taunt range with existing lateral carry");
    reset();held(old[0],war);snapshot.bot=&pal;memory=dpsfsm::BotMem();castAccepted=false;
    check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0])&&!recorded,"native taunt immunity is not a success");
    castAccepted=true;ready=false;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"native cooldown respected");
    ready=true;pal.gcd=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"native gcd respected");
    pal.gcd=false;issued=true;check(!dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::PaladinProt,&old[0]),"one skill per tick respected");
    issued=false;check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::WarriorProt,&old[0])&&castName=="taunt","warrior uses taunt");
    check(dpsfsm::TryHandoffTaunt(&palAI,&memory,snapshot,TankKind::Bear,&old[0])&&castName=="growl","bear uses growl");
    using tankpull::Candidate;
    std::vector<Candidate>candidates{{1,3,false,10},{2,1,true,20}};
    auto roles=tankpull::Choose(candidates);check(roles.holder==2&&roles.puller==1&&roles.handoff,"paladin priority beats fewer transfers");
    std::reverse(candidates.begin(),candidates.end());auto reversed=tankpull::Choose(candidates);
    check(reversed.holder==roles.holder&&reversed.puller==roles.puller,"group member order cannot change assignment");
    roles=tankpull::Choose({{1,1,false,20},{2,3,false,10}});check(roles.puller==1&&roles.holder==2,"without paladin free the lighter tank");
    roles=tankpull::Choose({{1,0,false,20},{2,0,true,10}});check(roles.puller!=roles.holder&&!roles.handoff,"two idle tanks remain distinct");
    check(!tankpull::Choose({{1,1,false,1}}).puller,"single tank keeps original carry");
    reset();akilzon::assigned=&pal;
    check(!tanksplit::Decide(&war,&next).take&&tanksplit::Decide(&pal,&next).take,
        "fixed gauntlet ownership precedes ordinary held-pack balancing");
    held(old[0],war);held(old[1],pal);command(warAI);
    check(tanksplit::Decide(&war,&next).take,
        "explicit coordinated pull overrides automatic gauntlet assignment");
    std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
