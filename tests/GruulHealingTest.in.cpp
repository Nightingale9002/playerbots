#include "game/MotionGenerators/MovementOwnership.h"
#include "playerbot/GruulScatter.h"
#include <cassert>
#include <iostream>
#include <mutex>
#include <set>
using uint32=unsigned;
namespace scatter=ai::gruul::scatter;
using Point=scatter::Point;
constexpr unsigned UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL=1,UNIT_STAT_ROOT=2,UNIT_STAT_PROPELLED=4;
struct MotionMaster {
    MovementOwnership ownership;
    MovementOwner caller=MovementOwner::Ordinary;
    struct MovementScope {
        MotionMaster& motion;MovementOwner previous;
        MovementScope(MotionMaster& m,MovementOwner o):motion(m),previous(m.caller){m.caller=o;}
        ~MovementScope(){motion.caller=previous;}
    };
};
struct Unit {
    unsigned guid=2,map=565;bool player=true,alive=true;float hp=70;
    bool IsPlayer(){return player;}bool IsAlive(){return alive;}
    bool IsInMap(Unit* u){return map==u->map;}unsigned GetGUIDLow(){return guid;}
    float GetHealthPercent(){return hp;}
};
struct Player:Unit {
    bool inWorld=true,charmed=false,moving=false,controlled=false,hazard=false;
    unsigned cls=1;Point point;MotionMaster motion;
    bool IsInWorld(){return inWorld;}bool HasCharmer(){return charmed;}
    bool IsMoving(){return moving;}bool hasUnitState(unsigned){return controlled;}
    unsigned getClass(){return cls;}MotionMaster* GetMotionMaster(){return &motion;}
};
struct PlayerbotAI {
    Player* bot;bool issued=false;
    Player* GetBot(){return bot;}bool SkillIssuedThisTick(){return issued;}
};
struct State {
    bool started=true,scatter=false;unsigned phaseAt=0,combatAt=1000;
    struct {struct {std::set<unsigned> healers{1},membership{1,2};}plan;}duties;
};
State* bound=nullptr;std::recursive_mutex mutex;
State* Find(Player*){return bound;}
Player* mainTank=nullptr;Player* offTank=nullptr;
Player* Main(Player*,State const&){return mainTank;}
Player* Off(Player*,State const&,Player*){return offTank;}
unsigned clockAt=1000;
namespace WorldTimer {
unsigned getMSTime(){return clockAt;}
unsigned getMSTimeDiff(unsigned from,unsigned to){return to-from;}
}
namespace gruul {
bool OwnsPosition(Player*){return bound && bound->scatter;}
}
// INSERT_GOALS
enum class Spec {Unknown,Healer};
struct BotMem {Spec spec=Spec::Unknown;bool insideFsm=false;}memory;
BotMem* Mem(unsigned){return &memory;}
Spec DetectSpec(PlayerbotAI*){return Spec::Healer;}
bool HealCfgFor(unsigned cls,Spec){return cls==1;}
unsigned casts=0,checks=0,instants=0,suspended=0;
bool cancel=false;
bool CheckHealCast(PlayerbotAI*){++checks;return cancel;}
bool DispatchHealFsm(PlayerbotAI* ai,BotMem* m,Player*) {
    assert(m->insideFsm);
    auto& motion=*ai->GetBot()->GetMotionMaster();
    assert(!motion.ownership.MaySubmit(motion.caller));
    assert(motion.ownership.Owns(MovementOwner::BossMechanic));
    ++casts;return true;
}
namespace dpsfsm {
// INSERT_DISPATCH
bool SuspendOffense(Player*){++suspended;return true;}
bool TickEmergencyInstants(PlayerbotAI*){++instants;return true;}
}
struct Goal {Point point;bool valid=false;};
Point Position(Player* p){return p->point;}
bool InHazard(Player* p,State const&){return p->hazard;}
bool ScatterTail(PlayerbotAI* ai,State* s,Goal const& goal) {
    Player* bot=ai->GetBot();
    // INSERT_TAIL
    return false;
}
int main(){
    Player healer;healer.guid=1;Player patient;Player outsider;outsider.guid=3;
    PlayerbotAI ai{&healer};State state;bound=&state;
    assert(HealthGoal(&healer,&patient)==90);
    offTank=&patient;assert(HealthGoal(&healer,&patient)==100);
    mainTank=&patient;offTank=nullptr;assert(HealthGoal(&healer,&patient)==90);
    mainTank=nullptr;
    clockAt=27999;assert(!PreparingShatter(&healer));
    clockAt=28000;assert(PreparingShatter(&healer));assert(HealthGoal(&healer,&patient)==100);
    state.phaseAt=40000;clockAt=101999;assert(!PreparingShatter(&healer));
    clockAt=102000;assert(PreparingShatter(&healer));
    assert(HealthGoal(&healer,&outsider)==0);patient.map=1;assert(HealthGoal(&healer,&patient)==0);patient.map=565;
    state.started=false;assert(HealthGoal(&healer,&patient)==0);state.started=true;
    state.scatter=true;clockAt=41000;assert(PreparingShatter(&healer));
    healer.motion.ownership.Commit(MovementOwner::BossMechanic);
    Goal goal;
    assert(ScatterTail(&ai,&state,goal));assert(casts==1 && instants==0 && suspended==1);
    assert(!memory.insideFsm && memory.spec==Spec::Healer);
    assert(healer.motion.caller==MovementOwner::Ordinary);
    healer.moving=true;assert(!dpsfsm::TickStationaryEncounterHealing(&ai));
    assert(ScatterTail(&ai,&state,goal));assert(casts==1 && instants==1);healer.moving=false;
    healer.controlled=true;assert(!dpsfsm::TickStationaryEncounterHealing(&ai));healer.controlled=false;
    healer.hazard=true;assert(ScatterTail(&ai,&state,goal));assert(instants==2 && casts==1);healer.hazard=false;
    goal.valid=true;goal.point={10,0,0};assert(ScatterTail(&ai,&state,goal));assert(instants==3 && casts==1);
    goal.point={0,0,0};assert(ScatterTail(&ai,&state,goal));assert(casts==2 && instants==3);
    ai.issued=true;assert(!dpsfsm::TickStationaryEncounterHealing(&ai));ai.issued=false;
    cancel=true;assert(dpsfsm::TickStationaryEncounterHealing(&ai));assert(casts==2 && !memory.insideFsm);cancel=false;
    healer.cls=2;assert(!dpsfsm::TickStationaryEncounterHealing(&ai));healer.cls=1;
    state.scatter=false;assert(!dpsfsm::TickStationaryEncounterHealing(&ai));
    bound=nullptr;assert(!PreparingShatter(&healer));assert(HealthGoal(&healer,&patient)==0);
    std::cout<<"PASS health goals, pre-Slam windows, stationary heals, movement ownership, control and instant fallback\n";
}
