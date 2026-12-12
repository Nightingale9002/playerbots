#!/usr/bin/env python3
"""Exercise extracted production LOS positioning functions with controlled world APIs.

Run with Python 3 and g++ on Linux/WSL. These are offline safety/wiring checks;
the fixture supplies world geometry, pathfinding and obstacle observations.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline', help='Git revision for the old solver cost comparison')
    parser.add_argument('--performance-only', action='store_true')
    parser.add_argument('--cadence-only', action='store_true', help='Run movement cadence integration independently of legacy world stubs')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='nearby-cast-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def read(relative):
        if args.baseline:
            return subprocess.check_output(['git', '-C', str(module), 'show', args.baseline+':'+relative], text=True)
        return (module / relative).read_text(encoding='utf-8-sig')

    def extract(relative, signature):
        source = read(relative)
        start = source.index(signature)
        # Default std::function arguments contain {} before the function body.
        match = re.search(r'\n    \{', source[start:])
        opening = start + match.end() - 1
        depth, end = 1, opening + 1
        while depth:
            depth += (source[end] == '{') - (source[end] == '}')
            end += 1
        block = source[start:end]
        manifest.append({'file': relative, 'signature': signature,
                         'sha256': hashlib.sha256(block.encode()).hexdigest()})
        return block

    parts = [read('playerbot/MovementPlanningTick.h').replace('#pragma once', ''), r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <list>
#include <optional>
#include <string>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t; using uint64=uint64_t;
using ObjectGuid=uint64;
constexpr float INVALID_HEIGHT=-100000;
constexpr int DIST_CALC_NONE=0, PATHFIND_NORMAL=1, PATHFIND_NOPATH=8,
    PATHFIND_INCOMPLETE=4, PATHFIND_SHORTCUT=2,PATHFIND_NOT_USING_PATH=16,PATHFIND_SHORT=32;
namespace G3D {
struct Vector3 {
    float x,y,z; Vector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
    Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}
    Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}
    Vector3 operator*(float s)const{return {x*s,y*s,z*s};}
    float squaredLength()const{return x*x+y*y+z*z;}
    float length()const{return std::sqrt(squaredLength());}
};
}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
namespace ai::updateperf {struct Scope {static void PositionRoute(){}};}
struct Stats {int height=0,los=0,scan=0,navigation=0,nativeLos=0;};
Stats stats;
using Predicate=std::function<bool(float,float,float)>;
Predicate visible,ground,terrain,idle,hazard,cone,front,sector,clear;
bool navigation=true,routeSafe=true,liveHazard=true,legacyLos=true,walk=true,
    ownerActive=false,patrolKnown=true,patrolScanned=true,admit=true,preparation=false,
    controlled=false,arena=true,combatSafety=true,gauntletRanged=false;
int pathType=PATHFIND_NORMAL;
float endpointOffset=0,groundHeight=0;
Movement::PointsArray routeOverride;
bool lastNative=false;float lastSourceHeight=0,lastTargetHeight=0;
struct Map {
    float GetHeight(float x,float y,float z,bool){++stats.height;return ground(x,y,z)?groundHeight:INVALID_HEIGHT;}
    bool IsInLineOfSight(float x,float y,float z,float,float,float tz,bool native){
        ++stats.los;if(native){++stats.nativeLos;lastNative=native;lastSourceHeight=z;lastTargetHeight=tz;}
        return native?visible(x,y,z):legacyLos;
    }
};
Map world;
namespace MaNGOS {bool IsValidMapCoord(float x,float y,float z){return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}}
struct Unit {
    float x=10,y=0,z=0,height=2;bool protectedIdle=false;int instance=0;
    ObjectGuid guid=1;
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetCollisionHeight()const{return height;}float GetOrientation()const{return 0;}
    uint32 GetEntry()const{return 1;}uint32 GetGUIDLow()const{return 1;}
    ObjectGuid GetObjectGuid()const{return guid;}
    float GetDistance(float a,float b,float c,int)const{return (x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c);}
};
struct Player:Unit {
    bool combat=true,tank=false,world=true;
    Player(){x=0;height=1;}
    Map* GetMap(){return &::world;}bool IsInMap(Unit* u){return instance==u->instance;}
    bool IsInWorld(){return world;}bool IsInCombat(){return combat;}
    uint32 GetMapId(){return 585;}uint32 GetInstanceId(){return instance;}
    char const* GetName(){return "fixture";}
};
struct PlayerbotAI {static bool IsTank(Player* b){return b->tank;}};
struct {void outError(char const*,...){}} sLog;
struct {bool combatMoveSafetyEnabled=true;} sPlayerbotAIConfig;
std::list<Unit*> nearby;
Unit* selected=nullptr;
struct PathFinder {
    Player* bot;Movement::PointsArray path;
    PathFinder(Player* b):bot(b){}
    bool calculate(float x,float y,float z){++stats.navigation;path=routeOverride.empty()?
        Movement::PointsArray{{bot->x,bot->y,bot->z},{x+endpointOffset,y,z}}:routeOverride;
        if(routeOverride.empty() && (pathType&PATHFIND_INCOMPLETE))
            path.back()={bot->x+(x-bot->x)*.5f,bot->y+(y-bot->y)*.5f,bot->z+(z-bot->z)*.5f};
        return navigation;}
    int getPathType(){return pathType;}auto const& getPath(){return path;}
    bool IsPathExecutable()const{return !(pathType&(PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return IsPathExecutable() && !(pathType&PATHFIND_INCOMPLETE);}
};
namespace janalai {void* ActiveInstance(Player*){return nullptr;}
bool FirewallPointSafe(Player*,float,float){return true;}
template<class T>bool FirewallPathSafe(Player*,T const&){return true;}}
namespace kargath {bool Active(Player*){return false;}std::optional<int> OccupiedBounds(Player*){return arena?std::optional<int>{}:1;}}
namespace akilzon {bool GauntletTankAdvance(Player*){return false;}bool GauntletRangedPosition(Player*){return gauntletRanged;}}
namespace bossarena {bool Inside(int,float,float){return arena;}}
namespace ai {namespace pullback {
struct Point {float x=0,y=0,z=0;};
struct FailureDetails {char const* reason=nullptr;Point probe,obstacle;float distance=0,radius=0;uint64 sourceGuid=0;uint32 sourceEntry=0;};
struct Obstacle {};
struct State {uint32 scanned=1;bool routesKnown=true;std::vector<Obstacle> obstacles;};
State state;
Player owner;
Player* Owner(Player*){return ownerActive?&owner:nullptr;}
State& OwnState(Player*){state.scanned=patrolScanned;state.routesKnown=patrolKnown;return state;}
bool PermittedIdleHostile(Player*,Unit*){return admit&&!preparation&&!controlled;}
Unit* AdmittedApproachTarget(Player*){return admit&&!preparation&&!controlled?selected:nullptr;}
bool CombatPositionDiagnosticDue(Player*,bool=false){return false;}
Point At(Player* b){return {b->x,b->y,b->z};}
float Distance(Point a,Point b){return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));}
std::vector<Obstacle> LiveObstacles(Player*,Movement::PointsArray const* =nullptr,Unit* =nullptr){return {};}
bool Clear(Point p,std::vector<Obstacle>const&,FailureDetails* =nullptr){return clear(p.x,p.y,p.z);}
bool RouteSafe(Player*,Movement::PointsArray const&,std::vector<Obstacle>const&,bool,FailureDetails*){return routeSafe;}
bool LiveHazardRouteSafe(Player*,Movement::PointsArray const&,FailureDetails*){return liveHazard;}
bool MoveAllowed(Player*,float,float,float,std::vector<Point>* =nullptr,bool=false,Unit* =nullptr,FailureDetails* =nullptr,bool* =nullptr);
''', extract('playerbot/PullbackSafety.cpp', '    bool MoveAllowed(Player* bot, float x, float y, float z, std::vector<Point>* checkedPath, bool ignoreIdleAdds,'), r'''
}}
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
float Dist2d(float x,float y,float a,float b){return std::hypot(x-a,y-b);}
std::list<Unit*> ScanHostiles(Player*,float){++stats.scan;return nearby;}
bool AdmitApproachTarget(Player*b,Unit*t){return ai::pullback::AdmittedApproachTarget(b)==t;}
bool TerrainOK(Map*,float,float x,float y,float& z,bool=true){return terrain(x,y,z);}
bool SlotHasLosTo(Unit*,Map*,float,float,float){return legacyLos;}
bool SafeFromIdleHostiles(Player*,float x,float y,std::list<Unit*>const& units){
    for(Unit* u:units)if(u->protectedIdle)return false;return idle(x,y,0);
}
bool SafeFromHazards(Player*,float x,float y){return hazard(x,y,0);}
bool TcMayMoveTo(Player*,float x,float y,float z){return cone(x,y,z);}
bool MeleeFrontUnsafe(Player*,Unit*,float x,float y){return !front(x,y,0);}
bool EpochBreathUnsafe(Unit*,float,float){return false;}
void EnforceSectors(float,float,float,int,float&x,float&y){if(!sector(x,y,0))x+=1;}
int AvoidMaskFor(int){return 0;}
bool PathSafeFromHazards(Player*,float,float,float,float x,float y,float z){return hazard(x,y,z);}
bool PathLooksWalkable(Map*,float,float,float,float,float,float,bool=true){++stats.navigation;return walk;}
bool IsBehindTarget(Unit*t,float x,float){return x<t->x;}
''']
    party = 'playerbot/PartyPositionCoordinator.h'
    parts.append(extract(party, '    inline bool FindNearbyCastPosition(Player* member, Unit* target, float minCenterRange,'))
    source = read(party)
    start = source.index('    inline bool FindCombatPositionAroundTarget(')
    sweep = source.find('    struct CombatPositionSweep')
    if sweep != -1:
        parts.append('#define HAS_COMBAT_POSITION_SWEEP')
    parts.append(source[sweep if sweep != -1 else start:source.index(';', start) + 1])
    if '    inline bool CheckedCombatPositionRoute(' in source:
        parts.append(extract(party, '    inline bool CheckedCombatPositionRoute('))
    parts.append(extract(party, '    inline bool FindNearestCombatPosition(Player* member, Unit* target, float minCenterRange,'))
    parts.append(extract(party, '    inline bool FindCombatPositionAroundTarget(Player* member, Unit* target, float minCenterRange,\n        float maxCenterRange, float& x, float& y, float& z, bool admittedPullTarget, bool center3d,'))
    parts.append(r'''
}
void reset(){
    stats={};visible=ground=terrain=idle=hazard=cone=front=sector=clear=[](float,float,float){return true;};
    navigation=routeSafe=liveHazard=legacyLos=walk=patrolKnown=patrolScanned=admit=arena=true;
    ownerActive=preparation=controlled=gauntletRanged=false;pathType=PATHFIND_NORMAL;endpointOffset=groundHeight=0;routeOverride.clear();
    sPlayerbotAIConfig.combatMoveSafetyEnabled=true;nearby.clear();selected=nullptr;
}
int main(){
    using namespace partypos;
    int checks=0;
    auto check=[&](char const* name,bool pass){++checks;std::cout<<(pass?"PASS ":"FAIL ")<<name<<'\n';if(!pass)std::exit(1);};
    Player bot;Unit target;float x=999,y=999,z=999;char const* reason=nullptr;
    auto solve=[&](){return FindNearbyCastPosition(&bot,&target,0,30,x,y,z,&reason);};
    reset();
    visible=[](float x,float,float){return x>1;};
    check("nearby LOS point restores output with one complete route",solve()&&std::abs(x-1.5f)<.01f&&stats.navigation==1);
    check("native collision heights and true LOS mode are used",lastNative&&lastSourceHeight==bot.height&&lastTargetHeight==target.height);
    check("hostiles scanned once",stats.scan==1&&reason==nullptr);
    reset();visible=[](float,float,float){return false;};x=y=z=999;
    check("fully occluded candidates do no pathfinding",!solve()&&stats.nativeLos==24&&stats.navigation==0&&stats.scan==0);
    check("failure leaves output coordinates untouched",x==999&&y==999&&z==999&&std::string(reason)=="los");
    reset();navigation=false;
    check("failed routes stop after four native calculations",!solve()&&stats.navigation==4&&std::string(reason)=="route-budget");
    reset();pathType=PATHFIND_NOPATH;
    check("no-path closed-door result stays rejected",!solve()&&stats.navigation==4);
    reset();pathType=PATHFIND_INCOMPLETE;
    check("a short prefix chooses its actual endpoint when cast LOS is restored",solve()&&stats.navigation==1&&std::abs(x-.75f)<.01f);
    reset();pathType=PATHFIND_INCOMPLETE;visible=[](float x,float,float){return std::abs(x-1.5f)<.01f;};
    check("a short prefix without actual endpoint LOS cannot select its requested point",!solve()&&stats.navigation==1);
    reset();pathType=PATHFIND_INCOMPLETE;routeOverride={{0,0,0},{-25,0,0}};
    check("a prefix outside actual casting range is not a casting position",!solve()&&stats.navigation==4);
    reset();pathType=PATHFIND_INCOMPLETE;routeOverride={{0,0,0},{.5f,0,0}};
    hazard=[](float x,float,float){return x>=1;};
    check("a prefix ending in a live hazard is not a casting position",!solve()&&stats.navigation==4);
    reset();selected=&target;pathType=PATHFIND_SHORTCUT;
    check("admitted approach still rejects shortcut paths",!solve()&&stats.navigation==4);
    reset();bot.combat=false;
    std::vector<ai::pullback::Point> checked;
    check("idle caster receives a real checked route",ai::pullback::MoveAllowed(&bot,20,5,0,&checked)
        &&checked.size()==2&&checked.back().x==20&&checked.back().y==5&&stats.navigation==1);
    reset();navigation=false;checked={{99,99,99}};
    check("idle caster cannot accept failed navigation",!ai::pullback::MoveAllowed(&bot,20,5,0,&checked)
        &&checked.empty()&&stats.navigation==1);
    reset();liveHazard=false;
    check("idle caster route still respects live hazards",!ai::pullback::MoveAllowed(&bot,20,5,0,&checked)
        &&checked.empty()&&stats.navigation==1);
    reset();navigation=false;
    check("boolean-only idle movement retains its existing shortcut",ai::pullback::MoveAllowed(&bot,20,5,0)
        &&stats.navigation==0);
    reset();gauntletRanged=true;navigation=false;
    check("idle gauntlet ranged boolean query still requires navigation",!ai::pullback::MoveAllowed(&bot,20,5,0)
        &&stats.navigation==1);
    reset();gauntletRanged=true;pathType=PATHFIND_SHORTCUT;
    check("idle gauntlet ranged cannot accept shortcut navigation",!ai::pullback::MoveAllowed(&bot,20,5,0,&checked)
        &&checked.empty()&&stats.navigation==1);
    reset();visible=[](float x,float,float){return x>1;};
    check("idle caster can reach its actual nearby casting position",solve()&&stats.navigation==1);
    bot.combat=true;
    reset();sPlayerbotAIConfig.combatMoveSafetyEnabled=false;
    check("requested cast route is still calculated when combat safety is disabled",solve()&&stats.navigation==1);
    reset();endpointOffset=1;
    check("a projected native endpoint outside old half-yard tolerance remains usable",solve()&&stats.navigation==1&&std::abs(x-2.5f)<.01f);
    reset();groundHeight=4;
    check("walkable native stairs above old three-yard height gate remain usable",solve()&&stats.navigation==1&&z==4);
    reset();endpointOffset=.25f;visible=[](float x,float,float){return std::abs(x-1.5f)<.01f;};
    check("actual path endpoint needs native cast LOS too",!solve()&&stats.navigation==1);
    reset();ground=[](float,float,float){return false;};
    check("invalid ground uses no LOS or routes",!solve()&&stats.navigation==0&&stats.los==0);
    reset();terrain=[](float,float,float){return false;};
    check("solid terrain blocks before pathfinding",!solve()&&stats.navigation==0);
    reset();hazard=[](float,float,float){return false;};
    check("unsafe destination blocks before pathfinding",!solve()&&stats.navigation==0);
    reset();idle=[](float,float,float){return false;};
    check("idle hostile destination blocks before pathfinding",!solve()&&stats.navigation==0);
    reset();front=[](float,float,float){return false;};
    check("front-cone destination remains forbidden",!solve()&&stats.navigation==0);
    reset();sector=[](float,float,float){return false;};
    check("forbidden sector remains forbidden",!solve()&&stats.navigation==0);
    reset();cone=[](float,float,float){return false;};
    check("tracked cone slot ownership rejects destination",!solve()&&stats.navigation==0);
    reset();routeSafe=false;
    check("unsafe pullback route is rejected",!solve()&&stats.navigation==4);
    reset();liveHazard=false;
    check("live hazard along native route is rejected",!solve()&&stats.navigation==4);
    reset();arena=false;
    check("arena boundary remains closed",!solve()&&stats.navigation==0);
    reset();selected=&target;target.protectedIdle=true;nearby={&target};
    check("existing admitted current target may approach",solve());
    preparation=true;
    check("preparation hold keeps idle target protected",!solve());preparation=false;controlled=true;
    check("control protection keeps idle target protected",!solve());controlled=false;
    Unit unrelated;unrelated.protectedIdle=true;nearby.push_back(&unrelated);
    check("admission never removes an unrelated idle unit",!solve());target.protectedIdle=false;
    reset();routeOverride={{0,0,0},{.75f,0,0},{1.5f,0,0}};
    visible=[](float x,float y,float){return std::abs(x-1.5f)<.01f&&std::abs(y)<.01f;};
    cone=[](float x,float,float){return std::abs(x-.75f)>.01f;};
    check("tracked cone crossing admits a safe endpoint",solve()&&stats.navigation==1);
    reset();routeOverride={{0,0,0},{.75f,0,0},{1.5f,0,0}};
    visible=[](float x,float y,float){return std::abs(x-1.5f)<.01f&&std::abs(y)<.01f;};
    idle=[](float x,float,float){return std::abs(x-.75f)>.01f;};
    check("idle hostile crossing admits a safe endpoint",solve()&&stats.navigation==1);
    reset();target.z=20;
    check("three-dimensional range filters before native routes",!FindNearbyCastPosition(&bot,&target,0,10,x,y,z,&reason)&&stats.navigation==0);
    target.z=0;
    reset();int callbacks=0;
    auto deny=[&](float,float,float){++callbacks;return false;};
    check("legacy around fallback respects rejecting callback",!FindNearestCombatPosition(&bot,&target,0,12,x,y,z,false,true,false,false,false,deny)&&callbacks>24);
    reset();
    auto side=[](float,float y,float){return y>1;};
    check("callback accepts a safe side point through around fallback",FindNearestCombatPosition(&bot,&target,0,12,x,y,z,false,true,false,false,false,side)&&y>1);
    reset();
    check("legacy caller without callback remains compatible",FindNearestCombatPosition(&bot,&target,0,12,x,y,z));
    check("direct around caller without new callback remains compatible",FindCombatPositionAroundTarget(&bot,&target,0,12,x,y,z));
    reset();
    check("around search finds the nearest point with one native route",
        FindCombatPositionAroundTarget(&bot,&target,1.5f,1.5f,x,y,z)
        &&std::abs(x-8.5f)<.01f&&std::abs(y)<.01f&&stats.navigation==1);
    reset();target.z=50;
    check("out-of-range floor candidates do no native pathfinding",
        !FindCombatPositionAroundTarget(&bot,&target,0,10,x,y,z,false,true)&&stats.navigation==0);
    target.z=0;
    reset();pathType=PATHFIND_INCOMPLETE;routeOverride={{0,0,0},{7,0,0}};
    check("generic position query returns the actual castable prefix endpoint",
        FindNearestCombatPosition(&bot,&target,0,12,x,y,z)&&x==7&&stats.navigation==1);
    reset();pathType=PATHFIND_INCOMPLETE;routeOverride={{0,0,0},{-30,0,0}};
    check("prefix outside range never becomes a requested casting endpoint",
        !FindCombatPositionAroundTarget(&bot,&target,0,3,x,y,z,false,true));
    reset();routeOverride={{0,0,0},{0,3,0},{8.5f,0,0}};
    cone=[](float,float y,float){return y<2;};
    check("actual detour crossing tracked danger admits a safe endpoint",
        FindCombatPositionAroundTarget(&bot,&target,1.5f,1.5f,x,y,z));
    reset();ownerActive=true;patrolKnown=false;
    check("player-directed route retains its native-only safety contract",
        FindNearestCombatPosition(&bot,&target,0,12,x,y,z,false,false,false,true)&&stats.navigation==1);
#ifdef HAS_COMBAT_POSITION_SWEEP
    reset();navigation=false;x=y=z=999;
    CombatPositionSweep sweep;
    auto budgeted=[&](){return FindNearestCombatPosition(&bot,&target,0,12,x,y,z,
        false,true,false,false,false,{},&sweep);};
    check("unreachable first frame yields after eight ring paths",
        !budgeted()&&sweep.Pending()&&sweep.ring==1&&sweep.direction==7
        &&stats.navigation==10&&x==999&&y==999&&z==999);
    auto const cursor=sweep.direction;
    auto const attempts=stats.navigation;
    {
        ai::movementplanning::Frame deferred(false);
        check("deferred frame leaves cursor and route count intact",!budgeted()&&sweep.direction==cursor&&stats.navigation==attempts);
    }
    check("next frame continues the same ring without rerunning the initial search",
        !budgeted()&&sweep.ring==1&&sweep.direction==15&&stats.navigation==attempts+8);
    navigation=true;
    check("a reachable resumed point clears the cursor",budgeted()&&!sweep.Pending()&&stats.navigation==attempts+9);
    reset();navigation=false;
    check("new blocked scan records continuation",!budgeted()&&sweep.Pending());
    ++target.guid;
    check("changed target identity starts at the first candidate again",
        !budgeted()&&sweep.ring==1&&sweep.direction==7&&stats.navigation==20);
    target.z=50;stats={};
    check("unreachable floor yields on the cheap point budget",
        !budgeted()&&sweep.Pending()&&stats.height<=52&&stats.navigation==1);
    target.z=0;reset();
    navigation=false;
    check("caller without a continuation can still test all rings",
        !FindNearestCombatPosition(&bot,&target,0,22,x,y,z,false,true)&&stats.navigation>300);
#endif
    reset();x=y=z=999;
    {
        ai::movementplanning::Frame deferred(false);
        check("nearby search defers without navigation or candidate scans",!solve()
            &&stats.navigation==0&&stats.height==0&&stats.scan==0&&std::string(reason)=="planning-deferred");
        check("nearest search defers without navigation",!FindNearestCombatPosition(&bot,&target,0,12,x,y,z)
            &&stats.navigation==0&&stats.scan==0);
        check("around search defers without navigation",!FindCombatPositionAroundTarget(&bot,&target,0,12,x,y,z)
            &&stats.navigation==0&&stats.scan==0);
        check("deferred planning keeps output coordinates untouched",x==999&&y==999&&z==999);
    }
    reset();int batches=0;ai::movementplanning::Cadence cadence;
    for(unsigned now=1000;now<2000;now+=10)
    {
        ai::movementplanning::Frame frame(cadence.Begin(now,565,2));
        if(FindCombatPositionAroundTarget(&bot,&target,1.5f,1.5f,x,y,z))++batches;
    }
    check("100 decision ticks run only two actual position searches",batches==2&&stats.navigation==2);
    std::cout<<"checks="<<checks<<"; extracted production functions; controlled geometry/navigation; not gameplay\n";
}
''')
    generated = '\n'.join(parts)
    if args.cadence_only:
        generated = generated[:generated.index('int main(){')] + r'''
int main(){using namespace partypos;Player bot;Unit target;float x=999,y=999,z=999;
char const* reason=nullptr;
reset();
{
    ai::movementplanning::Frame deferred(false);
    if(FindNearbyCastPosition(&bot,&target,0,12,x,y,z,&reason) || stats.navigation || stats.height || stats.scan
        || !reason || std::string(reason)!="planning-deferred")return 1;
    if(FindNearestCombatPosition(&bot,&target,0,12,x,y,z) || stats.navigation || stats.scan)return 2;
    if(FindCombatPositionAroundTarget(&bot,&target,0,12,x,y,z) || stats.navigation || stats.scan)return 3;
    if(x!=999 || y!=999 || z!=999)return 4;
}
reset();int batches=0,decisions=0;ai::movementplanning::Cadence cadence;
for(unsigned now=1000;now<2000;now+=10){
    ai::movementplanning::Frame frame(cadence.Begin(now,565,2));++decisions;
    if(FindCombatPositionAroundTarget(&bot,&target,1.5f,1.5f,x,y,z))++batches;
}
if(decisions!=100 || batches!=2 || stats.navigation!=2)return 5;
std::cout<<"PASS actual position solver: 100 decision ticks / 2 native route calculations; deferred queries do no geometry or scans\n";
}
'''
    if args.performance_only:
        generated = generated[:generated.index('int main(){')] + r'''
int main(){using namespace partypos;Player bot;Unit target;float x=999,y=999,z=999;
reset();bool selected=FindCombatPositionAroundTarget(&bot,&target,1.5f,1.5f,x,y,z);
std::cout<<"ring selected="<<selected<<" x="<<x<<" y="<<y<<" routes="<<stats.navigation<<'\n';
reset();target.z=50;
bool unreachable=FindCombatPositionAroundTarget(&bot,&target,0,10,x,y,z,false,true);
std::cout<<"floor selected="<<unreachable<<" routes="<<stats.navigation<<'\n';
return 0;}
'''
    fixture = output / 'nearby_cast_fixture.cpp'
    fixture.write_text(generated)
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2))
    binary = output / 'nearby_cast_fixture'
    subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-no-pie', '-fsanitize=address,undefined',
                    str(fixture), '-o', str(binary)], check=True, timeout=60)
    result = subprocess.run([str(binary)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout)
    print(result.stdout, end='')
    result.check_returncode()


if __name__ == '__main__':
    main()
