#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/TankCarryPolicy.h"
#include "playerbot/GruulFormation.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <mutex>
#include <vector>
#include <cmath>
#include <limits>
#include <functional>
using uint8=unsigned char;
using uint32=unsigned;
namespace tankcarry=ai::tankcarry;
namespace formation=ai::gruul::formation;
struct Point {float x=0,y=0,z=0;};
struct Map;
struct GameObject {};
struct Unit {bool alive=true,combat=true,moving=false,sameMap=true;unsigned entry=19044,objectGuid=1;Point at;Map* surface=nullptr;Map* GetMap(){return surface;}bool IsInMap(Unit*){return sameMap;}unsigned GetEntry(){return entry;}unsigned GetObjectGuid(){return objectGuid;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}bool IsMoving(){return moving;}float GetPositionX(){return at.x;}float GetPositionY(){return at.y;}float GetPositionZ(){return at.z;}};
Point Position(Unit* u){return u->at;}
struct Player;
struct Creature:Unit {float combinedReach=8;float GetCombinedCombatReach(Unit*,bool,float mod=0){return combinedReach+mod;}Player* victim=nullptr;Player* GetVictim(){return victim;}};
struct Motion {
    unsigned stops=0;
    void StopOwnedBotMovement(MovementOwner){++stops;}
};
constexpr float INVALID_HEIGHT=-100000.0f;
struct Map {
    Creature* boss=nullptr;Creature* GetCreature(unsigned){return boss;}
    float ground=-5.107f;Point query;unsigned heightQueries=0;
    bool lineOfSight=true,blockBossSight=false;
    float GetHeight(float x,float y,float z,bool swim){assert(swim);query={x,y,z};++heightQueries;return ground;}
    bool IsInLineOfSight(float,float,float,float x,float y,float z,bool)
    {return lineOfSight && !(blockBossSight && boss && std::fabs(x-boss->at.x)<0.01f && std::fabs(y-boss->at.y)<0.01f && std::fabs(z-boss->at.z-1.5f)<0.01f);}
};
namespace MaNGOS {
    bool IsValidMapCoord(float x,float y,float z){return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);}
}
struct Player:Unit {
    bool melee=false;unsigned role=1,klass=8;float range=5.0f,healing=40,combinedReach=8,minimumShot=8;Motion motion;Map map;
    unsigned guid=0;bool hazard=false,controlled=false;
    struct Group {unsigned GetId(){return 1;}}group;Group* GetGroup(){return &group;}unsigned GetInstanceId(){return 1;}unsigned GetGUIDLow(){return guid;}float GetPositionX(){return at.x;}float GetPositionY(){return at.y;}
    bool CanReachWithMeleeAttack(Unit*){return melee;}
    float GetCombatReach(){return 1.5f;}float GetCombinedCombatReach(Unit*,bool){return combinedReach;}
    unsigned getClass(){return klass;}
    Motion* GetMotionMaster(){return &motion;}Map* GetMap(){return &map;}
};
struct PlayerbotAI {Player* bot=nullptr;Player* GetBot(){return bot;}};
struct RouteState {ai::tankcarry::State bossCarry;};
namespace ai::combatmovement {
    std::map<Player*,RouteState> routes;
    RouteState& StateOf(Player* p){return routes[p];}
}
namespace partypos {
    constexpr unsigned ROLE_HEALER=4;
    uint8 RoleOf(Player* p,Unit*){return p->role;}
    float UsableCombatCenterRange(Player* p,Unit*,uint8,bool=false){return p->range;}
    float UsableCombatRange(Player* p,Unit*,uint8){return p->range;}
    float HunterMinimumShotCenterRange(Player* p,Unit*){return p->minimumShot;}
    bool SafeFromHazards(Player* p,float,float){return !p->hazard;}
    // INSERT_TERRAIN
}
namespace dpsfsm {float HealingTargetRange(Player* p){return p->healing;}}
namespace ai::tankcarry {
    unsigned stops=0;
    void Stop(Player*,State& state,MovementOwner){++stops;state=State();}
}
namespace encounterposition {
    struct FixedBossPoint {Unit* boss=nullptr;Point center,seat;float tolerance=2,arrivalTolerance=.25f;bool requireThreatLead=true,steerHazards=false;};
    unsigned calls=0;FixedBossPoint last;
    bool DriveBossToPoint(PlayerbotAI*,Player*,FixedBossPoint const& point,MovementOwner owner,uint32&,uint32&){
        assert(owner==MovementOwner::BossMechanic && !point.requireThreatLead && point.steerHazards);++calls;last=point;return false;
    }
}
struct Goal {Point point;bool valid=true;};
struct Member {Goal goal;unsigned carryAt=0,carryLogAt=0,recenterLogAt=0;struct {struct {unsigned guid=0;bool healer=false;}member;bool human=false;}role;bool inner=false,normalActive=false,normalPlanned=false,normalArrived=false;unsigned sector=0,seatRank=0,seatCount=1;Point normalPlanPoint;Goal normalGoal{Point{},false};};
constexpr float MELEE_LEEWAY=2.6666667f;
namespace WorldTimer {unsigned getMSTime(){return 100;}}
struct Logger {template<class... A>void outString(char const*,A...) {}} sLog;
namespace hazard {
 enum class HazardKind {ScriptPoint};
 constexpr float HAZARD_MARGIN=1;
 struct Hazard {HazardKind kind=HazardKind::ScriptPoint;float x=0,y=0,z=0,radius=0;Hazard()=default;Hazard(Point p,float r):x(p.x),y(p.y),z(p.z),radius(r) {}};
 bool HazardBlocks(Player*,Hazard const& h,float x,float y,float){return std::hypot(x-h.x,y-h.y)<=h.radius+HAZARD_MARGIN;}
}

