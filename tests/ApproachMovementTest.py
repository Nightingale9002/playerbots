#!/usr/bin/env python3
"""Compile production approach/obstacle/position functions against controlled world APIs.

Run from any directory: python3 tests/ApproachMovementTest.py [--output-dir DIR]
The world, admission dependencies and navigation are fixtures, not a game server.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='world-approach-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def extract(relative, signature):
        source = (module / relative).read_text(encoding='utf-8-sig')
        start = source.index(signature)
        cursor = source.index('(', start) + 1
        parameters = 1
        while parameters:
            parameters += (source[cursor] == '(') - (source[cursor] == ')')
            cursor += 1
        opening = source.index('{', cursor)
        depth, end = 1, opening + 1
        while depth:
            depth += (source[end] == '{') - (source[end] == '}')
            end += 1
        block = source[start:end]
        manifest.append({'file': relative, 'signature': signature,
                         'sha256': hashlib.sha256(block.encode()).hexdigest()})
        return block

    # Common.h is the only core include needed by the production geometry header.
    (output / 'Common.h').write_text('#pragma once\n#include <cstdint>\n'
        'using uint32=uint32_t; using uint64=uint64_t;\n')
    parts = ['#include "'+str(module/'playerbot/MovementPlanningTick.h')+'"', r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#define UI64FMTD "%llu"
struct WorldTimer { static unsigned getMSTime(){return 1;} static unsigned getMSTimeDiff(unsigned a,unsigned b){return b-a;} };
#include <optional>
#include <set>
#include <string>
#include <vector>
using uint8=uint8_t;
struct ObjectGuid {int value=0;ObjectGuid(int v=0):value(v){}operator int()const{return value;}unsigned long long GetRawValue()const{return value;}};
constexpr float IDLE_MOB_MARGIN=8.0f, HAZARD_MARGIN=2.0f;
constexpr int DIST_CALC_NONE=0, PATHFIND_NOPATH=1, PATHFIND_INCOMPLETE=2, PATHFIND_SHORTCUT=4,PATHFIND_NOT_USING_PATH=8,PATHFIND_SHORT=16;
constexpr int SPELL_AURA_MOD_ROOT=1, TYPEID_UNIT=1;
struct Player;
struct PlayerbotAI;
struct GroupReference {
    Player* member=nullptr;
    Player* getSource(){return member;} GroupReference* next(){return nullptr;}
};
struct Group {GroupReference* first=nullptr; GroupReference* GetFirstMember(){return first;}};
struct SpawnManager {
    std::map<int,unsigned> groups;
    unsigned GetGroupIdForObject(int id){return groups[id];}
};
struct Map {
    bool continent=true;
    SpawnManager spawns;
    bool IsContinent()const{return continent;} bool IsDungeon()const{return !continent;}
    unsigned GetCurrentUpdateDiff()const{return 0;}
    SpawnManager& GetSpawnManager(){return spawns;}
} worldMap;
int nextGuid=1;
struct Unit {
    int guid=nextGuid++, instance=0;
    Map* map=&worldMap;
    float x=0,y=0,z=0,reach=1.5f,aggro=5.0f;
    bool alive=true,world=true,combat=false,clearance=true,attackable=true;
    bool creature=true,controlled=false,breakable=false,root=false,admitted=true,engaged=false;
    bool elite=false,ignoreThreat=false,noThreat=false,ruleEnabled=false;
    unsigned level=70;
    float GetPositionX()const{return x;} float GetPositionY()const{return y;} float GetPositionZ()const{return z;}
    bool IsInWorld()const{return world;} bool IsAlive()const{return alive;} bool IsInCombat()const{return combat;}
    bool IsCreature()const{return creature;} bool IsCrowdControlled()const{return controlled;}
    bool HasBreakableByDamageCrowdControlAura()const{return breakable;}
    bool HasAuraType(int)const{return root;}
    bool IsInMap(Unit* unit)const{return map==unit->map&&instance==unit->instance;}
    bool IsWithinDist3d(float px,float py,float pz,float d)const{return GetDistance(px,py,pz,0)<d*d;}
    float GetCombatReach()const{return reach;} ObjectGuid GetObjectGuid()const{return guid;}
    unsigned GetGUIDLow()const{return guid;}unsigned GetInstanceId()const{return instance;}
    float GetAttackDistance(Player*)const{return aggro;}
    float GetDistance(float px,float py,float pz,int)const{return (px-x)*(px-x)+(py-y)*(py-y)+(pz-z)*(pz-z);}
    int GetEntry()const{return 1;} float GetOrientation()const{return 0;}
    unsigned GetMapId()const{return map->continent?530:532;} int GetTypeId()const{return TYPEID_UNIT;}
    unsigned GetLevel()const{return level;} unsigned GetLevelForTarget(Player*)const{return level;}
    bool IsElite()const{return elite;} bool IsIgnoringMisdirection()const{return false;}
};
using WorldObject=Unit;
using Creature=Unit;
struct Player:Unit {
    bool tank=false; Unit* victim=nullptr; PlayerbotAI* ai=nullptr;
    bool healer=false,teleporting=false;Group* group=nullptr;
    bool CanAttack(Unit* u){return u&&u->attackable;} Unit* GetVictim(){return victim;}
    Map* GetMap(){return map;} PlayerbotAI* GetPlayerbotAI(){return ai;}
    Group* GetGroup(){return group;} bool IsBeingTeleported(){return teleporting;}
};
struct Context {
    Unit* current=nullptr;
    struct Value {ObjectGuid Get(){return 1;}} value;
    template<class T> Value* GetValue(const char*){return &value;}
};
struct PlayerbotAI {
    Context context;
    static bool IsTank(Player* bot){return bot->tank;}
    static bool IsHeal(Player* bot){return bot->healer;}
    Context* GetAiObjectContext(){return &context;}
    Unit* GetUnit(ObjectGuid){return context.current;}
};
bool preparationWait=false, hazardsSafe=true, terrainSafe=true, navigationSafe=true;
int navigationType=0;
namespace ai {
namespace updateperf {struct Scope {static void PositionRoute(){}};}
namespace gruul {bool ThreatHold(Player*,Unit*,bool&,bool*){return false;}}
namespace encountergroup {bool HasAssignedOwner(Player*,Unit*){return false;}bool IsOwner(Player*,Unit*){return false;}}
namespace nightbane {bool IsSummonedSkeleton(Player*,Unit*){return false;}}
namespace curator {bool IsBoss(Unit*){return false;}}
namespace akilzon {bool GauntletBurstTarget(Player*,Unit*){return false;}bool GauntletTankAdvance(Player*){return false;}bool GauntletRangedPosition(Player*){return false;}bool GauntletPermitsPull(Player*,Unit*){return false;}}
namespace nightbane {bool IgnoresThreat(Player*,Unit*){return false;}}
namespace dpsfsm {bool WaitingForPreparation(PlayerbotAI*,Unit*){return preparationWait;}}
namespace targetadmission {bool AllowsAttack(Player*,Unit* unit){return unit->admitted;}}
struct AttackAction {
    static bool ShouldControlThreat(PlayerbotAI*,Player*,Unit*,bool strictEliteArea=false);
    static bool RedirectingThreatToTank(Player*){return false;}
};
namespace akilzon {
    enum class GauntletRide { None, Riding };
    GauntletRide GauntletRideOf(Player*) { return GauntletRide::None; }
}
struct PossibleAttackTargetsValue {
    static bool ProtectStar(Unit*, Player*) { return false; }
    static bool ProtectBreakableCC(Unit*, Player*) { return false; }
    static bool IgnoreModeOf(Unit* unit){return unit && (unit->ignoreThreat || unit->noThreat);}
};
namespace encountertactics {bool IgnoresThreat(Unit* unit){return unit&&unit->ignoreThreat;}}
namespace curatorburst {bool IsCuratorBoss(int){return false;}}
namespace curator {bool BurnPhase(Player*,Unit*){return false;}}
namespace targetpolicy {bool IgnoresThreat(bool ignored){return ignored;}}
namespace creaturecombat {
struct ThreatRule {bool Enabled()const{return false;}};
ThreatRule GetThreatRule(int,int){return {};}
}
}
namespace G3D {
struct Vector3 {
    float x,y,z; Vector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
    Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}
    Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}
    Vector3 operator*(float v)const{return {x*v,y*v,z*v};}
    float squaredLength()const{return x*x+y*y+z*z;} float length()const{return std::sqrt(squaredLength());}
};
}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct PathFinder {
    Player* bot; Movement::PointsArray path;
    PathFinder(Player* b):bot(b){}
    bool calculate(float x,float y,float z){path={{bot->x,bot->y,bot->z},{x,y,z}};return navigationSafe;}
    int getPathType(){return navigationType;} auto const& getPath(){return path;}
    bool IsPathExecutable()const{return navigationSafe && !(navigationType&(PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return IsPathExecutable() && !(navigationType&PATHFIND_INCOMPLETE);}
};
namespace janalai {void* ActiveInstance(Player*){return nullptr;}bool FirewallPointSafe(Player*,float,float){return true;}template<class T>bool FirewallPathSafe(Player*,T const&){return true;}}
struct {bool combatMoveSafetyEnabled=true;float combatMoveSafetyMargin=0;} sPlayerbotAIConfig;
struct Log {template<class... Args>void outError(char const*,Args...){}} sLog;
std::list<Unit*> nearby;
namespace MaNGOS {
template<class Check> struct UnitListSearcher {
    std::list<Unit*>& units;Check& check;
    UnitListSearcher(std::list<Unit*>& u,Check& c):units(u),check(c){}
    void Visit(Unit* u){if(check(u))units.push_back(u);}
};
}
namespace Cell {
template<class Searcher> void VisitAllObjects(float,float,Map*,Searcher& searcher,float){
    for(Unit* u:nearby)searcher.Visit(u);
}
}
namespace kargath {bool Active(Player*){return false;} std::optional<int> OccupiedBounds(Player*){return {};}}
namespace bossarena {bool Inside(int,float,float){return true;}}
namespace partypos {
bool EngagedByParty(Player*,Unit* unit){return unit->engaged;}
bool PathSafeFromHazards(Player*,float,float,float,float,float,float){return hazardsSafe;}
bool SafeFromHazards(Player*,float,float);
}
''', '#include "' + (module / 'playerbot/PullbackSafety.h').as_posix() + '"',
        'namespace MaNGOS {namespace XP {',
        extract('../../game/Tools/Formulas.h', 'inline bool IsTrivialLevelDifference(uint32 unitLvl, uint32 targetLvl)'),
        '}} namespace ai {',
        extract('playerbot/strategy/actions/AttackAction.cpp', 'bool AttackAction::ShouldControlThreat(PlayerbotAI* ai, Player* bot, Unit* target,'),
        '}', r'''
namespace ai {namespace pullback {
bool NeedsAggroClearance(Unit* unit){return unit->clearance;}
bool AdmittedEncounterApproach(Player*, Unit*){return false;}
bool LiveHazardRouteSafe(Player*,Movement::PointsArray const&,FailureDetails* =nullptr){return hazardsSafe;}
bool CombatPositionDiagnosticDue(Player*,bool){return false;}
''']
    for signature in ['Point At(Unit* unit)', 'float Distance(Point a, Point b)',
                      'float ObstacleDistance(Point p, Obstacle const& obstacle)',
                      'bool RouteSafe(Player* bot, Movement::PointsArray const& path,',
                      'bool PermittedIdleHostile(Player* bot, Unit* unit,',
                      'Unit* AdmittedApproachTarget(Player* bot)',
                      'std::vector<Obstacle> LiveObstacles(Player* bot, Movement::PointsArray const* path = nullptr,',
                      'bool PositionSafe(Player* bot, float x, float y, float z, FailureDetails* failure)',
                      'bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath, bool ignoreIdleAdds,',
                      'bool PathAllowed(Player* bot, std::vector<Point> const& points)']:
        parts.append(extract('playerbot/PullbackSafety.cpp', signature))
    parts.append(r'''
}}
namespace ai::zuljin {bool VortexPathNear(Unit*,float,float,float,unsigned){throw std::runtime_error("vortex adapter not covered by approach fixture");}}
namespace hazard {
enum class HazardKind{CastAoe,PlayerAura,IdleMobCircle,FrontCone,GroundAoe,SelfAuraAoe,ScriptPoint};
struct Hazard {HazardKind kind=HazardKind::IdleMobCircle;unsigned spell=0;int source=0;float x=0,y=0,z=0,radius=0;unsigned expiresAt=0;};
bool Dodges(Player*,Hazard const&){return true;}
Unit* SourceUnit(Player*,Hazard const&){return nullptr;}
bool FrontConeBlocks(Player*,Hazard const&,Unit*,float,float){return false;}
''')
    for signature in ['float Reach(Hazard const& value)',
                      'bool HazardBlocks(Player* bot, Hazard const& value, float x, float y, float z)',
                      'bool IdleMobHazard(Player* bot, Unit* unit, Hazard& out)',
                      'bool SafeFromIdleHostiles(Player* bot, float x, float y, std::list<Unit*> const& idle)']:
        parts.append(extract('playerbot/strategy/values/HazardsValue.cpp', signature))
    parts.append(r'''
}
namespace partypos {
using Point=ai::pullback::Point;
struct CombatPositionDiagnostic {
    enum Check {Range,Behind,Terrain,Los,Idle,Hazard,Move,Walk,DetourBudget,Navmesh,Endpoint};
    unsigned rejected[11]={};Check first=Range;Point firstProbe,idleProbe,storedA,storedB,moveProbe;
    bool idleObserved=false,storedObserved=false,moveObserved=false;
    ai::pullback::FailureDetails obstacle;char const* moveFailure=nullptr;
    bool Reject(Check c,float,float,float){++rejected[c];return false;}
    void NoteIdle(float,float,float){}void NoteStored(float,float,float,float){}void NoteMove(float,float,float){}
    void IdleObstacle(Player*,float,float,std::list<Unit*>const&){}
    void StoredSegmentObstacle(Player*,float,float,float,float){}
};

auto ScanHostiles(Player*,float){return nearby;}
float Dist2d(float x,float y,float a,float b){return std::hypot(x-a,y-b);}
bool TerrainOK(Map*,float,float,float,float&z,bool){z=0;return terrainSafe;}
bool SlotHasLosTo(Unit*,Map*,float,float,float){return true;}
bool SafeFromIdleHostiles(Player*b,float x,float y,std::list<Unit*>const&u){return hazard::SafeFromIdleHostiles(b,x,y,u);}
bool SafeFromHazards(Player*,float,float){return hazardsSafe;}
bool TcMayMoveTo(Player*,float,float,float){return true;}
bool MeleeFrontUnsafe(Player*,Unit*,float,float){return false;}
bool EpochBreathUnsafe(Unit*,float,float){return false;}
void EnforceSectors(float,float,float,int,float&,float&){}
int AvoidMaskFor(int){return 0;}
bool PathLooksWalkable(Map*,float,float,float,float,float,float,bool=true){return navigationSafe;}
bool IsBehindTarget(Unit*t,float x,float){return x<t->x;}
''')
    party = 'playerbot/PartyPositionCoordinator.h'
    parts.append(extract(party, 'inline bool AdmitApproachTarget(Player* bot, Unit* target)'))
    source = (module / party).read_text(encoding='utf-8-sig')
    forward = source.index('    inline bool FindCombatPositionAroundTarget(')
    parts.append(source[source.index('    struct CombatPositionSweep'):forward])
    parts.append(extract(party, 'inline bool CheckedCombatPositionRoute('))
    parts.append(source[forward:source.index(';', forward) + 1])
    parts.append(extract(party, 'inline bool FindNearestCombatPosition(Player* member, Unit* target, float minCenterRange,'))
    parts.append(extract(party, 'inline bool FindCombatPositionAroundTarget(Player* member, Unit* target, float minCenterRange,\n        float maxCenterRange, float& x, float& y, float& z, bool admittedPullTarget, bool center3d,'))
    parts.append(r'''
}
int main(){
    std::cout << std::unitbuf;
    using namespace partypos;
    using namespace ai::pullback;
    Player bot; PlayerbotAI ai; Unit target;
    bot.ai=&ai; bot.x=-20; bot.combat=true; nearby={&target};
    float x=0,y=0,z=0;
    int checks=0;
    auto check=[&](const char* name,bool pass){++checks;std::cout<<(pass?"PASS ":"FAIL ")<<name<<'\n';if(!pass)std::exit(1);};
    auto solve=[&](){return FindNearestCombatPosition(&bot,&target,0,4.5f,x,y,z,false,false,AdmitApproachTarget(&bot,&target));};
    check("unselected idle target blocks melee destination",!solve());
    ai.context.current=&target;
    check("world DPS current target admits a reachable melee destination",solve());
    check("nested position safety excludes current target",PositionSafe(&bot,-4,0,0));
    std::vector<Point> checkedPath;
    check("final movement gate returns checked path toward current target",MoveAllowed(&bot,-4,0,0,&checkedPath)&&checkedPath.size()==2);
    check("path revalidation excludes same current target",PathAllowed(&bot,{{-20,0,0},{-4,0,0}}));
    hazard::Hazard h;
    check("unified idle hazard excludes current target",!hazard::IdleMobHazard(&bot,&target,h));
    bot.victim=&target; ai.context.current=nullptr;
    check("world DPS actual victim can approach without AI selection",solve());
    bot.combat=false;
    check("first approach before combat flag can reach idle target",solve());
    bot.combat=true;
    auto denied=[&](const char* name){check(name,!AdmittedApproachTarget(&bot)&&!solve());};
    preparationWait=true; denied("preparation hold keeps idle target protected"); preparationWait=false;
    target.controlled=true; denied("controlled target remains protected"); target.controlled=false;
    target.breakable=true; denied("breakable control remains protected"); target.breakable=false;
    target.root=true; denied("rooted target remains protected"); target.root=false;
    target.admitted=false; denied("target attack admission remains mandatory"); target.admitted=true;
    target.attackable=false; denied("unattackable target remains protected"); target.attackable=true;
    target.instance=1; check("target in another instance receives no exemption",!AdmittedApproachTarget(&bot)); target.instance=0;
    target.alive=false; check("dead target receives no exemption",!AdmittedApproachTarget(&bot)); target.alive=true;
    bot.alive=false; check("dead bot receives no exemption",!AdmittedApproachTarget(&bot)); bot.alive=true;
    Player tank; tank.tank=true;
    GroupReference ref{&tank}; Group group{&ref}; bot.group=&group;
    worldMap.continent=false; target.elite=true;
    denied("same-level dungeon target with living tank retains threat control");
    target.level=61; check("grey dungeon target reuses existing exemption",solve());
    target.level=62; denied("core level boundary still requires threat control");
    target.level=70; worldMap.continent=true; target.elite=false;
    check("world ordinary mob with living tank reuses existing exemption",solve());
    target.elite=true; denied("world elite with living tank retains threat control");
    bot.group=nullptr; check("solo world elite reuses existing exemption",solve());
    worldMap.continent=false; check("solo dungeon target reuses existing exemption",solve());
    bot.group=&group; tank.tank=false; check("group without tank reuses existing exemption",solve()); tank.tank=true;
    tank.alive=false; check("group with dead tank reuses existing exemption",solve()); tank.alive=true;
    tank.instance=1; check("tank in another instance is not a threat controller",solve()); tank.instance=0;
    target.ignoreThreat=true; check("encounter threat exemption is reused",solve()); target.ignoreThreat=false;
    target.noThreat=true; check("configured no-threat-wait exemption is reused",solve()); target.noThreat=false;
    bot.group=nullptr; worldMap.continent=true; target.elite=false;
    bot.tank=true;
    check("tank retains existing victim admission",AdmitApproachTarget(&bot,&target)&&!AdmittedApproachTarget(&bot));
    bot.tank=false;
    Unit unrelated;
    worldMap.spawns.groups[target.guid]=7; worldMap.spawns.groups[unrelated.guid]=7;
    nearby.push_back(&unrelated);
    check("another idle creature in same spawn group still blocks",!solve()&&!MoveAllowed(&bot,-4,0,0));
    bot.combat=false;
    check("first approach still rejects another idle creature",!solve()&&!MoveAllowed(&bot,-4,0,0));
    bot.combat=true;
    check("explicit pull opener retains prior spawn group admission",MoveAllowed(&bot,-4,0,0,nullptr,false,&target));
    unrelated.controlled=true;
    check("explicit pull opener still protects controlled pack member",!MoveAllowed(&bot,-4,0,0,nullptr,false,&target));
    unrelated.controlled=false; unrelated.x=-12; unrelated.aggro=1;
    check("idle creature along route blocks despite clear endpoint",PositionSafe(&bot,-4,0,0)&&!MoveAllowed(&bot,-4,0,0));
    nearby={&target};
    terrainSafe=false; check("terrain obstruction still blocks solver",!solve()); terrainSafe=true;
    hazardsSafe=false; check("dangerous point or route still blocks",!solve()&&!MoveAllowed(&bot,-4,0,0)); hazardsSafe=true;
    navigationSafe=false; check("failed navigation still blocks",!solve()&&!MoveAllowed(&bot,-4,0,0)); navigationSafe=true;
    navigationType=PATHFIND_NOPATH; check("no-path flag remains rejected",!MoveAllowed(&bot,-4,0,0));
    navigationType=PATHFIND_INCOMPLETE; check("ordinary approach accepts executable prefix",MoveAllowed(&bot,-4,0,0)); navigationType=0;
    navigationType=PATHFIND_SHORTCUT; check("shortcut path remains rejected for admitted approach",!MoveAllowed(&bot,-4,0,0)); navigationType=0;
    target.combat=true; check("engaged target still permits melee position",solve());
    std::cout<<"checks="<<checks<<"; production functions; controlled world/navigation/admission dependencies; not gameplay\n";
}
''')
    source = '\n'.join(parts)
    fixture = output / 'world_approach_fixture.cpp'
    fixture.write_text(source)
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2))
    binary = output / 'world_approach_fixture'
    command = ['g++', '-std=c++17', '-O0', '-g', '-no-pie', '-fsanitize=address,undefined',
               '-I' + str(output), str(fixture), '-o', str(binary)]
    subprocess.run(command, check=True, timeout=60)
    result = subprocess.run([str(binary)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout)
    print(result.stdout, end='')
    result.check_returncode()


if __name__ == '__main__':
    main()
