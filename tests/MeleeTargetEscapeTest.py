#!/usr/bin/env python3
"""Compile the production melee escape controller with explicit world/navigation stubs."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
core = module.parents[2]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='melee-target-escape-'))
out.mkdir(parents=True, exist_ok=True)
header = module / 'playerbot/MeleeTargetEscape.h'


def extract(source, marker):
    begin = source.index(marker)
    brace = source.index('{', begin)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


ai_source = (module/'playerbot/PlayerbotAI.cpp').read_text()
fsm_source = (module/'playerbot/strategy/DpsFsm.cpp').read_text()
dispatch = extract(ai_source, '    if (ai::meleeescape::Tick(this, meleeEscapeMovement))')
emergency_entry = extract(fsm_source, '    bool TickEmergencyInstants(PlayerbotAI* ai)')
working_position = extract(fsm_source, '    static bool CorrectHealerWorkingPosition(')
production = '\n'.join(line for line in header.read_text().splitlines()
                       if not line.startswith(('#include', '#pragma')))
state = '\n'.join(line for line in (module/'playerbot/BotMovementState.h').read_text().splitlines()
                  if not line.startswith(('#include', '#pragma')))
stub = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>
#include <set>
#include <list>
#include <functional>
#include <utility>
using uint32=uint32_t;
namespace G3D { struct Vector3 { float x=0,y=0,z=0; Vector3()=default;
Vector3(float a,float b,float c):x(a),y(b),z(c) {} }; }
'''
stub += '#include "' + (core/'src/game/MotionGenerators/MovementOwnership.h').as_posix() + '"\n'
stub += state
stub += r'''
constexpr int FORCED_MOVEMENT_RUN=1;
struct Map {};
struct Unit {
    float x=0,y=0,z=0,radius=0.5f; uint32 guid=1,map=1,instance=1;
    bool alive=true,world=true,hostile=true,melee=true,casting=false;
    Unit* victim=nullptr;
    virtual ~Unit()=default;
    bool IsAlive() const { return alive; } bool IsInWorld() const { return world; }
    bool IsInMap(Unit* other) const { return map==other->map && instance==other->instance; }
    Unit* GetVictim() const { return victim; }
    float GetPositionX() const { return x; } float GetPositionY() const { return y; } float GetPositionZ() const { return z; }
    float GetObjectBoundingRadius() const { return radius; } uint32 GetGUIDLow() const { return guid; }
    float GetDistance(Unit* other) const { return std::max(0.0f,std::sqrt((x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z))-radius-other->radius); }
};
struct Spline { uint32 id=1; bool finalized=true; uint32 GetId() const { return id; } bool Finalized() const { return finalized; } };
struct Player;
struct GroupReference { Player* member=nullptr; GroupReference* following=nullptr;
    Player* getSource(){return member;} GroupReference* next(){return following;} };
struct Group { GroupReference first; GroupReference* GetFirstMember(){return &first;} };
class MotionMaster {
public:
    Player* bot; MovementOwnership movement; MovementOwner requested=MovementOwner::Ordinary;
    bool physical=true,launch=true,cyclic=false,flying=false; int submissions=0,stops=0; std::vector<G3D::Vector3> path;
    explicit MotionMaster(Player* p):bot(p) {}
    struct MovementScope { MotionMaster& motion; MovementOwner previous;
        MovementScope(MotionMaster& m,MovementOwner owner):motion(m),previous(m.requested) {m.requested=owner;}
        ~MovementScope(){motion.requested=previous;} };
    bool CanChangeMovement() { return physical && movement.MaySubmit(requested); }
    bool OwnsBotMovement(MovementOwner owner) { return movement.Owns(owner); }
    bool ReserveBotMovement(MovementOwner owner) { return movement.Reserve(owner); }
    void StopOwnedBotMovement(MovementOwner owner);
    void MovePath(std::vector<G3D::Vector3>& points,int,bool flying=false,bool cyclic=true);
};
struct Player : Unit {
    bool real=false,charmed=false,tank=false,heal=false,ranged=true,teleport=false;
    int interrupts=0; Map worldMap; Spline spline; Spline* movespline=&spline;
    Group* group=nullptr; Group* GetGroup(){return group;}
    std::set<Unit*> attackers; MotionMaster motion{this};
    bool IsBeingTeleported() const { return teleport; } bool isRealPlayer() const { return real; }
    bool HasCharmer() const { return charmed; } uint32 GetMapId() const { return map; }
    uint32 GetInstanceId() const { return instance; } Map* GetMap() { return &worldMap; }
    std::set<Unit*> const& getAttackers() const { return attackers; } MotionMaster* GetMotionMaster() { return &motion; }
    void InterruptNonMeleeSpells(bool) { ++interrupts; casting=false; }
    bool HasAura(int){return false;} bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
    bool IsInCombat(){return true;} bool IsMoving(){return !spline.finalized;}
    bool IsWithinLOSInMap(Unit*,bool){return true;}
};
void MotionMaster::StopOwnedBotMovement(MovementOwner owner) {
    if(movement.Owns(owner)) {++stops; bot->spline.finalized=true;} movement.Release(owner);
}
void MotionMaster::MovePath(std::vector<G3D::Vector3>& points,int,bool flight,bool cycle) {
    if(!CanChangeMovement() || !launch) return;
    ++submissions; flying=flight; cyclic=cycle; path=points; ++bot->spline.id; bot->spline.finalized=false; movement.Commit(requested);
}
struct PlayerbotAI {
    Player* bot; bool movable=true;
    Player* GetBot() { return bot; } bool CanMove() { return movable; }
    bool IsRanged(Player* p) { return p->ranged; }
    static bool IsHeal(Player* p) { return p->heal; } static bool IsTank(Player* p) { return p->tank; }
};
struct Facade { bool IsHostileTo(Player*,Unit* enemy) { return enemy->hostile; } } sServerFacade;
namespace ai {
struct PossibleAttackTargetsValue { static bool IsMeleeAttacker(Unit* unit,bool ignore) {
    return unit->melee && (ignore || !unit->casting); } };
namespace partypos {
bool terrain=true,mechanic=false,seat=false,los=true; float healRange=35;
std::list<Unit*> hostiles; std::set<Unit*> engaged;
std::vector<G3D::Vector3> workingCandidates;
constexpr int ROLE_HEALER=3;
bool EngagedByParty(Player*,Unit* enemy){return engaged.count(enemy);}
bool MechanicOwnsPosition(Player*){return mechanic;}
using SeatActiveFn=bool(*)(Player*);
bool AssignedSeat(Player*){return seat;}
SeatActiveFn SeatActiveProvider(){return &AssignedSeat;}
std::list<Unit*> ScanHostiles(Player*,float){return hostiles;}
float UsableCombatRange(Player*,Unit*,int){return healRange;}
bool SlotHasLosTo(Unit*,Map*,float,float,float){return los;}
bool MeleeFrontUnsafe(Player*,Unit*,float,float){return false;}
bool FindNearestCombatPosition(Player*,Unit*,float,float,float& x,float& y,float& z,bool,bool,bool,bool,bool,
    std::function<bool(float,float,float)> const& allowed){
    for(auto const& p:workingCandidates) if(allowed(p.x,p.y,p.z)){x=p.x;y=p.y;z=p.z;return true;}
    return false;
}
bool TerrainOK(Map*,float bz,float,float,float& z) { z=bz; return terrain; }
}
namespace pullback {
struct Point {float x,y,z;};
bool navigable=true,hazardSafe=true,idleSafe=true,arenaSafe=true,empty=false,detour=false;
bool MoveAllowed(Player* bot,float x,float y,float z,std::vector<Point>* checked) {
    checked->clear(); if(!navigable || !hazardSafe || !idleSafe || !arenaSafe) return false;
    if(empty) return true;
    checked->push_back({bot->x,bot->y,bot->z});
    if(detour) checked->push_back({bot->x-3,bot->y,bot->z});
    checked->push_back({x,y,z}); return true;
}
}
}
namespace WorldTimer { uint32 getMSTime(){return 1000;} uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} }
struct Log { template<class... T> void outError(T...) {} } sLog;
'''

# Execute the actual UpdateAI escape branch and actual emergency admission.
# The existing EmergencyExecutionTest.py tests the native instant executor;
# this fixture isolates same-tick dispatch, cooldown failure and FSM ownership.
integration = r'''
namespace ai::dpsfsm {
struct BotMem {uint32 hunterRangeMoveAt=0;};
bool CombatPrepActive(Player*,BotMem*,uint32){return false;}
bool PartyInCombat(Player*,bool){return true;}
'''+working_position+r'''
BotMem memory;
bool ownsMaintenance=true,ready=true;
int calls=0;
bool OwnsMaintenance(PlayerbotAI*) { return ownsMaintenance; }
BotMem* Mem(uint32) { return &memory; }
bool TickSurvivalInstants(PlayerbotAI*,BotMem*,Player*) { ++calls; return ready; }
'''+emergency_entry+r'''
}
namespace dpsfsm=ai::dpsfsm;
struct UpdateFixture : PlayerbotAI {
    BotMeleeEscapeMovement meleeEscapeMovement;
    int resets=0; bool normalRan=false;
    explicit UpdateFixture(Player* player):PlayerbotAI{player} {}
    void ResetAIInternalUpdateDelay(){++resets;}
    void Update(){
'''+dispatch+r'''
        normalRan=true;
    }
};
'''
test = r'''
int checks=0,failures=0;
void check(char const* label,bool ok){++checks;if(!ok){++failures;std::cout<<"FAIL "<<label<<std::endl;}}
struct Scene {
    Player bot; Unit enemy,other; PlayerbotAI ai{&bot}; BotMeleeEscapeMovement state;
    Scene(){enemy.x=-5;enemy.guid=2;enemy.victim=&bot;other.x=20;other.guid=3;other.victim=&bot;bot.attackers={&enemy};
        ai::partypos::terrain=true; ai::partypos::mechanic=false; ai::partypos::seat=false; ai::partypos::los=true;
        ai::partypos::healRange=35; ai::partypos::hostiles.clear(); ai::partypos::engaged.clear(); ai::partypos::workingCandidates.clear(); ai::pullback::navigable=ai::pullback::hazardSafe=ai::pullback::idleSafe=ai::pullback::arenaSafe=true;
        ai::pullback::empty=ai::pullback::detour=false;}
    bool tick(){bot.motion.movement.BeginUpdate();return ai::meleeescape::Tick(&ai,state);}
};
int main(){
    using namespace ai::meleeescape;
    { Scene s; s.bot.casting=true; check("full-health ranged immediately escapes",s.tick());
      check("escape interrupts current cast",!s.bot.casting && s.bot.interrupts==1);
      check("escape owns ordinary melee clearance movement",s.bot.motion.OwnsBotMovement(MovementOwner::MeleeEscape));
      check("destination clears eight yards including both bounding radii",ClearAt(&s.bot,{&s.enemy},s.bot.motion.path.back()));
      check("command executes a checked path",s.bot.motion.path.size()>=2);
      check("escape runs once along a ground path",!s.bot.motion.cyclic && !s.bot.motion.flying);
      check("continuing escape still preempts decisions",s.tick()); }
    {Scene s;s.bot.heal=true;s.bot.ranged=false;check("melee-class healer escapes too",s.tick());}
    for(float gap : {0.0f,0.1f,4.0f,7.99f,8.0f,8.01f,15.0f}) {
      Scene s;s.enemy.x=-(gap+s.enemy.radius+s.bot.radius);
      check("eight-yard threshold",s.tick()==(gap<8.0f));
    }
    {Scene s;s.enemy.x=s.bot.x;s.enemy.y=s.bot.y;check("overlapping actor has escape candidates",s.tick());}
    {Scene s;s.enemy.casting=true;check("melee temporarily casting still counts",s.tick());}
    {Scene s;s.enemy.melee=false;check("pure ranged threat does not trigger",!s.tick() && !s.bot.interrupts);}
    {Scene s;s.enemy.victim=&s.other;check("enemy attacking someone else does not trigger",!s.tick());}
    {Scene s;s.bot.ranged=false;check("melee DPS excluded",!s.tick());}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=&s.other;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("healer escapes melee enemy attacking tank",s.tick());
      check("tank-targeted enemy remains outside healer clearance",ClearAt(&s.bot,{&s.enemy},s.bot.motion.path.back()));}
    {Scene s;s.bot.heal=true;s.bot.attackers.clear();s.enemy.victim=nullptr;ai::partypos::hostiles={&s.enemy};
      check("idle enemies do not move healer",!s.tick() && !s.bot.interrupts);}
    {Scene s;s.bot.attackers.clear();s.enemy.victim=&s.other;
      ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      check("ambient party melee does not change ranged DPS behavior",!s.tick());}
    for(bool healer : {false,true}) {
      {Scene s;s.bot.heal=healer;s.bot.casting=true;ai::partypos::mechanic=true;
       check("stationary mechanic protects ranged and healer position and cast",!s.tick() && !s.bot.interrupts && s.bot.casting && !s.bot.motion.submissions);}
      {Scene s;s.bot.heal=healer;s.bot.casting=true;ai::partypos::seat=true;
       check("stationary Boss seat protects ranged and healer before a movement owner exists",!s.tick() && !s.bot.interrupts && s.bot.casting && !s.bot.motion.submissions);}
      {Scene s;s.bot.heal=healer;check("escape begins before mechanic activates",s.tick());
       ai::partypos::mechanic=true;int const interrupts=s.bot.interrupts;
       check("mechanic activation stops only our old escape and yields immediately",!s.tick() && s.bot.motion.stops==1
         && s.bot.spline.finalized && !s.state.spline && s.bot.interrupts==interrupts);}
      {Scene s;s.bot.heal=healer;s.tick();ai::partypos::seat=true;
       check("Boss seat activation releases an existing escape",!s.tick() && s.bot.motion.stops==1 && !s.state.spline);}
    }
    {Scene s;Player tank;tank.tank=true;tank.x=-25;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      check("healer escape retains tank healing range",s.tick() && HealingPositionUsable(&s.bot,&tank,s.bot.motion.path.back()));}
    {Scene s;Player tank;tank.tank=true;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      ai::partypos::los=false;check("healer does not escape into lost tank LOS",!s.tick() && !s.bot.interrupts);}
    {Scene s;Player tank;tank.tank=true;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      check("healer begins usable escape",s.tick());ai::partypos::los=false;
      check("healer revalidates tank LOS on existing escape",!s.tick() && s.bot.motion.stops==1);}
    {Scene s;s.bot.tank=true;s.bot.heal=true;check("tank excluded",!s.tick());}
    {Scene s;s.bot.real=true;check("real player not controlled",!s.tick());}
    {Scene s;s.bot.charmed=true;check("charm stays native",!s.tick());}
    {Scene s;s.enemy.hostile=false;check("friendly attacker excluded",!s.tick());}
    {Scene s;s.enemy.alive=false;check("dead attacker excluded",!s.tick());}
    {Scene s;s.enemy.world=false;check("out-of-world attacker excluded",!s.tick());}
    {Scene s;++s.enemy.instance;check("different instance excluded",!s.tick());}
    {Scene s;++s.enemy.map;check("different map excluded",!s.tick());}
    {Scene s;s.bot.alive=false;check("dead bot excluded",!s.tick());}
    {Scene s;s.bot.world=false;check("out-of-world bot excluded",!s.tick());}
    {Scene s;s.bot.teleport=true;check("teleport excluded",!s.tick());}
    {Scene s;s.ai.movable=false;s.bot.casting=true;check("root retains spell decisions",!s.tick() && s.bot.casting);}
    {Scene s;s.bot.motion.physical=false;check("native movement lock remains authoritative",!s.tick() && !s.bot.interrupts);}
    for(auto owner : {MovementOwner::Ordinary,MovementOwner::Follow,MovementOwner::Combat,MovementOwner::Stay,
        MovementOwner::Opening,MovementOwner::Pullback,MovementOwner::Arena}) {
      Scene s;s.bot.motion.movement.Commit(owner);check("preempts ordinary movement",s.tick());
      check("ordinary owner cannot reclaim escape movement",!s.bot.motion.movement.MaySubmit(owner));
    }
    for(auto owner : {MovementOwner::ManualPullback,MovementOwner::ManualPull,MovementOwner::Formation,MovementOwner::Seat,MovementOwner::Mechanic,MovementOwner::Reaction,
        MovementOwner::TrackedCone,MovementOwner::CastAvoidance,MovementOwner::AuraSeparation,MovementOwner::Escape}) {
      {Scene s;s.bot.casting=true;s.bot.motion.movement.Commit(owner);
       check("encounter active movement cannot be preempted by melee escape",!s.tick() && !s.bot.interrupts && s.bot.motion.movement.Owns(owner));}
      {Scene s;s.bot.motion.movement.Reserve(owner);
       check("stationary encounter reservation blocks melee escape",!ai::meleeescape::Tick(&s.ai,s.state) && !s.bot.interrupts);}
      {Scene s;s.tick();
       check("encounter can preempt an already-running escape",s.bot.motion.movement.MaySubmit(owner) && s.bot.motion.movement.Reserve(owner));
       check("same update escape cannot reclaim encounter reservation",!ai::meleeescape::Tick(&s.ai,s.state));}
    }
    {Scene s;s.tick();s.bot.motion.movement.Commit(MovementOwner::Mechanic);++s.bot.spline.id;ai::partypos::mechanic=true;
      check("yield never stops a newer Boss movement spline",!s.tick() && !s.bot.motion.stops && s.bot.motion.movement.Owns(MovementOwner::Mechanic));}
    { Scene s;s.tick();s.enemy.victim=&s.other;check("target switch releases escape immediately",!s.tick() && s.bot.motion.stops==1); }
    { Scene s;s.tick();s.bot.x=10;check("eight-yard clearance releases escape",!s.tick() && s.bot.motion.stops==1); }
    { Scene s;s.tick();s.bot.motion.movement.Commit(MovementOwner::Follow);++s.bot.spline.id;
      s.enemy.victim=&s.other;check("stale escape does not stop another owner",!s.tick() && s.bot.motion.stops==0); }
    { Scene s;s.tick();s.state.map=9;check("map change discards old route bookkeeping",s.tick() && s.state.map==s.bot.map); }
    {Scene s;s.other.x=5;s.bot.attackers.insert(&s.other);check("opposed pursuers find side escape",s.tick());
      check("multi-threat endpoint clears all pursuers",!s.bot.motion.path.empty() && ClearAt(&s.bot,{&s.enemy,&s.other},s.bot.motion.path.back()));}
    {Scene s;s.other.x=12;s.bot.attackers.insert(&s.other);check("escape never moves toward another pursuer",s.tick());
      check("whole path has no deeper melee intrusion",RouteClear(&s.bot,{&s.enemy,&s.other},s.bot.motion.path));}
    {Scene s;ai::pullback::detour=true;check("detour that first approaches attacker is rejected",!s.tick() && !s.bot.interrupts);}
    {Scene s;ai::pullback::empty=true;check("empty checked path rejected",!s.tick());}
    {Scene s;ai::partypos::terrain=false;check("invalid terrain rejected",!s.tick());}
    {Scene s;ai::pullback::navigable=false;check("no path rejected",!s.tick() && !s.bot.interrupts);}
    {Scene s;ai::pullback::hazardSafe=false;check("hazard route rejected",!s.tick());}
    {Scene s;ai::pullback::idleSafe=false;check("unengaged add clearance retained",!s.tick());}
    {Scene s;ai::pullback::arenaSafe=false;check("arena constraint retained",!s.tick());}
    {Scene s;s.tick();ai::pullback::hazardSafe=false;check("new hazard stops existing escape",!s.tick() && s.bot.motion.stops==1);}
    {Scene s;check("null AI is harmless",!Tick(nullptr,s.state));}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=20;s.enemy.victim=&tank;ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      ai::partypos::workingCandidates={{14,0,0},{10,0,0}};ai::dpsfsm::BotMem m;
      check("working position search skips melee-unsafe candidate",ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.path.back().x==10);
      check("working correction follows checked route outside melee",RouteClear(&s.bot,{&s.enemy},s.bot.motion.path));}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=-5;s.enemy.victim=&tank;ai::partypos::hostiles={&s.enemy};ai::partypos::engaged={&s.enemy};
      ai::partypos::workingCandidates={{10,0,0}};ai::pullback::detour=true;ai::dpsfsm::BotMem m;
      check("working correction rejects route that cuts through melee",!ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.submissions==0);}
    {Scene s;Player tank;tank.tank=true;tank.x=40;Group group;group.first.member=&tank;s.bot.group=&group;s.bot.heal=true;
      s.enemy.x=20;s.enemy.victim=nullptr;ai::partypos::hostiles={&s.enemy};
      ai::partypos::workingCandidates={{14,0,0}};ai::dpsfsm::BotMem m;
      check("working correction does not classify idle pack as engaged melee",ai::dpsfsm::CorrectHealerWorkingPosition(&s.ai,&m,&s.bot)
        && s.bot.motion.path.back().x==14);}
    for(bool fsmOwned : {false,true}) {
      Scene s;UpdateFixture update(&s.bot);ai::dpsfsm::ownsMaintenance=fsmOwned;
      ai::dpsfsm::calls=0;ai::dpsfsm::ready=true;update.Update();
      check("same tick attempts emergency during escape for either AI engine",ai::dpsfsm::calls==1);
      check("emergency dispatch preserves melee escape path",s.bot.motion.OwnsBotMovement(MovementOwner::MeleeEscape) && !s.bot.spline.finalized);
      check("escape still excludes ordinary actions",!update.normalRan && update.resets==1);
    }
    {Scene s;UpdateFixture update(&s.bot);ai::dpsfsm::calls=0;ai::dpsfsm::ready=false;
      update.Update();check("unavailable emergency still attempts without stopping escape",ai::dpsfsm::calls==1 && !s.bot.spline.finalized && !update.normalRan);}
    {Scene s;ai::dpsfsm::ownsMaintenance=false;ai::dpsfsm::calls=0;
      check("non-FSM bypass limited to owned melee escape",!ai::dpsfsm::TickEmergencyInstants(&s.ai) && !ai::dpsfsm::calls);}
    {Scene s;ai::dpsfsm::ownsMaintenance=true;ai::dpsfsm::ready=true;ai::dpsfsm::calls=0;
      check("existing FSM emergency admission retained",ai::dpsfsm::TickEmergencyInstants(&s.ai) && ai::dpsfsm::calls==1);}
    {ai::dpsfsm::calls=0;check("null emergency AI is harmless",!ai::dpsfsm::TickEmergencyInstants(nullptr) && !ai::dpsfsm::calls);}
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production controller and movement ownership, explicit world/navigation stubs\n";
    return failures?1:0;
}
'''
cpp = out/'melee_target_escape.cpp'
cpp.write_text(stub+'\n'+production+'\n'+integration+'\n'+test)
binary = out/'melee_target_escape'
subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-g','-O0',
                '-fsanitize=address,undefined','-no-pie',str(cpp),'-o',str(binary)],check=True,timeout=60)
result = subprocess.run([str(binary)],text=True,capture_output=True,timeout=30)
(out/'result.log').write_text(result.stdout+result.stderr)
(out/'manifest.json').write_text(json.dumps({'header_sha256':hashlib.sha256(header.read_bytes()).hexdigest(),
    'limits':'World, role, movement/physics and navigation stubs; no live game, actual pathfinding or damage.'},indent=2))
print(result.stdout,end='')
result.check_returncode()

# Verify source ordering of UpdateAI's early dispatch before blocking gates.
# This does not execute the complete UpdateAI loop or its dependencies.
update = ai_source
begin = update.index('void PlayerbotAI::UpdateAI(')
end = update.index('void PlayerbotAI::',begin+10)
update = update[begin:end]
call = '    if (ai::meleeescape::Tick(this, meleeEscapeMovement))'
assert update.count(call)==1
for earlier in ['dpsfsm::TickSurvival(this)', 'if (!survivalChecked && dpsfsm::TickSurvival(this))']:
    assert update.index(earlier)<update.index(call), 'Register and escape live hazards before ordinary melee clearance'
for later in ['UpdateAIReaction(elapsed', 'CanUpdateAIInternal()']:
    assert update.index(call)<update.index(later), 'Escape must precede '+later
print('UpdateAI ordering: hazard survival precedes melee clearance; reaction and cast waits follow it')
