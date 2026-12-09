#!/usr/bin/env python3
"""Compile production push admission/prerequisites against explicit party/spell stubs."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--before-dir', type=Path)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='push-opening-'))
out.mkdir(parents=True, exist_ok=True)

def source(relative, before):
    return (args.before_dir / before if args.before_dir else module / relative).read_text(encoding='utf-8-sig')

def extract(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

dps = source('playerbot/strategy/DpsFsm.cpp', 'DpsFsm.before.cpp')
strategy = source('playerbot/strategy/generic/PullStrategy.cpp', 'PullStrategy.before.cpp')
actions = source('playerbot/strategy/actions/PullActions.cpp', 'PullActions.before.cpp')
admission = extract(dps, '    bool CanExecutePreparedPull(')
pre = extract(strategy, 'std::string PullStrategy::GetPreActionName() const')
request = actions[actions.index('    if (!strategy->IsPlayerRangedPullTarget(target)'):]
request = request[:request.index('\n    }') + len('\n    }')]
push = extract(dps, '    static bool TickCombatPush(')
route = push[push.index('        if (!ai::pullback::MoveAllowed('):]
route = route[:route.index('return false;') + len('return false;')]
start = extract(actions, 'bool PullStartAction::Execute(')
duration = start[start.index('                if'):]
duration = duration[:duration.index('SetDuration(3000);') + len('SetDuration(3000);')]
move = extract(source('playerbot/PullbackSafety.cpp', 'PullbackSafety.before.cpp'), '    bool MoveAllowed(')

fixture = r'''
#include <algorithm>
#include <cstdint>
#include <cstdarg>
#include <iostream>
#include <map>
#include <cmath>
#include <optional>
#include <string>
#include <vector>
using uint32=uint32_t; using uint16=uint16_t; using ShapeshiftForm=int;
enum { CLASS_WARRIOR=1, CLASS_PALADIN=2, CLASS_DRUID=11,
       FORM_NONE=0, FORM_BATTLESTANCE=1, FORM_DEFENSIVESTANCE=2, FORM_BEAR=3, FORM_DIREBEAR=4 };
struct Map {} worldMap;
struct Unit {
    bool alive=true, world=true, sameMap=true; int guid=2;
    bool IsAlive() const { return alive; } bool IsInWorld() const { return world; }
    bool IsInMap(Unit*) const { return sameMap; } int GetObjectGuid() const { return guid; }
    int GetMapId() const { return 1; } int GetEntry() const { return 100; }
    float GetPositionX() const { return 10; } float GetPositionY() const { return 0; } float GetPositionZ() const { return 0; }
};
struct Player : Unit {
    int cls=CLASS_PALADIN, form=FORM_NONE; bool grouped=false;
    Map* GetMap() const { return &worldMap; } int GetGUIDLow() const { return 1; }
    bool IsInCombat() const { return true; } bool GetGroup() const { return grouped; }
    int getClass() const { return cls; } int GetShapeshiftForm() const { return form; }
};
struct PlayerbotAI;
namespace ai {
struct PullStrategy {
    enum class OpeningMode { Automatic, Ranged, Push };
    OpeningMode openingMode=OpeningMode::Push;
    OpeningMode GetOpeningMode() const { return openingMode; }
    PlayerbotAI* ai=nullptr; Unit* target=nullptr;
    bool pending=true, authorized=true, closeBoss=false;
    std::string preActionName, pullActionName="judgement";
    static PullStrategy* Get(PlayerbotAI*);
    bool IsPullPendingToStart() const { return pending; } Unit* GetTarget() const { return target; }
    bool IsPlayerRangedPullTarget(Unit* t) const { return authorized && t==target && openingMode==OpeningMode::Ranged; }
    bool IsPlayerPushTarget(Unit* t) const { return authorized && t==target && openingMode==OpeningMode::Push; }
    bool HasPendingManualPull() const { return pending && authorized; }
    bool IsBossOpening(Unit*) const { return closeBoss; } bool IsCloseBossPull() const { return closeBoss; }
    bool UsesMeleeFallback(Unit*) const { return false; }
    std::string GetPullActionName() const { return pullActionName; } std::string GetPreActionName() const;
    int GetPullStartTime() const { return 7; } void ReportStatus(char const*) {}
};
namespace spread {
bool configured=false, planReady=false; int planCalls=0;
void ResetPlan(Player*) {} std::map<std::pair<int,int>,int> Profiles() { return configured ? std::map<std::pair<int,int>,int>{{{1,100},1}} : std::map<std::pair<int,int>,int>{}; }
bool BeginPull(Player*,Unit*,uint32) { ++planCalls; return planReady; }
}
namespace pullback {
struct Point { float x=0,y=0,z=0; Point()=default; Point(float a,float b,float c):x(a),y(b),z(c){} };
struct Obstacle {};
struct FailureDetails { char const* reason=nullptr; Point probe{}; };
bool routeSafe=true, hazardSafe=true, idleBlocked=true, arenaSafe=true, targetPermitted=true;
int navType=0, scans=0;
bool emptyPath=false;
bool MoveAllowed(Player*,float,float,float,std::vector<Point>* =nullptr,bool =false,Unit* =nullptr,FailureDetails* =nullptr,bool* =nullptr);
}
namespace dpsfsm { bool requestReady=false; int requestCalls=0;
bool CanRequestPreparedPull(PlayerbotAI*,Unit*) { ++requestCalls; return requestReady; } }
}
using ai::PullStrategy;
struct PlayerbotAI {
    Player* bot=nullptr; PullStrategy* pull=nullptr; std::string seal;
    Player* GetBot() const { return bot; }
    bool HasAnyAuraOf(Player*, char const* first, ...) const {
        va_list names; va_start(names,first); bool found=false;
        for(auto name=first; name; name=va_arg(names,char const*)) found=found || seal==name;
        va_end(names); return found;
    }
};
PullStrategy* PullStrategy::Get(PlayerbotAI* ai) { return ai->pull; }
struct GuidCache {int value=0;operator int()const{return value;}void Clear(){value=0;}
    GuidCache& operator=(int v){value=v;return *this;}};
struct BotMem { int prepDriver=1, prepTarget=2; uint16 prepStage=0;
    uint32 prepRearmAt=0, prepRearmCount=0; GuidCache bossPullAdmitted; int bossPullAdmittedRequest=0; } memory;
BotMem* Mem(int) { return &memory; }
bool prepActive=true, prepared=false, partyCombat=false, entryReady=false;
int prepareCalls=0;
bool PullAdmissionGate(Player*,BotMem*) { return true; }
bool PartyInCombat(Player*,bool) { return partyCombat; }
bool CombatPrepActive(Player*,BotMem*,uint32) { return prepActive; }
bool PrepareForPull(PlayerbotAI*,Unit*,uint16) { ++prepareCalls; return prepared; }
template<class... T> bool TraceAdmissionDecision(PlayerbotAI*,Unit*,char const*,bool value,T...) { return value; }
namespace WorldTimer { uint32 getMSTime() { return 1000; } uint32 getMSTimeDiff(uint32 a,uint32 b) { return b-a; } }
constexpr uint32 PrepRearmMs=1000;
namespace bossopening { bool EntryReady(PlayerbotAI*,Unit*) { return entryReady; } }
// Fixture drift 2026-12-09: production PullActions now references the Maulgar
// preparation hooks. Stub them here so the harness keeps compiling.
namespace maulgarmovement { inline bool PreparationTarget(Unit*) { return false; }
inline bool Prepare(Player*,Unit*) { return true; } }
namespace maulgaropening { inline bool Current(Player*) { return false; }
inline void Start(Player*) {} }
namespace malacrass {constexpr uint32 MapId=568,Boss=24239;bool PreparationReady(Player*){return true;}}
namespace janalai {void* ActiveInstance(Player*){return nullptr;}
bool FirewallPointSafe(Player*,float,float){return true;}
template<class T>bool FirewallPathSafe(Player*,T const&){return true;}}
struct Log { template<class... T> void outError(T...) {} } sLog;
struct Config { bool combatMoveSafetyEnabled=true; } sPlayerbotAIConfig;
namespace G3D { using Vector3=ai::pullback::Point; }
namespace Movement { using PointsArray=std::vector<G3D::Vector3>; }
enum { PATHFIND_NOPATH=1, PATHFIND_INCOMPLETE=2, PATHFIND_SHORTCUT=4,PATHFIND_NOT_USING_PATH=8,PATHFIND_SHORT=16 };
struct PathFinder {
    explicit PathFinder(Player*) {} bool calculate(float,float,float) { return ai::pullback::routeSafe; }
    bool IsPathExecutable()const{return !(ai::pullback::navType&(PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return IsPathExecutable() && !(ai::pullback::navType&PATHFIND_INCOMPLETE);}
    int getPathType() const { return ai::pullback::navType; }
    Movement::PointsArray getPath() const { return ai::pullback::emptyPath ? Movement::PointsArray{} : Movement::PointsArray{{0,0,0},{10,0,0}}; }
};
namespace kargath { struct Bounds {}; bool occupied=false;
std::optional<Bounds> OccupiedBounds(Player*) { return occupied ? std::optional<Bounds>(Bounds{}) : std::nullopt; }
bool Active(Player*) { return false; } }
namespace akilzon {
bool GauntletTankAdvance(Player*) { return false; }
bool GauntletRangedPosition(Player*) { return false; }
}
namespace bossarena { bool Inside(kargath::Bounds const&,float,float) { return ai::pullback::arenaSafe; } }
namespace ai::pullback {
struct State { std::vector<Obstacle> obstacles; bool scanned=true,routesKnown=true; } cached;
State& OwnState(Player*) { return cached; } Player* Owner(Player*) { return nullptr; }
bool PermittedIdleHostile(Player*,Unit*) { return targetPermitted; } Unit* AdmittedApproachTarget(Player*) { return nullptr; }
Point At(Player*) { return {0,0,0}; }
float Distance(Point a,Point b) { return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z); }
bool LiveHazardRouteSafe(Player*,Movement::PointsArray const&,FailureDetails*) { return hazardSafe; }
std::vector<Obstacle> LiveObstacles(Player*,Movement::PointsArray const*,Unit*) { ++scans; return {}; }
bool Clear(Point,std::vector<Obstacle> const&,FailureDetails*) { return !idleBlocked; }
bool RouteSafe(Player*,Movement::PointsArray const&,std::vector<Obstacle> const&,bool,FailureDetails*) { return !idleBlocked; }
}
'''
fixture += pre + '\n' + admission + '\nnamespace ai::pullback {\n' + move + '\n}\n'
fixture += '\nbool RequestGate(PlayerbotAI* ai, PullStrategy* strategy, Unit* target) {\n' + request + '\nreturn true; }\n'
fixture += '\nbool PushRoute(Player* bot, Unit* target) { std::vector<ai::pullback::Point> path;\n' + route + '\nreturn true; }\n'
fixture += '\nint StartDelay(PullStrategy* strategy, bool result) { (void)strategy; int delay=100; auto SetDuration=[&](int v){delay=v;};\n' + duration + '\nreturn delay; }\n'
fixture += r'''
int checks=0, failures=0;
void check(char const* label,bool value) { ++checks; if(!value) { ++failures; std::cout<<"FAIL "<<label<<'\n'; } }
int main() {
    Player bot; bot.guid=1; Unit target,other; other.guid=3;
    PlayerbotAI ai; PullStrategy pull; ai.bot=&bot; ai.pull=&pull; pull.ai=&ai; pull.target=&target;
    for(int cls : {CLASS_PALADIN,CLASS_WARRIOR,CLASS_DRUID}) {
        bot.cls=cls; prepareCalls=0; ai::dpsfsm::requestCalls=0;
        check("manual push request skips party preparation",RequestGate(&ai,&pull,&target) && ai::dpsfsm::requestCalls==0);
        check("manual push executes during pending party prep",CanExecutePreparedPull(&ai,&target) && prepareCalls==0);
        prepActive=false;
        check("manual push skips expired preparation without rearming",CanExecutePreparedPull(&ai,&target) && prepareCalls==0);
        prepActive=true;
    }
    bot.cls=CLASS_PALADIN;
    check("shield-based paladin push supplies missing seal",pull.GetPreActionName()=="seal of righteousness");
    for(auto seal : {"seal of righteousness","seal of wisdom","seal of command","seal of blood",
         "seal of vengeance","seal of the crusader","seal of justice","seal of light"}) {
        ai.seal=seal; check("existing seal needs no extra preparation",pull.GetPreActionName().empty());
    }
    ai.seal.clear(); bot.cls=CLASS_WARRIOR; bot.form=FORM_DEFENSIVESTANCE;
    check("push preparation has no fixed three-second delay",StartDelay(&pull,true)==100);
    check("failed push preparation has no fixed delay",StartDelay(&pull,false)==100);
    check("warrior needs battle stance",pull.GetPreActionName()=="battle stance");
    bot.form=FORM_BATTLESTANCE; check("ready warrior has no pre-action",pull.GetPreActionName().empty());
    bot.cls=CLASS_DRUID; pull.preActionName="dire bear form"; pull.pullActionName="feral charge"; bot.form=FORM_NONE;
    check("druid needs bear form",pull.GetPreActionName()=="dire bear form");
    for(int form : {FORM_BEAR,FORM_DIREBEAR}) { bot.form=form; check("ready bear has no pre-action",pull.GetPreActionName().empty()); }
    // [2026-12-09 站长口径] 熊T开怪前置必须保持变熊：开拉法术是 faerie fire 时也要先变熊。
    pull.pullActionName="faerie fire"; bot.form=FORM_NONE;
    check("faerie fire pull still needs bear form",pull.GetPreActionName()=="dire bear form");
    for(int form : {FORM_BEAR,FORM_DIREBEAR}) { bot.form=form; check("ready bear faerie fire pull has no pre-action",pull.GetPreActionName().empty()); }
    pull.pullActionName="feral charge"; bot.form=FORM_NONE;
    target.alive=false; check("dead target still rejected",!CanExecutePreparedPull(&ai,&target)); target.alive=true;
    target.sameMap=false; check("cross-map target still rejected",!CanExecutePreparedPull(&ai,&target)); target.sameMap=true;
    pull.authorized=false; check("unauthorized push waits for preparation",!CanExecutePreparedPull(&ai,&target)); pull.authorized=true;
    check("different target has no manual exemption",!CanExecutePreparedPull(&ai,&other));
    pull.pending=false; check("completed command has no pending exemption",!CanExecutePreparedPull(&ai,&target)); pull.pending=true;
    pull.openingMode=PullStrategy::OpeningMode::Automatic;
    check("automatic start delay retains existing behavior",StartDelay(&pull,true)==3000);
    check("automatic request waits for preparation",!RequestGate(&ai,&pull,&target));
    check("automatic execution waits for preparation",!CanExecutePreparedPull(&ai,&target));
    pull.openingMode=PullStrategy::OpeningMode::Ranged;
    check("manual ranged preparation has no fixed three second delay",StartDelay(&pull,true)==100);
    check("failed manual ranged preparation has no fixed delay",StartDelay(&pull,false)==100);
    check("manual ranged pull retains fast request",RequestGate(&ai,&pull,&target));
    check("manual ranged pull retains fast execution",CanExecutePreparedPull(&ai,&target));
    pull.openingMode=PullStrategy::OpeningMode::Automatic; pull.closeBoss=true;
    bot.grouped=true; prepared=true; entryReady=false; prepareCalls=0;
    check("close boss cannot admit a party still entering",!CanExecutePreparedPull(&ai,&target));
    check("entry failure does not populate admission cache",memory.bossPullAdmitted==0);
    entryReady=true;
    check("ready close boss records the exact request",CanExecutePreparedPull(&ai,&target)
        && memory.bossPullAdmitted==target.guid && memory.bossPullAdmittedRequest==pull.GetPullStartTime());
    prepared=false; prepareCalls=0;
    check("valid cached admission keeps existing fast path",CanExecutePreparedPull(&ai,&target) && prepareCalls==0);
    entryReady=false;
    check("cached admission cannot bypass a member falling behind",!CanExecutePreparedPull(&ai,&target));
    check("entry is rechecked before the cached fast path",prepareCalls==1);
    entryReady=true; ai::spread::configured=true; ai::spread::planReady=false;
    check("cached admission cannot bypass an unready live route",!CanExecutePreparedPull(&ai,&target));
    check("cached admission still resolves the configured route",ai::spread::planCalls==1);
    ai::spread::planReady=true;
    check("same request resumes after entry and route recover",CanExecutePreparedPull(&ai,&target));
    check("ordinary movement still rejects idle packs",!ai::pullback::MoveAllowed(&bot,10,0,0));
    ai::pullback::scans=0;
    check("combat push admits idle packs without obstacle scan",PushRoute(&bot,&target) && ai::pullback::scans==0);
    ai::pullback::routeSafe=false;
    check("combat push still stops for failed navigation",!PushRoute(&bot,&target)); ai::pullback::routeSafe=true;
    ai::pullback::hazardSafe=false;
    check("combat push still stops for hazards",!PushRoute(&bot,&target)); ai::pullback::hazardSafe=true;
    ai::pullback::navType=PATHFIND_INCOMPLETE;
    check("combat push admits the core's executable prefix",PushRoute(&bot,&target));
    for(int type : {PATHFIND_NOPATH,PATHFIND_SHORTCUT,PATHFIND_NOT_USING_PATH,PATHFIND_SHORT}) {
        ai::pullback::navType=type; check("combat push rejects invalid path flags",!PushRoute(&bot,&target));
    }
    ai::pullback::navType=0; ai::pullback::emptyPath=true;
    check("combat push rejects empty path",!PushRoute(&bot,&target)); ai::pullback::emptyPath=false;
    ai::pullback::targetPermitted=false;
    // TickCombatPush deliberately admits idle packs without a target exemption.
    // The targeted-movement overload owns the independent target-permission gate.
    check("targeted movement retains target protection gate",
        !ai::pullback::MoveAllowed(&bot,10,0,0,nullptr,true,&target)); ai::pullback::targetPermitted=true;
    kargath::occupied=true; ai::pullback::arenaSafe=false;
    check("combat push respects arena boundary",!PushRoute(&bot,&target));
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; production admission/prerequisites/route binding, explicit world stubs\n";
    return failures ? 1 : 0;
}
'''
cpp = out / 'push_opening.cpp'
cpp.write_text(fixture)
binary = out / 'push_opening'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g',
                '-fsanitize=undefined', str(cpp), '-o', str(binary)], check=True, timeout=60)
result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
(out / 'result.log').write_text(result.stdout + result.stderr)
(out / 'scope.json').write_text(json.dumps({'production': ['CanExecutePreparedPull', 'GetPreActionName',
    'PullRequestAction admission condition', 'PullStartAction duration condition',
    'TickCombatPush MoveAllowed call', 'MoveAllowed'],
    'limitations': 'Explicit party, spell and movement stubs; not a game or complete command execution.'}, indent=2))
print(result.stdout, end='')
result.check_returncode()
