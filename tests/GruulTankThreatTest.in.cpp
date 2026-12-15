// Native world, threat values and roles are explicit doubles. The role lookup,
// Gruul policy and auto-attack admission below are verbatim production functions.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>
#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/TankCarryPolicy.h"
#include "playerbot/GruulStrategy.h"
#include "playerbot/BossPullGeometry.h"
using uint32=unsigned;
enum {HIGHGUID_PLAYER=1,CLASS_HUNTER=3};
struct ObjectGuid {
    unsigned value=0;
    ObjectGuid()=default;ObjectGuid(unsigned v):value(v){}ObjectGuid(int,unsigned v):value(v){}
    bool operator!=(ObjectGuid b)const{return value!=b.value;}
    unsigned GetCounter()const{return value;}
};
struct Player;struct Unit;struct PlayerbotAI;
using Creature=Unit;
constexpr unsigned TYPEID_UNIT=3;
struct Point {float x=0,y=0,z=0;};
struct Group {
    struct Slot {ObjectGuid guid;};
    std::vector<Slot> members;
    unsigned GetId(){return 1;}
    auto const& GetMemberSlots()const{return members;}
};
enum {TYPE_GRUUL_EVENT=1,IN_PROGRESS=1,GO_PORT_GRONN_2=184662,GO_STATE_ACTIVE=0,GO_STATE_READY=1};
struct GameObject {
    unsigned state=GO_STATE_ACTIVE;
    float GetPositionX()const{return 166.897f;}
    unsigned GetGoState()const{return state;}
};
struct InstanceData {
    virtual ~InstanceData()=default;
    unsigned state=0;
    unsigned GetData(unsigned type)const{return type==TYPE_GRUUL_EVENT?state:0;}
};
struct instance_gruuls_lair:InstanceData {
    GameObject gate;
    GameObject const* GetSingleGameObjectFromStorage(unsigned entry,bool)const{return entry==GO_PORT_GRONN_2?&gate:nullptr;}
};
struct Map {std::map<unsigned,Player*> players;Creature* boss=nullptr;
    InstanceData* instance=nullptr;InstanceData* GetInstanceData()const{return instance;}
    Player* GetPlayer(ObjectGuid g){return players[g.value];}Creature* GetCreature(ObjectGuid);};
