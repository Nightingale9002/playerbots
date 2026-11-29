#!/usr/bin/env python3
"""Check combat entry and exact routes; prepull support range is not a platform barrier."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='janalai-entry-'))
out.mkdir(parents=True, exist_ok=True)


def extract(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def read(relative):
    return (module / relative).read_text(encoding='utf-8-sig')


tactics = read('playerbot/JanalaiTactics.h')
opening = read('playerbot/BossOpening.h')
position = read('playerbot/EncounterPositioning.h')
spread = read('playerbot/EncounterSpread.h')
dps = read('playerbot/strategy/DpsFsm.cpp')
entry_slot = extract(extract(position, '            inline bool ZulAmanSlot('),
                     'if (dragonhawk && !janalai::OnPlatform(bot))')

# Bind the narrow slot extraction to its real priority in the complete function.
slot = extract(position, '            inline bool ZulAmanSlot(')
assert slot.index(entry_slot) < slot.index('if (dragonhawk && !JanalaiRingActive(')
assert slot.index(entry_slot) < slot.index('if (tank)')
tick_start = dps.index('if (bossopening::MoveEntry(ai))')
tick = dps[tick_start:dps.index('if (mechanic.consumesTick)', tick_start)]
assert tick.index('TickPriorityProtection(ai, m, bot)') < tick.index('janalai::TryAreaSlow(ai,')
update = extract(read('playerbot/PlayerbotAI.cpp'), 'void ai::dpsfsm::Update(')
assert update.index('dpsfsm::TickSurvival(ai)') < update.index('ai::janalai::TryPickup(')
assert update.index('ai::janalai::TryPickup(') < update.index('ai->UpdateCombatFollow()')
assert 'TickSurvival(ai)' not in tick
assert '!bot->IsInCombat()' in extract(opening, '    inline bool MoveEntry(')

fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <utility>
#include <vector>
using uint32=uint32_t;
enum { DIST_CALC_NONE=0 };
enum { NPC_AKILZON=1, NPC_NALORAKK=2, NPC_JANALAI=23578, NPC_HALAZZI=4,
       NPC_HATCHLING=23598, NPC_HATCHER=23818, NPC_MALACRASS=24239,
       TYPE_AKILZON=11, TYPE_NALORAKK=12, TYPE_JANALAI=13, TYPE_HALAZZI=14, IN_PROGRESS=1 };
struct Player; struct PlayerbotAI; struct Creature;
namespace ai { struct PullStrategy; }
namespace G3D {
struct Vector3 {
    float x=0,y=0,z=0;
    Vector3()=default; Vector3(float a,float b,float c):x(a),y(b),z(c) {}
    Vector3 operator-(Vector3 v) const { return {x-v.x,y-v.y,z-v.z}; }
    float squaredLength() const { return x*x+y*y+z*z; }
    float length() const { return std::sqrt(squaredLength()); }
};
}
struct InstanceData { virtual ~InstanceData()=default; };
struct Map {
    InstanceData* instance=nullptr; std::map<int,Player*> players;
    Player* GetPlayer(int guid) { auto i=players.find(guid); return i==players.end()?nullptr:i->second; }
    InstanceData* GetInstanceData() { return instance; }
} worldMap, otherMap;
struct Unit {
    virtual ~Unit()=default;
    int entry=0,guid=0,mapId=568; float x=-50,y=1149.64f,z=19.155f;
    bool alive=true,world=true,combat=false,bossLike=false;
    Map* map=&worldMap;
    bool IsAlive() const { return alive; } bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; } bool IsInMap(Unit* u) const { return map==u->map; }
    int GetEntry() const { return entry; } int GetObjectGuid() const { return guid; }
    uint32 GetMapId() const { return mapId; } Map* GetMap() const { return map; }
    float GetPositionX() const { return x; } float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    float GetDistance(Unit* u) const { return std::hypot(std::hypot(x-u->x,y-u->y),z-u->z); }
    float GetDistance(float a,float b,float c,int) const { return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c); }
};
struct Creature : Unit {};
struct GroupReference {
    Player* player=nullptr; GroupReference* following=nullptr;
    Player* getSource() { return player; } GroupReference* next() { return following; }
};
struct Group {
    int mainTank=1,leader=1; GroupReference* first=nullptr;
    int GetMainTankGuid() const { return mainTank; } int GetLeaderGuid() const { return leader; }
    GroupReference* GetFirstMember() { return first; }
};
enum class MovementOwner { None, Opening, Danger };
struct Spline {
    bool finalized=true; G3D::Vector3 destination;
    bool Finalized() const { return finalized; } G3D::Vector3 FinalDestination() const { return destination; }
};
struct MotionMaster {
    MovementOwner current=MovementOwner::None; bool reserve=true,canChange=true;
    int follows=0,stops=0,reservations=0; Player* chase=nullptr;
    struct MovementScope { MovementScope(MotionMaster&,MovementOwner) {} };
    bool ReserveBotMovement(MovementOwner owner) { ++reservations; if(!reserve)return false; current=owner; return true; }
    bool OwnsBotMovement(MovementOwner owner) const { return current==owner; }
    bool CanChangeMovement() const { return canChange; }
    void StopOwnedBotMovement(MovementOwner owner) { if(current==owner){++stops;current=MovementOwner::None;} }
    void MoveFollow(Player* target,float,float,bool) { ++follows;chase=target; }
};
struct Player : Unit {
    bool teleport=false,tank=false,heal=false,los=true,moving=false; int role=2;
    float ground=19.155f; Group* group=nullptr; PlayerbotAI* ai=nullptr;
    MotionMaster motion; Spline spline; Spline* movespline=&spline; Unit* victim=nullptr;
    Group* GetGroup() const { return group; } PlayerbotAI* GetPlayerbotAI() const { return ai; }
    bool IsBeingTeleported() const { return teleport; } MotionMaster* GetMotionMaster() { return &motion; }
    bool IsWithinLOSInMap(Unit*,bool) const { return los; }
    bool IsWithinLOS(float,float,float) const { return los; }
    void UpdateGroundPositionZ(float,float,float& targetZ) const { targetZ=ground; }
    uint32 GetGUIDLow() const { return guid; } bool IsMoving() const { return moving; }
    Unit* GetVictim() const { return victim; }
};
struct PlayerbotAI {
    Player* bot=nullptr; ai::PullStrategy* pull=nullptr; bool canMove=true;
    Player* GetBot() const { return bot; } bool CanMove() const { return canMove; }
    static bool IsTank(Player* p) { return p->tank; } static bool IsHeal(Player* p) { return p->heal; }
};
struct ServerFacade { Player* GetChaseTarget(Player* bot) { return bot->motion.chase; } } sServerFacade;
namespace ai {
struct PullStrategy {
    Unit* target=nullptr; bool pending=true,failure=false;
    static PullStrategy* Get(PlayerbotAI* ai) { return ai?ai->pull:nullptr; }
    Unit* GetTarget() const { return target; } bool IsPullPendingToStart() const { return pending; }
    bool GetManualPullFailure() const { return failure; }
};
}
struct SpellTargetPosition { uint32 target_mapId=568; float target_X=-34.316f,target_Y=1149.64f,target_Z=19.155f; } center;
struct SpellMgr {
    bool present=true;
    SpellTargetPosition const* GetSpellTargetPosition(int spell) { return spell==43098&&present?&center:nullptr; }
} sSpellMgr;
namespace partypos {
enum { ROLE_HEALER=1,ROLE_MELEE=2,ROLE_RANGED=3 };
struct Slot { uint32 guid=0; int role=0; float x=0,y=0,z=0; };
bool engaged=true,hazardSafe=true; float combatRange=35;
bool IsBossLike(Unit* u) { return u&&u->bossLike; }
float UsableCombatRange(Player*,Player*,int) { return combatRange; }
int RoleOf(Player* bot,Creature*) { return bot->role; }
bool EngagedByParty(Player*,Creature* boss) { return engaged&&boss&&boss->alive; }
bool SafeFromHazards(Player*,float,float) { return hazardSafe; }
}
struct instance_zulaman : InstanceData {
    struct BearCharge {};
    std::map<uint32,int> state; std::map<uint32,Creature*> bosses;
    int GetData(uint32 type) { return state[type]; }
    Creature* GetSingleCreatureFromStorage(uint32 entry,bool) { return bosses[entry]; }
    BearCharge GetBearCharge() const { return {}; }
} instance;
constexpr float M_PI_F=3.14159265358979323846f;
namespace ai::malacrass { Creature* ActiveBoss(Player*) { return nullptr; } }
namespace ai::janalai {
bool IsHatcher(Unit* u) { return u&&u->entry==NPC_HATCHER; }
bool FirewallPointSafe(Player*,float,float) { return true; } // Real wall policy is exercised by FormationTest.
template<class Points> bool FirewallPathSafe(Player*,Points const&) { return true; }
}
namespace Movement { using PointsArray=std::vector<G3D::Vector3>; }
enum { PATHFIND_NOPATH=1,PATHFIND_INCOMPLETE=2,PATHFIND_SHORTCUT=4,PATHFIND_NOT_USING_PATH=8,PATHFIND_SHORT=16 };
namespace nav {
bool complete=true,hazardSafe=true;int flags=0,count=2;float projection=0;
}
struct PathFinder {
    Player* member;G3D::Vector3 goal;
    explicit PathFinder(Player* bot):member(bot) {}
    bool calculate(float x,float y,float z) { goal={x,y,z};return nav::complete; }
    int getPathType() const { return nav::flags; }
    bool IsPathExecutable()const{return !(nav::flags&(PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return IsPathExecutable() && !(nav::flags&PATHFIND_INCOMPLETE);}
    Movement::PointsArray getPath() const {
        if(nav::count<2)return nav::count==0?Movement::PointsArray{}:Movement::PointsArray{goal};
        return {{member->x,member->y,member->z},{goal.x+nav::projection,goal.y,goal.z}};
    }
};
namespace castavoid {
bool RemainingPathSafe(Player*,Movement::PointsArray const&,char const**) { return nav::hazardSafe; }
}
struct Log { template<class... T> void outError(T...) {} } sLog;
namespace ai::spread {
using Point=G3D::Vector3;
enum class RouteEnd { Exact,Advance };
bool Route(Player*,Point const&,Movement::PointsArray&,float&,float,char const**,RouteEnd,bool*);
}
namespace ai::encounterposition::mechanics {
bool& pathComplete=nav::complete; int pathCalls=0;
bool MoveToPoint(Player* bot,G3D::Vector3 const& p,Unit*) {
    ++pathCalls;
    Movement::PointsArray path;float cost=0;
    if(!ai::spread::Route(bot,p,path,cost,1.0f,nullptr,ai::spread::RouteEnd::Exact,nullptr))return false;
    bot->movespline->destination=p;bot->movespline->finalized=false;bot->moving=true;
    return true;
}
Player* GetChaseTarget(Player* bot) { return bot->motion.chase; }
}
namespace ai::encounterposition::mechanics {
bool ActiveBearCharge(instance_zulaman::BearCharge const&) { return false; }
Player* AkilzonStormTarget(Creature*) { return nullptr; }
}
'''
fixture += '\nnamespace ai::spread {\n' + extract(spread, '    inline bool Route(') + '\n}\n'
fixture += '\nnamespace ai::janalai {\n' + '\n'.join(extract(tactics, signature) for signature in (
    '    inline bool Center(', '    inline bool OnPlatform(', '    inline bool EntryPoint(')) + '\n}\n'
fixture += '\nnamespace ai::encounterposition::mechanics {\n'
fixture += extract(position, '            struct ZulAmanFight') + ';\n'
fixture += 'bool ZulAmanSlot(Player*,ZulAmanFight const&,partypos::Slot&);\n'
fixture += 'bool AkilzonStormSeat(Player*,ZulAmanFight const&,partypos::Slot&) { return false; }\n'
fixture += '\n'.join(extract(position, signature) for signature in (
    '            inline ZulAmanFight FindZulAmanFight(', '            inline bool ZulAmanGround(',
    '            inline bool JanalaiRingActive(', '            inline bool ZulAmanMayInterrupt('))
fixture += '\nbool EntrySlot(Player* bot,ZulAmanFight const& fight,partypos::Slot& out) {\n'
fixture += 'Creature* boss=fight.boss; bool const dragonhawk=boss->GetEntry()==NPC_JANALAI;\n'
fixture += entry_slot + '\nreturn false;\n}\n'
fixture += 'bool ZulAmanSlot(Player* bot,ZulAmanFight const& fight,partypos::Slot& out) { return EntrySlot(bot,fight,out); }\n}\n'
fixture += '\n'.join(line for line in opening.splitlines() if not line.startswith('#'))
fixture += r'''
int checks=0,failures=0;
void check(char const* name,bool result) { ++checks;if(!result){++failures;std::cout<<"FAIL "<<name<<'\n';} }
bool near(float a,float b) { return std::abs(a-b)<0.01f; }
int main() {
    using namespace ai::encounterposition::mechanics;
    Player tank,member; tank.guid=1;tank.tank=true;member.guid=2;
    PlayerbotAI tankAI,memberAI;tankAI.bot=&tank;memberAI.bot=&member;tank.ai=&tankAI;member.ai=&memberAI;
    Creature boss;boss.entry=NPC_JANALAI;boss.bossLike=true;boss.x=-34.316f;
    ai::PullStrategy pull;pull.target=&boss;tankAI.pull=&pull;
    Group group;GroupReference second{&member,nullptr},first{&tank,&second};group.first=&first;
    tank.group=&group;member.group=&group;worldMap.players={{1,&tank},{2,&member}};worldMap.instance=&instance;
    instance.state[TYPE_JANALAI]=IN_PROGRESS;instance.bosses[NPC_JANALAI]=&boss;
    float x=0,y=0,z=0;
    check("entry uses the existing spell center",ai::janalai::EntryPoint(&tank,x,y,z)
        &&near(x,center.target_X-10)&&near(y,center.target_Y)&&near(z,center.target_Z));
    check("platform includes west boundary",(tank.x=-56,ai::janalai::OnPlatform(&tank)));
    check("platform includes east boundary",(tank.x=-9,ai::janalai::OnPlatform(&tank)));
    check("west approach remains outside",(tank.x=-60,!ai::janalai::OnPlatform(&tank)));
    tank.x=-50;tank.z=center.target_Z-4;
    check("lower floor is not the platform",!ai::janalai::OnPlatform(&tank));
    tank.z=center.target_Z;member.x=-60;
    check("below-stage member is in original support range",bossopening::InSupportRange(&member,&tank));
    check("prepull support readiness does not require a platform slot",bossopening::EntryReady(&tankAI,&boss)
        &&!ai::janalai::OnPlatform(&member));
    member.x=-50;member.z=center.target_Z-4;
    check("prepull support readiness also permits a nearby lower floor",bossopening::EntryReady(&tankAI,&boss)
        &&!ai::janalai::OnPlatform(&member));
    member.z=center.target_Z;
    member.los=false;check("original support gate still needs LOS",!bossopening::EntryReady(&tankAI,&boss));member.los=true;
    member.y=tank.y+46;check("original support gate still needs distance",!bossopening::EntryReady(&tankAI,&boss));member.y=tank.y;
    tank.x=-60;member.x=-60;
    check("prepull tank below platform does not create a new hard barrier",bossopening::EntryReady(&tankAI,&boss));
    check("prepull tank retains original no-self-follow behavior",!bossopening::MoveEntry(&tankAI)&&tank.motion.follows==0);
    check("nearby member retains original prepull support behavior",!bossopening::MoveEntry(&memberAI));
    member.heal=true;partypos::combatRange=20;member.y=tank.y+21;
    check("healer retains usable combat support range",!bossopening::EntryReady(&tankAI,&boss));
    member.heal=false;member.y=tank.y;
    tank.combat=true;boss.combat=true;member.x=-60;member.combat=false;member.los=false;
    auto fight=FindZulAmanFight(&member);
    check("late OOC member finds party Jan fight",fight.boss==&boss);
    check("late OOC member does not continue prepull movement",!bossopening::MoveEntry(&memberAI));
    member.victim=nullptr;member.tank=true;
    check("late tank entry remains a mechanic",JanalaiRingActive(&member,&boss));
    member.tank=false;member.role=partypos::ROLE_MELEE;Creature hatchling;hatchling.entry=NPC_HATCHLING;member.victim=&hatchling;
    check("late melee entry wins over an add target",JanalaiRingActive(&member,&boss));
    check("late entry may interrupt ordinary casts",ZulAmanMayInterrupt(&member,fight));
    partypos::Slot seat;
    check("combat entry accepts an occluded but safe platform endpoint",EntrySlot(&member,fight,seat)
        &&near(seat.x,center.target_X-10)&&near(seat.z,center.target_Z));
    check("ordinary floor slot defers walking through occluded ground to navigation",ZulAmanGround(&member,&boss,seat.x,seat.y,seat.z,seat));
    // Feed the selected combat endpoint to the real exact Route function via
    // the explicit MoveToPoint double; this is not prepull admission/movement.
    G3D::Vector3 const goal(seat.x,seat.y,seat.z);
    check("combat entry endpoint accepts a complete occluded route",MoveToPoint(&member,goal,nullptr)&&!member.los);
    pathComplete=false;
    check("combat entry route rejects native calculation failure",!MoveToPoint(&member,goal,nullptr));pathComplete=true;
    for(int flags:{PATHFIND_NOPATH,PATHFIND_INCOMPLETE}) {
        nav::flags=flags;
        check("combat entry rejects native incomplete/no-path flags",!MoveToPoint(&member,goal,nullptr));
    }
    nav::flags=0;nav::count=1;
    check("combat entry rejects a one-point route",!MoveToPoint(&member,goal,nullptr));nav::count=2;
    nav::projection=2;
    check("combat entry accepts a complete native projection beyond the old tolerance",MoveToPoint(&member,goal,nullptr));nav::projection=0;
    nav::hazardSafe=false;
    check("combat entry retains remaining-path hazard gate",!MoveToPoint(&member,goal,nullptr));nav::hazardSafe=true;
    partypos::hazardSafe=false;
    check("combat entry still rejects hazardous endpoint",!EntrySlot(&member,fight,seat));partypos::hazardSafe=true;
    member.ground=center.target_Z-5;
    check("entry rejects wrong-floor ground result",!EntrySlot(&member,fight,seat));member.ground=center.target_Z;
    partypos::engaged=false;
    check("unrelated Jan combat cannot capture a late member",!FindZulAmanFight(&member).boss);partypos::engaged=true;
    instance.state[TYPE_JANALAI]=0;instance.state[TYPE_AKILZON]=IN_PROGRESS;instance.bosses[NPC_AKILZON]=&boss;
    check("OOC exception is exclusive to Jan",!FindZulAmanFight(&member).boss);
    instance.state[TYPE_JANALAI]=IN_PROGRESS;instance.state[TYPE_AKILZON]=0;
    member.x=-50;
    check("on-platform melee add target resumes original ring exclusion",!JanalaiRingActive(&member,&boss));
    check("arrived member no longer interrupts solely for entry",!ZulAmanMayInterrupt(&member,fight));
    sSpellMgr.present=false;
    check("missing center cannot fabricate entry",!ai::janalai::EntryPoint(&member,x,y,z));sSpellMgr.present=true;
    center.target_mapId=1;
    check("cross-map spell center cannot fabricate platform",!ai::janalai::OnPlatform(&member));
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production combat entry/exact routes and original prepull support boundary\n";
    return failures?1:0;
}
'''
cpp = out / 'janalai_entry.cpp'
cpp.write_text(fixture)
binary = out / 'janalai_entry'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g',
                '-fsanitize=undefined', str(cpp), '-o', str(binary)], check=True, timeout=60)
result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
(out / 'result.log').write_text(result.stdout + result.stderr)
(out / 'scope.json').write_text(json.dumps({
    'production': ['JanalaiTactics Center/OnPlatform/EntryPoint',
                   'BossOpening InSupportRange/IsPulling/PullingTank/EntryReady/MoveEntry',
                   'EncounterSpread Route (exact endpoint)',
                   'EncounterPositioning FindZulAmanFight/ZulAmanGround/JanalaiRingActive/ZulAmanMayInterrupt',
                   'ZulAmanSlot actual early entry branch',
                   'source assertions: early slot priority and FSM survival/emergency ordering'],
    'limitations': 'Explicit world, spell-center, motion ownership, PathFinder and spline-launch stubs. '
                   'Combat entry endpoint feeds the real exact Route through a MoveToPoint double. '
                   'Prepull EntryReady is the original support-range gate, not a platform/slot barrier. '
                   'Does not execute real navmesh, aggro, splines, spell interrupts, or the full UpdateAI loop.'
}, indent=2))
print(result.stdout, end='')
result.check_returncode()