struct State {
    Player* main=nullptr;Player* off=nullptr;bool normalLayoutReady=true;unsigned boss=1;Point center;
    bool scatter=false,invalid=false,initialPositioned=false;
    std::vector<Member> members;
    std::vector<formation::LayoutMember> failedLayout;
    unsigned normalLayoutTryAt=0,layoutGroundFailedAt=0,layoutSearches=0,layoutCached=0;
    std::vector<hazard::Hazard> hazards;
    struct {std::map<unsigned,unsigned> gruulHealers;}duties;
};
bool Controlled(Player* p){return p->controlled;}
bool InHazard(Player* p,State const&){return p->hazard;}
namespace scatter {float Distance(Point a,Point b){float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return std::sqrt(x*x+y*y+z*z);}}
State* bound=nullptr;std::recursive_mutex mutex;
bool Eligible(Player* player){return player;}
State* Find(Player*){return bound && !bound->invalid?bound:nullptr;}
Player* Main(Player*,State const& s){return s.main;}
Player* Off(Player*,State const& s,Player*){return s.off;}
std::map<unsigned,Player*> players;
Player* Resolve(Player*,unsigned guid){auto it=players.find(guid);return it==players.end()?nullptr:it->second;}
Player* ResolveInRoom(Player* scope,unsigned guid,GameObject const*){return Resolve(scope,guid);}
constexpr unsigned CLASS_HUNTER=3;
bool covered=true;
bool NormalCovered(Player*,Player*,Point,State const&,Creature*,Member const&){return covered;}
Point NormalPoint(Player*,Member const&,Creature*,State const&);
namespace botmove {void StopOwned(Player* p,MovementOwner owner){p->GetMotionMaster()->StopOwnedBotMovement(owner);}}
// INSERT_PRODUCTION
unsigned checks=0;
void Check(bool result,char const* label=""){++checks;if(!result){std::fprintf(stderr,"failed check %u %s\n",checks,label);std::abort();}}
int main(){
    Creature boss;Player main,off,dps;State state;state.main=&main;state.off=&off;state.center={237.403f,357.981f,-3.4f};
    bound=&state;main.map.boss=off.map.boss=dps.map.boss=&boss;PlayerbotAI ai{&main};Member member;
    Check(OwnsFormation(&main,&boss));Check(OwnsFormation(&off,&boss));
    off.hazard=true;off.controlled=true;
    Check(OwnsFormation(&off,&boss));Check(!OwnsPosition(&off));
    off.hazard=false;off.controlled=false;
    Creature other;other.objectGuid=2;
    Check(!OwnsFormation(&main,&other));Check(!OwnsFormation(nullptr,&boss));
    boss.combat=false;Check(!OwnsFormation(&main,&boss));boss.combat=true;
    boss.sameMap=false;Check(!OwnsFormation(&main,&boss));boss.sameMap=true;
    bound=nullptr;Check(!OwnsFormation(&main,&boss));bound=&state;
    // Lost aggro and out-of-range pickup leave ordinary chase and threat recovery free.
    boss.victim=&off;main.melee=false;
    Check(AcquiringMain(&main,&boss,state));Check(!OwnsPosition(&main));Check(!OwnsPosition(&off));
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(tankcarry::stops==1);Check(!member.goal.valid);
    boss.victim=&main;
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(!OwnsPosition(&main));
    // A native chase gap during our short carry step must not interrupt that step.
    auto& carry=ai::combatmovement::StateOf(&main).bossCarry;carry.spline=7;
    Check(!AcquiringMain(&main,&boss,state));Check(!OwnsPosition(&main));
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==1);Check(carry.spline==7);
    carry.spline=0;carry.needsThreat=true;
    Check(AcquiringMain(&main,&boss,state));DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==1);
    Check(!carry.needsThreat);
    carry.needsThreat=false;main.melee=true;
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==2);
    Check(encounterposition::last.boss==&boss);Check(encounterposition::last.center.x==state.center.x);
    Check(encounterposition::last.seat.x==state.center.x-7);
    boss.victim=&off;state.scatter=true;Check(OwnsPosition(&main));state.scatter=false;
    // Ordinary healer/DPS positioning is free throughout combat; only Shatter
    // takes full ownership. The tank carry separately reserves its own spline.
    Check(!OwnsPosition(&off));Check(!OwnsPosition(&dps));
    state.scatter=true;Check(OwnsPosition(&off));Check(OwnsPosition(&dps));
    boss.alive=false;Check(!OwnsPosition(&off));boss.alive=true;state.scatter=false;
    // A verified normal seat suppresses ordinary positioning, while tank carry,
    // native control and live cave-in escape remain available.
    boss.at=state.center;off.guid=2;Member normal;normal.inner=true;normal.role.member.guid=2;normal.normalActive=true;state.members.push_back(normal);
    Check(OwnsPosition(&off));Check(!OwnsPosition(&main));
    off.hazard=true;Check(!OwnsPosition(&off));off.hazard=false;
    off.controlled=true;Check(!OwnsPosition(&off));off.controlled=false;
    boss.moving=true;Check(OwnsPosition(&off));boss.moving=false;
    boss.at.x+=1;Check(OwnsPosition(&off));boss.at=state.center;
    state.members[0].normalActive=false;Check(!OwnsPosition(&off));
    // Native spawn Z can be above the walkable floor. Bind keeps the prescribed
    // XY and resolves Z through the production TerrainOK -> Map::GetHeight path.
    Point const spawn{237.403f,357.981f,-3.408f};boss.at=spawn;boss.surface=&main.map;
    state.members[0].normalActive=true;state.center=spawn;
    boss.at={237.370f,357.999f,-5.107f};
    Check(scatter::Distance(boss.at,state.center)>1.69f);Check(OwnsPosition(&off));
    boss.at=spawn;Check(BindCenter(&boss,state.center,&state));
    Check(state.center.x==spawn.x && state.center.y==spawn.y && state.center.z==-5.107f);
    Check(main.map.query.x==spawn.x && main.map.query.y==spawn.y && main.map.query.z==spawn.z);
    boss.at={237.370f,357.999f,-5.107f};Check(scatter::Distance(boss.at,state.center)<0.04f);Check(OwnsPosition(&off));
    // Three-dimensional carry distance remains separate from normal movement.
    boss.at.z+=0.6f;Check(scatter::Distance(boss.at,state.center)>0.5f);Check(OwnsPosition(&off));boss.at.z-=0.6f;
    Point rejected;boss.at=spawn;
    main.map.ground=INVALID_HEIGHT;Check(!BindCenter(&boss,rejected,&state));Check(state.invalid);Check(!OwnsPosition(&off));
    state.invalid=false;main.map.ground=std::numeric_limits<float>::quiet_NaN();
    Check(!BindCenter(&boss,rejected,&state));Check(state.invalid);
    state.invalid=false;main.map.ground=-5.107f;boss.at.x=std::numeric_limits<float>::quiet_NaN();
    unsigned const beforeInvalid=main.map.heightQueries;
    Check(!BindCenter(&boss,rejected,&state));Check(state.invalid);Check(main.map.heightQueries==beforeInvalid);
    state.invalid=false;
    MovementOwnership ownership;ownership.Commit(MovementOwner::ManualPull);
    Check(ownership.Reserve(MovementOwner::BossMechanic));ownership.Commit(MovementOwner::BossMechanic);
    for(auto lower:{MovementOwner::Combat,MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::Reaction,
        MovementOwner::CastAvoidance,MovementOwner::Escape,MovementOwner::ManualPull})Check(!ownership.MaySubmit(lower));
    Check(ownership.MaySubmit(MovementOwner::Native));
    ownership.Release(MovementOwner::BossMechanic);Check(ownership.MaySubmit(MovementOwner::Combat));
    // Carry DPS holding (Opening) must not stop the independent spread spline.
    ownership.Commit(MovementOwner::Seat);ownership.BeginUpdate();Check(!ownership.MaySubmit(MovementOwner::Opening));
    ownership.Release(MovementOwner::Seat);Check(ownership.Reserve(MovementOwner::Seat));
    Check(!ownership.MaySubmit(MovementOwner::Opening));Check(ownership.MaySubmit(MovementOwner::BossMechanic));
    // Normal combat is a sector/range policy, not a pairwise eight-yard gate.
    Player walker,peer;walker.guid=10;peer.guid=20;players[20]=&peer;
    State spacing;spacing.main=&main;Member neighbor;neighbor.role.member.guid=20;spacing.members.push_back(neighbor);
    walker.at={0,0,0};Member reached;reached.normalGoal={walker.at,true};peer.at={8,0,0};
    Check(NormalArrived(&walker,reached,spacing));
    peer.at={1,0,0};Check(NormalArrived(&walker,reached,spacing),"nearby peer cannot invalidate normal arrival");
    peer.at={8,0,0};reached.normalGoal.point.x=1;Check(!NormalArrived(&walker,reached,spacing));
    reached.normalGoal.point=walker.at;reached.normalGoal.valid=false;Check(!NormalArrived(&walker,reached,spacing));
    for(unsigned sector=0;sector<formation::Sectors;++sector)
    {
        reached.sector=sector;float a=formation::Angle(sector,0,1);
        Point point{25*std::cos(a),25*std::sin(a),0};
        Check(NormalSectorAllowed(point,spacing,&boss,reached),"the actor's own bearing is admitted");
        reached.sector=(sector+1)%formation::Sectors;
        Check(!NormalSectorAllowed(point,spacing,&boss,reached),"wrong sector still requires relocation");
    }
    // Opening routes use the final center before the boss is seated. Live
    // Hurtful reach still excludes destinations throughout the carry.
    State endpoint;endpoint.main=&main;endpoint.center={0,0,0};
    Player ranged,tank,healer;ranged.guid=101;tank.guid=102;healer.guid=103;
    for(Player* p:{&ranged,&tank,&healer}){p->map.boss=&boss;p->map.ground=0;p->range=35;players[p->guid]=p;}
    healer.range=40;healer.at={0,0,0};
    Member support;support.role.member.guid=healer.guid;support.role.member.healer=true;support.sector=2;
    support.normalPlanned=true;support.normalPlanPoint={-5,10,0};endpoint.members.push_back(support);
    boss.at={25,0,0};boss.moving=true;
    Member rangedSeat;rangedSeat.role.member.guid=ranged.guid;rangedSeat.sector=2;
    rangedSeat.normalPlanned=true;rangedSeat.normalPlanPoint={-29.5f,0,0};
    Point far=NormalPoint(&ranged,rangedSeat,&boss,endpoint);
    Check(std::fabs(scatter::Distance(far,endpoint.center)-33.5f)<0.001f && far.z==0,"ranged seat uses sustained range with movement margin");
    Check(boss.IsMoving() && scatter::Distance(Position(&boss),endpoint.center)>20,"boss remains outside final center during carry");
    Check(scatter::Distance(far,Position(&boss))>ranged.range,"far endpoint is outside temporary live boss range");
    ranged.map.blockBossSight=true;
    Check(NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"opening route does not wait for live boss LOS");
    ranged.map.blockBossSight=false;Check(NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"opening route starts before live boss enters spell range");
    endpoint.initialPositioned=true;
    Check(!NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"after initial carry live spell range controls normal seats");
    boss.at={0,0,0};Check(NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"in-range final position remains usable");boss.at={25,0,0};
    boss.at={1,0,0};ranged.map.blockBossSight=true;
    Check(!NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"in-range endpoint still requires LOS to the live boss");
    ranged.map.blockBossSight=false;boss.at={25,0,0};
    Member tankSeat;tankSeat.role.member.guid=tank.guid;tankSeat.inner=true;tankSeat.normalPlanned=true;tankSeat.normalPlanPoint={7,0,0};
    Point tankPoint=NormalPoint(&tank,tankSeat,&boss,endpoint);
    endpoint.off=&tank;
    Check(scatter::Distance(tankPoint,Position(&boss))<tank.combinedReach,"off tank fixed anchor stays in live boss melee range");
    boss.at.x+=3;Check(NormalPoint(&tank,tankSeat,&boss,endpoint).x==35,"off tank anchor follows moving boss");boss.at.x-=3;
    Point wrongTankPoint{boss.at.x-7,0,0};Check(!NormalEndpoint(&tank,wrongTankPoint,endpoint,&boss,tankSeat),"off tank rejects other melee slots");
    Check(NormalPositionAllowed(&tank,endpoint) && NormalEndpoint(&tank,tankPoint,endpoint,&boss,tankSeat),"off-tank seven-yard center slot is assignable during carry");
    healer.at={-30,0,0};
    Check(!NormalEndpoint(&tank,tankPoint,endpoint,&boss,tankSeat),"off tank still needs planned or live healing coverage");
    healer.at={0,0,0};
    endpoint.initialPositioned=false;
    Point outside{-34.5f,0,0};Check(!NormalEndpoint(&ranged,outside,endpoint,&boss,rangedSeat),"final maximum range still blocks endpoint");
    Point liveMelee{25,0,0};Check(!NormalEndpoint(&ranged,liveMelee,endpoint,&boss,rangedSeat),"opening destination stays outside live melee circle");
    Point finalMelee{5,0,0};Check(!NormalEndpoint(&ranged,finalMelee,endpoint,&boss,rangedSeat),"opening destination stays outside final melee circle");
    endpoint.initialPositioned=true;
    boss.at={0,0,0};boss.combinedReach=4;
    ranged.klass=CLASS_HUNTER;Point tooClose{7.5f,0,0};
    Check(!NormalEndpoint(&ranged,tooClose,endpoint,&boss,rangedSeat),"hunter native minimum range still blocks endpoint");
    Point shot{8.5f,0,0};Check(NormalEndpoint(&ranged,shot,endpoint,&boss,rangedSeat),"hunter minimum-range boundary remains usable");ranged.klass=8;
    boss.combinedReach=8;
    ranged.hazard=true;Check(!NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"common hazard cache still blocks endpoint");ranged.hazard=false;
    endpoint.hazards.push_back({far,4});Check(!NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"native cave-in circle still blocks endpoint");endpoint.hazards.clear();
    endpoint.members[0].normalPlanPoint={far.x+7.999f,0,0};
    Check(NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"planned peer inside eight yards does not block normal output");
    endpoint.members[0].normalPlanPoint=support.normalPlanPoint;
    ranged.map.lineOfSight=false;Check(!NormalEndpoint(&ranged,far,endpoint,&boss,rangedSeat),"live boss LOS still blocks endpoint");ranged.map.lineOfSight=true;
    Point healerSeat=support.normalPlanPoint;covered=false;
    Check(!NormalEndpoint(&healer,healerSeat,endpoint,&boss,support),"healer coverage gate remains active");covered=true;
    // A bot patient's future slot also bounds backup healer candidates. A live
    // carry position cannot shrink that radius; human patients stay live.
    boss.at={0,0,0};endpoint.members.push_back(tankSeat);endpoint.duties.gruulHealers[healer.guid]=tank.guid;tank.at={60,0,0};
    Check(std::fabs(NormalRadius(&healer,support,&boss,endpoint,formation::Pi)-31.5f)<0.001f,"backup healer radius follows bot patient's planned seven-yard slot");
    endpoint.members.back().normalGoal={Point{5,0,0},true};
    Check(std::fabs(NormalRadius(&healer,support,&boss,endpoint,formation::Pi)-33.5f)<0.001f,"valid patient goal precedes planned board slot");
    endpoint.members.back().role.human=true;
    Check(NormalRadius(&healer,support,&boss,endpoint,formation::Pi)==0,"human patient keeps actual range reference");

    // Native Hurtful Strike uses horizontal boss reach even across a Z gap.
    endpoint.members.clear();endpoint.off=nullptr;boss.at={0,0,0};
    Player safeHealer;safeHealer.guid=104;safeHealer.range=100;safeHealer.map.ground=0;players[104]=&safeHealer;
    Member cover;cover.role.member.guid=104;cover.role.member.healer=true;cover.normalPlanned=true;cover.normalPlanPoint={30,0,0};endpoint.members.push_back(cover);
    Point reachEdge{HurtfulClearance(&ranged,&boss),0,100};ranged.map.ground=0;ranged.range=100;
    Check(!NormalEndpoint(&ranged,reachEdge,endpoint,&boss,rangedSeat),"native horizontal reach plus leeway rejects ranged edge");
    Member healSeat=rangedSeat;healSeat.role.member.healer=true;
    Check(!NormalEndpoint(&ranged,reachEdge,endpoint,&boss,healSeat),"same native boundary protects healers");
    Check(std::fabs(HurtfulClearance(&ranged,&boss)-boss.combinedReach-MELEE_LEEWAY-formation::ArrivalTolerance)<0.001f,"moving melee leeway retained");
    reachEdge.x+=1;Check(NormalEndpoint(&ranged,reachEdge,endpoint,&boss,rangedSeat),"outside native clearance admitted");
    auto zones=NormalHazards(&ranged,&boss,endpoint,rangedSeat);
    Check(zones.size()==1 && hazard::HazardBlocks(&ranged,zones.back(),0,0,100),"full routes receive horizontal boss exclusion circle");
    Check(NormalHazards(&tank,&boss,endpoint,tankSeat).empty(),"melee tanks do not flee the boss");
    // All five actors in a party keep separate bearings on return from Shatter.
    State board;std::vector<Player> raid(25);std::vector<formation::LayoutMember> roster;
    for(unsigned i=0;i<25;++i){raid[i].guid=200+i;raid[i].range=40;raid[i].combinedReach=14;players[200+i]=&raid[i];Member m;m.role.member.guid=200+i;m.sector=i/5;m.inner=(i==0||i==5||i==10);m.role.member.healer=(i%5==1);m.seatRank=i%5;m.seatCount=5;board.members.push_back(m);roster.push_back({200+i,i/5,m.inner,m.role.member.healer,m.inner?0.0f:20.0f,40});}
    auto layout=formation::Layout(roster);Check(layout.size()==25,"safe board supports all 25 members");
    for(auto const& seat:layout)for(auto& m:board.members)if(m.role.member.guid==seat.guid){m.normalPlanned=true;m.normalPlanPoint={seat.x,seat.y,0};players[seat.guid]->at=m.normalPlanPoint;}
    board.main=&raid[10];board.off=&raid[0];
    auto const mainSeat=board.members[10].normalPlanPoint;auto const offSeat=board.members[0].normalPlanPoint;
    auto before=NormalCandidates(&raid[17],&boss,board,board.members[17]);
    auto peerCandidates=NormalCandidates(&raid[18],&boss,board,board.members[18]);
    Check(!NormalSectorAllowed(peerCandidates.front(),board,&boss,board.members[17]),"a party member cannot take their peer's bearing");
    Check(!NormalSectorAllowed(before.front(),board,&boss,board.members[18]),"party bearings are exclusive in both directions");
    Check(std::fabs(scatter::Distance(before.front(),board.center)-38.5f)<0.001f,"first ranged route starts at the outside of the cast range");
    Check(scatter::Distance(before.front(),peerCandidates.front())>4,"actors at range do not use the same point");
    Check(scatter::Distance(before.front(),board.center)>scatter::Distance(before.back(),board.center),"inside candidates follow the maximum-range candidates");
    board.members[18].normalGoal={before.front(),true};
    Check(!formation::Separated(before.front(),NormalOccupiedSeats(&raid[17],board,nullptr),4),"an in-flight seat is reserved before its actor arrives");
    board.members[18].normalGoal.valid=false;board.members[18].role.human=true;raid[18].at=before.front();
    Check(!formation::Separated(before.front(),NormalOccupiedSeats(&raid[17],board,nullptr),4),"a real member's current position claims the seat");
    board.members[18].role.human=false;
    Check(formation::Separated(before.front(),NormalOccupiedSeats(&raid[17],board,nullptr),4),"a roaming bot does not claim a new seat by crossing it");
    ReassignNearestMeleeSlots(&raid[1],&boss,board);
    Point after=NormalPoint(&raid[17],board.members[17],&boss,board);
    Check(scatter::Distance(after,before.front())<0.001f,"Shatter preserves the ranged party bearing and radius");
    Check(board.members[10].normalPlanPoint.x==mainSeat.x && board.members[0].normalPlanPoint.x==offSeat.x,"fixed tank anchors excluded from nearest reassignment");
    raid[2].range=24;raid[2].at=board.members[3].normalPlanPoint;raid[3].at=board.members[2].normalPlanPoint;
    ReassignNearestMeleeSlots(&raid[1],&boss,board);
    Point shortSeat=NormalCandidates(&raid[2],&boss,board,board.members[2]).front();
    Check(std::fabs(scatter::Distance(shortSeat,Position(&boss))-22.5f)<0.001f,"short caster uses its own sustained spell range after Slam");
    auto offSlots=NormalCandidates(board.off,&boss,board,board.members[0]);Check(offSlots.size()==1 && offSlots[0].x==boss.at.x+7,"off tank pursues its single fixed anchor");

    State blocked=board;
    blocked.normalLayoutReady=false;
    raid[2].range=10;
    Check(!BuildNormalLayout(&raid[1],&boss,blocked,1000),"short range makes the full board infeasible");
    unsigned const initialQueries=raid[1].map.heightQueries;
    for(unsigned now=2000;now<=30000;now+=1000)
        Check(!BuildNormalLayout(&raid[1],&boss,blocked,now),"identical infeasible ranges remain cached");
    Check(blocked.layoutSearches==1 && blocked.layoutCached==29,"unchanged ranges run the solver once across 30 layout checks");
    Check(raid[1].map.heightQueries==initialQueries,"range failure requires no ground queries");

    raid[2].range=40;
    raid[1].map.ground=INVALID_HEIGHT;
    Check(!BuildNormalLayout(&raid[1],&boss,blocked,31000),"changed usable range retries and finds a ground failure");
    Check(raid[1].map.heightQueries==initialQueries+1);
    raid[1].map.ground=0;
    Check(!BuildNormalLayout(&raid[1],&boss,blocked,32000),"ground failure is cached briefly");
    Check(raid[1].map.heightQueries==initialQueries+1);
    Check(BuildNormalLayout(&raid[1],&boss,blocked,41000),"retry can recover when dynamic ground becomes available");
    Check(blocked.normalLayoutReady && blocked.failedLayout.empty());
    std::printf("%u checks passed\n",checks);
}