struct Motion {unsigned stops=0;void StopOwnedBotMovement(MovementOwner){++stops;}};
struct ThreatManager {std::map<Unit*,float> values;float getThreat(Unit* u){return values[u];}};
struct HostileRefs {Unit* receiver=nullptr;Unit* GetThreatRedirectionTarget(){return receiver;}};
struct Unit {
    unsigned guid=0,entry=19044;Map* map=nullptr;bool alive=true,reach=true,combat=false,worldBoss=true;Unit* victim=nullptr;
    Player* controller=nullptr;ThreatManager threat;float x=0,y=0;bool moving=false;struct Spline {bool finalized=true;bool Finalized(){return finalized;}}spline;Spline* movespline=&spline;
    float GetPositionX()const{return x;}float GetPositionY(){return y;}float GetPositionZ(){return 0;}bool IsMoving(){return moving;}
    virtual ~Unit()=default;
    unsigned GetGUIDLow(){return guid;}ObjectGuid GetObjectGuid(){return guid;}unsigned GetEntry(){return entry;}
    bool IsAlive(){return alive;}bool IsInCombat()const{return combat;}bool IsInMap(Unit* u){return map==u->map;}
    unsigned GetTypeId()const{return 3;}bool IsWorldBoss()const{return worldBoss;}
    Unit* GetVictim(){return victim;}bool CanReachWithMeleeAttack(Unit* u){return u->reach;}
    ThreatManager& getThreatManager(){return threat;}
    Player const* GetControllingPlayer(){return controller;}
};
struct Player:Unit {
    unsigned klass=11;bool heal=false,world=true,teleported=false,md=false,real=false,gm=false;Group* group=nullptr;
    PlayerbotAI* ai=nullptr;HostileRefs refs;Motion motion;float health=100;
    bool IsInWorld(){return world;}bool IsBeingTeleported(){return teleported;}
    bool isRealPlayer()const{return real;}
    bool IsGameMaster()const{return gm;}
    unsigned GetMapId(){return 565;}unsigned GetInstanceId(){return 6;}
    Map* GetMap(){return map;}Group* GetGroup(){return group;}PlayerbotAI* GetPlayerbotAI(){return ai;}
    unsigned getClass(){return klass;}bool HasAura(unsigned id){return id==34477&&md;}
    HostileRefs& getHostileRefManager(){return refs;}
    Motion* GetMotionMaster(){return &motion;}float GetHealthPercent(){return health;}
};
Creature* Map::GetCreature(ObjectGuid g){return boss&&boss->guid==g.value?boss:nullptr;}
struct PlayerbotAI {Player* bot=nullptr;Player* GetBot(){return bot;}static bool IsHeal(Player* p){return p->heal;}static bool IsTank(Player* p){return p->guid<=3;}};
namespace ai::combatmovement {
struct State {ai::tankcarry::State bossCarry;};std::map<Player*,State> states;
State& StateOf(Player* p){return states[p];}
}
namespace ai::tankcarry {
void Stop(Player*,State& s,MovementOwner){s=State();}
}
namespace ai::botmove {
void StopOwned(Player* p,MovementOwner owner){p->GetMotionMaster()->StopOwnedBotMovement(owner);}
unsigned holds=0;
bool Hold(Player*,MovementOwner){++holds;return true;}
}
namespace ai::dpsfsm {
unsigned suspensions=0;
bool SuspendOffense(Player*){++suspensions;return true;}
}
namespace encounterposition {
struct FixedBossPoint {Unit* boss=nullptr;Point center,seat;float tolerance=ai::spread::BossCarryTolerance,arrivalTolerance=.25f;bool requireThreatLead=true,steerHazards=false;};
unsigned calls=0;Player* driver=nullptr;float tolerance=0;
bool seated=false;float arrivalTolerance=0;
bool DriveBossToPoint(PlayerbotAI*,Player* p,FixedBossPoint const& point,MovementOwner,uint32&,uint32&){++calls;driver=p;tolerance=point.tolerance;arrivalTolerance=point.arrivalTolerance;return seated;}
}
struct WorldTimer {static unsigned getMSTime(){return 1;}};
struct Logger {template<class... T>void outString(char const*,T...){}}sLog;
struct PossibleAttackTargetsValue {
    static bool AllowsDamageTarget(Unit*,Player*,bool=false){return true;}
    static bool ProtectStar(Unit*,Player*){return false;}
    static bool ProtectBreakableCC(Unit*,Player*){return false;}
};
namespace ai {
struct PullStrategy {
    enum class OpeningMode {Push,Ranged};
    static PullStrategy* Get(PlayerbotAI*){return nullptr;}
    Unit* GetTarget(){return nullptr;}
    bool HasPendingManualPull(){return false;}
    bool HasAcceptedPlayerPull(){return false;}
    OpeningMode GetOpeningMode(){return OpeningMode::Push;}
    bool IsPullPendingToStart(){return false;}
    bool UsesMeleeFallback(Unit*){return false;}
};
namespace pullback {bool HoldDps(Player*,Unit*){return false;}}
namespace maulgaropening {bool AllowsAttack(Player*,Unit*,Unit*){return true;}}
namespace kaelthas {bool MayFocusPhoenix(Player*,Unit*){return true;}}
namespace wizardofoz {bool ReservedLion(Player*,Unit*){return false;}}
namespace operalovers {bool AllowsDamage(Player*,Unit*){return true;}}
namespace delrissa {bool AllowsDamage(Player*,Unit*){return true;}}
namespace malacrass {bool AllowsDamage(Player*,Unit*){return true;}}
namespace gruul {
using Key=std::pair<unsigned,unsigned>;
struct State {
    bool invalid=false,scatter=false,started=true,initialPositioned=false,stageEntrance=false;ObjectGuid boss;Point center;
    unsigned mainTank=0,offTank=0;
    struct {std::array<unsigned,3> gruulTanks{};unsigned manualMainTank=0;std::map<unsigned,unsigned> gruulHealers;
        struct {std::map<unsigned,int> membership;std::set<unsigned> healers;}plan;}duties;
};
struct Member {struct {bool valid=true;}goal;uint32 carryAt=0,carryLogAt=0,recenterLogAt=0;};
std::map<Key,State> states;
std::recursive_mutex mutex;
@ELIGIBLE@
@SCOPE@
@RESOLVE@
@IN_PROGRESS@
@ENTRANCE_GATE@
@GATE@
@OUTSIDE@
@CLEAR_GATE@
@RAID_INSIDE@
@ENTRANCE_READY@
@IN_ROOM@
@WAIT_AT_GATE@
@FIND@
@MAIN@
@OFF@
@MANUAL_OPENING@
// Sector geometry is tested separately; this fixture exercises tank/threat roles.
void AssignNormalSectors(Player*,State&){}
@REFRESH@
@ACQUIRING@
@DRIVE@
@THREAT@
@PATIENT@
}
namespace targetadmission {
bool AllowsMaulgarTarget(Player*,Unit*,Unit*){return true;}
@CONTROLLER@
@ATTACK@
}
}
unsigned checks=0;
void Check(bool ok,char const* message){++checks;if(!ok)throw std::runtime_error(message);}
struct World {
    Map map;Group group;PlayerbotAI ai;Unit boss;std::array<Player,9> players;
    World(){
        ai::gruul::states.clear();boss.guid=900;boss.map=&map;map.boss=&boss;
        auto& s=ai::gruul::states[{6,1}];s.boss=boss.GetObjectGuid();s.duties.gruulTanks={1,2,3};
        for(unsigned i=0;i<players.size();++i){auto& p=players[i];p.guid=i+1;p.map=&map;p.group=&group;
            p.ai=&ai;p.controller=&p;map.players[p.guid]=&p;group.members.push_back({p.guid});s.duties.plan.membership[p.guid]=0;}
        players[3].klass=CLASS_HUNTER;players[4].heal=true;boss.victim=&players[0];
        for(unsigned i:{4u,6u,7u,8u}){players[i].heal=true;s.duties.plan.healers.insert(i+1);s.duties.gruulHealers[i+1]=i<7?1:2;}
    }
    Player* Main(){return &players[0];}Player* Off(){return &players[1];}
    Player* Hunter(){return &players[3];}Player* Dps(){return &players[5];}
    void Threat(float mt,float ot){boss.threat.values[Main()]=mt;boss.threat.values[Off()]=ot;}
    bool Held(Player* p,bool* controlled=nullptr){bool held=false;
        ai::gruul::ThreatHold(p,&boss,held,controlled);return held;}
    bool Attack(Player* p){return ai::targetadmission::AllowsAttack(p,&boss);}
    auto& State(){return ai::gruul::states[{6,1}];}
};
int main(){try{
    {
        World manual;manual.State().duties.manualMainTank=1;manual.boss.victim=manual.Off();
        Check(ai::gruul::Main(manual.Main(),manual.State())==manual.Main(),"manual MT survives temporary off-tank aggro");
        Check(manual.Attack(manual.Main()),"manual MT can acquire without waiting for off-tank threat");
        manual.Main()->alive=false;
        Check(ai::gruul::Main(manual.Off(),manual.State())==manual.Off(),"dead manual MT releases duty to live holder");
        manual.Main()->alive=true;manual.Main()->world=false;
        Check(ai::gruul::Main(manual.Off(),manual.State())==manual.Off(),"absent manual MT releases duty");
    }
    {
        World split;instance_gruuls_lair instance;split.map.instance=&instance;
        split.State().duties.manualMainTank=1;
        split.Main()->x=163;split.Off()->x=178;split.players[2].x=178;
        split.ai.bot=split.Main();instance.state=IN_PROGRESS;instance.gate.state=GO_STATE_READY;
        Check(ai::gruul::WaitAtClosedGate(&split.ai),"door-side bot pauses during the native encounter");
        Check(ai::botmove::holds==1&&ai::dpsfsm::suspensions==1,"pause stops movement and offense");
        Check(ai::gruul::Main(split.Off(),split.State())==split.Off(),"in-room tank takes over manual MT stranded outside");
        Check(ai::gruul::Off(split.Off(),split.State(),split.Off())==&split.players[2],"off-tank is selected inside");
        split.Main()->real=true;
        Check(!ai::gruul::WaitAtClosedGate(&split.ai),"door pause leaves human control alone");
        split.Main()->real=false;split.ai.bot=split.Off();
        Check(!ai::gruul::WaitAtClosedGate(&split.ai),"in-room bot retains its normal combat update");
        split.ai.bot=split.Main();instance.gate.state=GO_STATE_ACTIVE;
        Check(!ai::gruul::WaitAtClosedGate(&split.ai),"open gate resumes the door-side bot");
        for(auto& player:split.players)player.x=178;
        split.Dps()->real=true;split.Dps()->x=163;
        Check(!ai::gruul::EntranceReady(split.Main(),&split.boss),"a human outside prevents a bot pull");
        split.Dps()->x=178;
        Check(ai::gruul::EntranceReady(split.Main(),&split.boss),"pull admission sees the full team on the inside");
        split.State().stageEntrance=true;
        Check(split.Held(split.Main()),"staging never grants the tank an implicit opener");
        split.boss.combat=true;
        Check(!split.Held(split.Main()),"an active fight engages the main tank");
        instance.gate.state=GO_STATE_READY;instance.state=0;
        Check(!ai::gruul::WaitAtClosedGate(&split.ai),"gate behavior is limited to an active Gruul encounter");
    }
    World w;w.Threat(0,0);
    Check(w.Attack(w.Main()),"main can acquire without initial threat");
    Check(w.Held(w.Off())&&!w.Attack(w.Off()),"off-tank automatic attack waits for main lead");
    Check(!w.Held(&w.players[2])&&w.Attack(&w.players[2]),"reserve tank does not inherit the off-tank threat gate");
    w.boss.worldBoss=false;
    Check(!w.Held(w.Off())&&w.Attack(w.Off()),"off-tank threat gate requires world boss rank");
    w.boss.worldBoss=true;
    ai::gruul::RefreshTankRoles(w.Main(),w.State());
    ai::combatmovement::StateOf(w.Main()).bossCarry.spline=7;
    w.Threat(2000,1000);w.boss.victim=w.Off();
    Check(ai::gruul::Main(w.Main(),w.State())==w.Off(),"native holder immediately becomes main");
    Check(ai::gruul::Off(w.Main(),w.State(),w.Off())==w.Main(),"other bear becomes off before paladin reserve");
    Check(!w.Held(w.Off())&&w.Attack(w.Off()),"new holder builds threat without waiting for original main");
    Check(w.Held(w.Main())&&!w.Attack(w.Main()),"former main is constrained as off-tank");
    ai::gruul::RefreshTankRoles(w.Off(),w.State());
    Check(w.State().mainTank==2&&w.State().offTank==1,"runtime main/off markers switch together");
    Check(!ai::combatmovement::StateOf(w.Main()).bossCarry.spline&&w.Main()->motion.stops==1,"former carry movement released on transfer");
    ai::gruul::Member member;w.ai.bot=w.Off();
    ai::gruul::DriveMain(&w.ai,&w.boss,w.State(),member);
    Check(encounterposition::calls==1&&encounterposition::driver==w.Off(),"actual holder executes central carry driver");
    Check(encounterposition::tolerance==4.0f && encounterposition::arrivalTolerance==2.0f
          && ai::spread::BossDamageTolerance>encounterposition::tolerance,
          "Gruul accepts four-yard boss error and two-yard tank arrival below damage radius");
    w.ai.bot=w.Main();ai::gruul::DriveMain(&w.ai,&w.boss,w.State(),member);
    Check(encounterposition::calls==1,"off-tank waits for native aggro before requesting carry movement");
    w.ai.bot=w.Dps();ai::gruul::DriveMain(&w.ai,&w.boss,w.State(),member);
    Check(encounterposition::calls==1,"unassigned damage role cannot request tank carry movement");
    for(unsigned healer:{4u,6u,7u,8u})
        Check(ai::gruul::FullHealthPatient(&w.players[healer])==(healer<7?w.Main():w.Off()),"two dedicated healers remain on each physical tank after transfer");
    w.State().scatter=true;ai::combatmovement::StateOf(w.Off()).bossCarry.spline=8;
    w.boss.victim=w.Main();ai::gruul::RefreshTankRoles(w.Main(),w.State());
    Check(ai::combatmovement::StateOf(w.Off()).bossCarry.spline==8,"role change does not cancel active Shatter movement");
    w.State().scatter=false;ai::combatmovement::StateOf(w.Off()).bossCarry={};
    w.boss.victim=w.Main();w.Threat(1280,1000);
    Check(w.Held(w.Off())&&!w.Attack(w.Off()),"off-tank holds at lead boundary");
    w.Threat(1281,1000);
    Check(!w.Held(w.Off())&&w.Attack(w.Off()),"off-tank resumes after main lead recovers");
    w.Threat(3000,2700);
    Check(!w.Attack(w.Off())&&!w.Attack(w.Off()),"both restart and existing swing admission keep off-tank held");
    w.Hunter()->md=true;w.Hunter()->refs.receiver=w.Off();w.boss.threat.values[w.Hunter()]=0;
    Check(w.Held(w.Hunter()),"MD to off-tank uses receiving tank threat despite zero hunter threat");
    w.Threat(5000,1000);w.boss.victim=w.Off();
    Check(!w.Held(w.Hunter()),"MD receiver becomes current main with native aggro");
    w.Hunter()->refs.receiver=w.Main();
    Check(w.Held(w.Hunter()),"MD to former main now observes off-tank ceiling");
    w.Hunter()->refs.receiver=w.Off();
    w.boss.victim=w.Main();Check(!w.Held(w.Hunter()),"MD to off-tank resumes with main lead");
    w.Hunter()->refs.receiver=w.Main();w.Threat(0,1000);
    bool controlled=true;Check(!w.Held(w.Hunter(),&controlled)&&!controlled,"MD to main remains unrestricted");
    Check(w.Attack(w.Hunter()),"main MD attack passes native admission");
    w.Hunter()->md=false;w.Threat(5000,2000);w.boss.threat.values[w.Dps()]=1900;
    Check(!w.Held(w.Dps()),"melee DPS no longer carries an encounter-level threat ceiling");
    w.boss.threat.values[w.Dps()]=1000;Check(!w.Held(w.Dps()),"melee DPS resumes below both tanks");
    w.Dps()->reach=false;w.boss.threat.values[w.Dps()]=3000;
    Check(!w.Held(w.Dps()),"ranged DPS uses main threat ceiling");
    w.Threat(5000,0);w.Off()->reach=false;
    Check(!w.Held(w.Dps())&&w.Attack(w.Dps()),"outside melee circle ignores absent off-tank threat");
    w.Dps()->reach=true;
    Check(!w.Held(w.Dps())&&w.Attack(w.Dps()),"melee circle no longer adds a second-tank ceiling");
    w.Dps()->reach=false;w.Off()->reach=true;w.Threat(5000,2000);
    Check(!w.Held(&w.players[4]),"healers remain outside damage threat hold");
    w.boss.x=10;w.boss.threat.values[w.Dps()]=1;
    Check(w.Held(w.Dps())&&!w.Attack(w.Dps()),"carry holds low-threat DPS until actual boss arrival");
    Check(!w.Held(&w.players[4]),"carry leaves healers active");
    w.Hunter()->md=true;w.Hunter()->refs.receiver=w.Main();
    Check(!w.Held(w.Hunter())&&w.Attack(w.Hunter()),"carry does not suppress main-tank misdirection");
    w.Hunter()->md=false;Check(w.Held(w.Hunter()),"hunter returns to carry hold when misdirection expires");
    w.boss.x=0;Check(!w.Held(w.Dps()),"actual boss arrival releases carry DPS hold");
    w.boss.x=5.0f;w.boss.moving=true;w.boss.spline.finalized=false;
    Check(!w.Held(w.Dps())&&w.Attack(w.Dps()),"moving boss at five yards releases low-threat ranged damage");
    w.boss.x=4.99f;
    Check(!w.Held(w.Dps()),"damage stays enabled inside five yards during final centering");
    w.boss.x=5.01f;
    Check(w.Held(w.Dps())&&!w.Attack(w.Dps()),"damage holds outside five yards");
    w.boss.x=4.0f;w.boss.threat.values[w.Dps()]=4000;
    Check(!w.Held(w.Dps()),"five-yard release carries no ordinary threat ceiling");
    w.boss.x=0;w.boss.threat.values[w.Dps()]=1;w.ai.bot=w.Main();
    encounterposition::seated=true;ai::gruul::DriveMain(&w.ai,&w.boss,w.State(),member);
    Check(w.State().initialPositioned,"shared carry completion records first arrival");
    w.boss.x=20;
    Check(!w.Held(w.Dps())&&w.Attack(w.Dps()),"cave-in displacement after first arrival never reopens position damage hold");
    auto calls=encounterposition::calls;encounterposition::seated=false;
    ai::gruul::DriveMain(&w.ai,&w.boss,w.State(),member);
    Check(encounterposition::calls==calls+1,"tank continues carrying after the damage position hold expires");
    w.boss.threat.values[w.Dps()]=4000;
    Check(!w.Held(w.Dps()),"first-arrival latch keeps no per-boss threat ceiling");
    w.State().initialPositioned=false;w.boss.threat.values[w.Dps()]=1;
    Check(w.Held(w.Dps()),"fresh encounter state restores initial position hold");
    w.boss.x=0;w.boss.moving=false;w.boss.spline.finalized=true;
    w.Main()->alive=false;
    Check(w.Attack(w.Off()),"living second bear acquires before reserve after main death");
    w.Off()->alive=false;Check(w.Attack(&w.players[2]),"reserve acquires when both planned bears die");
    w.Off()->alive=true;w.players[2].alive=false;Check(w.Attack(w.Off()),"last living assigned tank can acquire boss");
    w.Main()->alive=true;w.players[2].alive=true;w.Threat(0,1000);
    w.Off()->ai=nullptr;Check(w.Attack(w.Off()),"player without bot AI remains unaffected");
    w.Off()->ai=&w.ai;w.boss.guid=901;bool held=false;
    Check(!ai::gruul::ThreatHold(w.Off(),&w.boss,held)&&w.Attack(w.Off()),"another native boss GUID unaffected");
    w.boss.guid=900;w.boss.entry=18831;Check(w.Attack(w.Off()),"council encounter unaffected");
    w.boss.entry=19044;Map other;w.boss.map=&other;Check(w.Attack(w.Off()),"another map unaffected");
    w.boss.map=&w.map;ai::gruul::states[{6,1}].invalid=true;
    Check(w.Attack(w.Off()),"invalidated ready plan does not retain threat ownership");
    std::cout<<"PASS "<<checks<<" Gruul threat assertions\n";return 0;
}catch(std::exception const& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
