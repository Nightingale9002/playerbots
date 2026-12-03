#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/TankCarryPolicy.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <mutex>
using uint8=unsigned char;
using uint32=unsigned;
namespace tankcarry=ai::tankcarry;
struct Point {float x=0,y=0,z=0;};
struct Unit {bool alive=true,combat=true;Point at;bool IsAlive(){return alive;}bool IsInCombat(){return combat;}};
Point Position(Unit* u){return u->at;}
struct Player;
struct Creature:Unit {Player* victim=nullptr;Player* GetVictim(){return victim;}};
struct Motion {
    unsigned stops=0;
    void StopOwnedBotMovement(MovementOwner){++stops;}
};
struct Map {Creature* boss=nullptr;Creature* GetCreature(unsigned){return boss;}};
struct Player:Unit {
    bool melee=false;unsigned role=1;float range=5.0f,healing=40;Motion motion;Map map;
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
}
namespace dpsfsm {float HealingTargetRange(Player* p){return p->healing;}}
namespace ai::tankcarry {
    unsigned stops=0;
    void Stop(Player*,State& state,MovementOwner){++stops;state=State();}
}
namespace encounterposition {
    struct FixedBossPoint {Unit* boss=nullptr;Point center,seat;};
    unsigned calls=0;FixedBossPoint last;
    bool DriveBossToPoint(PlayerbotAI*,Player*,FixedBossPoint const& point,MovementOwner owner,uint32&,uint32&){
        assert(owner==MovementOwner::Mechanic);++calls;last=point;return false;
    }
}
struct Goal {bool valid=true;};
struct Member {Goal goal;unsigned carryAt=0,carryLogAt=0;};
struct State {Player* main=nullptr;unsigned boss=1;Point center;bool scatter=false;};
State* bound=nullptr;std::recursive_mutex mutex;
State* Find(Player*){return bound;}
Player* Main(Player*,State const& s){return s.main;}
// INSERT_PRODUCTION
unsigned checks=0;
void Check(bool result){++checks;if(!result){std::fprintf(stderr,"failed check %u\n",checks);std::abort();}}
int main(){
    Creature boss;Player main,off,dps;State state;state.main=&main;state.center={237.403f,357.981f,-3.4f};
    bound=&state;main.map.boss=off.map.boss=dps.map.boss=&boss;PlayerbotAI ai{&main};Member member;
    // Lost aggro and out-of-range pickup leave ordinary chase and threat recovery free.
    boss.victim=&off;main.melee=false;
    Check(AcquiringMain(&main,&boss,state));Check(!OwnsPosition(&main));Check(OwnsPosition(&off));
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(tankcarry::stops==1);Check(!member.goal.valid);
    boss.victim=&main;
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==0);Check(!OwnsPosition(&main));
    // A native chase gap during our short carry step must not interrupt that step.
    auto& carry=dungeonroute::StateOf(&main).bossCarry;carry.spline=7;
    Check(!AcquiringMain(&main,&boss,state));Check(OwnsPosition(&main));
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==1);Check(carry.spline==7);
    carry.spline=0;carry.needsThreat=true;
    Check(!AcquiringMain(&main,&boss,state));DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==2);
    carry.needsThreat=false;main.melee=true;
    DriveMain(&ai,&boss,state,member);Check(encounterposition::calls==3);
    Check(encounterposition::last.boss==&boss);Check(encounterposition::last.center.x==state.center.x);
    Check(encounterposition::last.seat.x==state.center.x-7);
    boss.victim=&off;state.scatter=true;Check(OwnsPosition(&main));state.scatter=false;
    // Ranges supplied by the actual role/spell resolver define the outer edge.
    dps.range=38;Check(NormalRadius(&dps,&boss)==37);
    dps.range=5;Check(NormalRadius(&dps,&boss)==4);
    boss.at={192.65f,366.4f,-3.35f};dps.range=38;
    Point target=NormalTarget(&dps,&boss,state.center,{state.center.x+38,state.center.y,state.center.z});
    Check(std::fabs(target.x-(boss.at.x+37))<.001f);Check(target.y==boss.at.y);Check(target.z==boss.at.z);
    dps.role=partypos::ROLE_HEALER;Check(NormalRadius(&dps,&boss)==38);
    MovementOwnership ownership;ownership.Commit(MovementOwner::ManualPull);
    Check(ownership.Reserve(MovementOwner::BossMechanic));ownership.Commit(MovementOwner::BossMechanic);
    for(auto lower:{MovementOwner::Combat,MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::Reaction,
        MovementOwner::CastAvoidance,MovementOwner::Escape,MovementOwner::ManualPull})Check(!ownership.MaySubmit(lower));
    Check(ownership.MaySubmit(MovementOwner::Native));
    ownership.Release(MovementOwner::BossMechanic);Check(ownership.MaySubmit(MovementOwner::Combat));
    std::printf("%u checks passed\n",checks);
}
