#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/TankCarryPolicy.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <mutex>
#include <vector>
#include <cmath>
#include <limits>
using uint8=unsigned char;
using uint32=unsigned;
namespace tankcarry=ai::tankcarry;
struct Point {float x=0,y=0,z=0;};
struct Map;
struct Unit {bool alive=true,combat=true,moving=false;Point at;Map* surface=nullptr;Map* GetMap(){return surface;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}bool IsMoving(){return moving;}};
Point Position(Unit* u){return u->at;}
struct Player;
struct Creature:Unit {Player* victim=nullptr;Player* GetVictim(){return victim;}};
struct Motion {
    unsigned stops=0;
    void StopOwnedBotMovement(MovementOwner){++stops;}
};
constexpr float INVALID_HEIGHT=-100000.0f;
struct Map {
    Creature* boss=nullptr;Creature* GetCreature(unsigned){return boss;}
    float ground=-5.107f;Point query;unsigned heightQueries=0;
    float GetHeight(float x,float y,float z,bool swim){assert(swim);query={x,y,z};++heightQueries;return ground;}
};
namespace MaNGOS {
    bool IsValidMapCoord(float x,float y,float z){return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);}
}
struct Player:Unit {
    bool melee=false;unsigned role=1;float range=5.0f,healing=40;Motion motion;Map map;
    unsigned guid=0;bool hazard=false,controlled=false;
    unsigned GetGUIDLow(){return guid;}float GetPositionX(){return at.x;}float GetPositionY(){return at.y;}
    bool CanReachWithMeleeAttack(Unit*){return melee;}
    Motion* GetMotionMaster(){return &motion;}Map* GetMap(){return &map;}
};
struct PlayerbotAI {Player* bot=nullptr;Player* GetBot(){return bot;}};
struct RouteState {ai::tankcarry::State bossCarry;};
namespace dungeonroute {
    std::map<Player*,RouteState> routes;
    RouteState& StateOf(Player* p){return routes[p];}
}
namespace partypos {
    constexpr unsigned ROLE_HEALER=4;
    uint8 RoleOf(Player* p,Unit*){return p->role;}
    float UsableCombatCenterRange(Player* p,Unit*,uint8,bool){return p->range;}
    bool SafeFromHazards(Player* p,float,float){return !p->hazard;}
    // INSERT_TERRAIN
}
namespace dpsfsm {float HealingTargetRange(Player* p){return p->healing;}}
namespace ai::tankcarry {
    unsigned stops=0;
    void Stop(Player*,State& state,MovementOwner){++stops;state=State();}
}
namespace encounterposition {
    struct FixedBossPoint {Unit* boss=nullptr;Point center,seat;bool requireThreatLead=true,steerHazards=false;};
    unsigned calls=0;FixedBossPoint last;
    bool DriveBossToPoint(PlayerbotAI*,Player*,FixedBossPoint const& point,MovementOwner owner,uint32&,uint32&){
        assert(owner==MovementOwner::BossMechanic && !point.requireThreatLead && point.steerHazards);++calls;last=point;return false;
    }
}
struct Goal {bool valid=true;};
struct Member {Goal goal;unsigned carryAt=0,carryLogAt=0;struct {struct {unsigned guid=0;}member;}role;bool normalActive=false;};
struct State {Player* main=nullptr;unsigned boss=1;Point center;bool scatter=false,invalid=false;std::vector<Member> members;};
bool Controlled(Player* p){return p->controlled;}
bool InHazard(Player* p,State const&){return p->hazard;}
namespace scatter {float Distance(Point a,Point b){float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return std::sqrt(x*x+y*y+z*z);}}
State* bound=nullptr;std::recursive_mutex mutex;
State* Find(Player*){return bound && !bound->invalid?bound:nullptr;}
Player* Main(Player*,State const& s){return s.main;}
// INSERT_PRODUCTION
unsigned checks=0;
void Check(bool result){++checks;if(!result){std::fprintf(stderr,"failed check %u\n",checks);std::abort();}}
int main(){
    Creature boss;Player main,off,dps;State state;state.main=&main;state.center={237.403f,357.981f,-3.4f};
    bound=&state;main.map.boss=off.map.boss=dps.map.boss=&boss;PlayerbotAI ai{&main};Member member;
    // Lost aggro and out-of-range pickup leave ordinary chase and threat recovery free.
    boss.victim=&off;main.melee=false;
    Check(AcquiringMain(&main,&boss,state));Check(!OwnsPosition(&main));Check(!OwnsPosition(&off));
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(tankcarry::stops==1);Check(!member.goal.valid);
    boss.victim=&main;
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(!OwnsPosition(&main));
    // A native chase gap during our short carry step must not interrupt that step.
    auto& carry=dungeonroute::StateOf(&main).bossCarry;carry.spline=7;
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
    // native control, boss relocation and live cave-in escape remain available.
    boss.at=state.center;off.guid=2;Member normal;normal.role.member.guid=2;normal.normalActive=true;state.members.push_back(normal);
    Check(OwnsPosition(&off));Check(!OwnsPosition(&main));
    off.hazard=true;Check(!OwnsPosition(&off));off.hazard=false;
    off.controlled=true;Check(!OwnsPosition(&off));off.controlled=false;
    boss.moving=true;Check(!OwnsPosition(&off));boss.moving=false;
    boss.at.x+=1;Check(!OwnsPosition(&off));boss.at=state.center;
    state.members[0].normalActive=false;Check(!OwnsPosition(&off));
    // Native spawn Z can be above the walkable floor. Bind keeps the prescribed
    // XY and resolves Z through the production TerrainOK -> Map::GetHeight path.
    Point const spawn{237.403f,357.981f,-3.408f};boss.at=spawn;boss.surface=&main.map;
    state.members[0].normalActive=true;state.center=spawn;
    boss.at={237.370f,357.999f,-5.107f};
    Check(scatter::Distance(boss.at,state.center)>1.69f);Check(!OwnsPosition(&off));
    boss.at=spawn;Check(BindCenter(&boss,state.center,&state));
    Check(state.center.x==spawn.x && state.center.y==spawn.y && state.center.z==-5.107f);
    Check(main.map.query.x==spawn.x && main.map.query.y==spawn.y && main.map.query.z==spawn.z);
    boss.at={237.370f,357.999f,-5.107f};Check(scatter::Distance(boss.at,state.center)<0.04f);Check(OwnsPosition(&off));
    // Vertical displacement still fails the unchanged three-dimensional 0.5 gate.
    boss.at.z+=0.6f;Check(!OwnsPosition(&off));boss.at.z-=0.6f;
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
    std::printf("%u checks passed\n",checks);
}
