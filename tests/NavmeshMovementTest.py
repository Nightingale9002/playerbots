#!/usr/bin/env python3
"""Exercise production route admission with explicit PathFinder/hazard doubles.

This checks partial/projected paths and hazard rejection, not native mesh data,
core collision sweeps or a running encounter.
"""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--baseline', help='PlayerBots Git revision for a negative control')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]

    def read(name):
        if args.baseline:
            return subprocess.check_output(['git', '-C', str(root), 'show', args.baseline + ':' + name], text=True)
        return (root / name).read_text(encoding='utf-8-sig')

    spread = read('playerbot/EncounterSpread.h')
    cast = read('playerbot/CastAvoidance.h')
    fixture = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <limits>
#include <map>
#include <vector>
using uint32=std::uint32_t;
namespace G3D {struct Vector3 {
 float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 p)const{return {x-p.x,y-p.y,z-p.z};}
 Vector3 operator+(Vector3 p)const{return {x+p.x,y+p.y,z+p.z};}
 Vector3 operator*(float f)const{return {x*f,y*f,z*f};}
 float squaredLength()const{return x*x+y*y+z*z;}float length()const{return std::sqrt(squaredLength());}
 float dot(Vector3 p)const{return x*p.x+y*p.y+z*p.z;}
};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
enum {PATHFIND_NORMAL=1,PATHFIND_SHORTCUT=2,PATHFIND_INCOMPLETE=4,PATHFIND_NOPATH=8,
 PATHFIND_NOT_USING_PATH=16,PATHFIND_SHORT=32};
namespace env {bool calculated=true,hazard=false,endHazard=false,retainedPrefix=false;int type=PATHFIND_NORMAL,geometryQueries=0;
Movement::PointsArray path{{0,0,0},{0,5,8},{8,5,12}};}
struct Map {bool IsInLineOfSight(float,float,float,float,float,float,bool){++env::geometryQueries;return false;}
 float GetHeight(float,float,float,bool){++env::geometryQueries;return -1000;}};
struct Unit {bool IsInWorld(){return true;}bool IsAlive(){return true;}bool IsInCombat(){return false;}
 float GetPositionX(){return 5;}float GetPositionY(){return 5;}float GetCombatReach(){return 1;}};
struct AI {bool IsJumping(){return false;}};
struct Player {float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
 uint32 GetGUIDLow(){return 1;}float GetCollisionHeight(){return 2;}bool IsFalling(){return false;}
 char const* GetName(){return "fixture";}AI* GetPlayerbotAI(){static AI a;return &a;}
 Map* GetMap(){static Map m;return &m;}};
struct PathFinder {explicit PathFinder(Player*){}bool calculate(float,float,float){return env::calculated;}
 bool IsPathExecutable()const{return env::retainedPrefix || !(env::type & (PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
 bool IsPathComplete()const{return env::calculated && !(env::type & (PATHFIND_NOPATH|PATHFIND_INCOMPLETE|PATHFIND_SHORT));}
 int getPathType(){return env::type;}Movement::PointsArray const& getPath(){return env::path;}};
struct Logger {template<class... A>void outError(char const*,A...) {}} sLog;
namespace ai::pullback {
struct Point {float x,y,z;};
bool NeedsAggroClearance(Unit*){return true;}
bool PlayerPullbackPathAllowed(Player*,std::vector<Point> const&){return !env::hazard && !env::endHazard;}
}
namespace ai::pathsafety {bool NonIntrudingSegment2D(float,float,float,float,float,float,float){return false;}}
namespace partypos {constexpr float IDLE_MOB_MARGIN=8;
bool PathSafeFromHazards(Player*,float,float,float,float,float,float){return !env::hazard;}
bool SafeFromHazards(Player*,float,float){return !env::endHazard;}
bool SafeFromIdleHostiles(Player*,float,float,std::list<Unit*>const&){return false;}
bool TerrainOK(Map*,float,float,float,float&){++env::geometryQueries;return false;}}
namespace castavoid {
@SEGMENT@
@REMAINING@
}
namespace ai::spread {
struct Point {float x=10,y=5,z=12;};enum class RouteEnd{Exact,Advance};
@ROUTE@
}
int main(){int checks=0,failures=0;auto check=[&](bool ok,char const* label){++checks;if(!ok){++failures;std::cout<<"FAIL "<<label<<'\n';}};
Player bot;Movement::PointsArray path;float cost=0;char const* failure=nullptr;ai::spread::Point goal;
env::type=PATHFIND_NORMAL|PATHFIND_NOT_USING_PATH;PathFinder native(&bot);
check(native.IsPathComplete()&&!native.IsPathExecutable(),"native completeness carries no navigation proof");
check(!ai::spread::Route(&bot,goal,path,cost,.5f),"complete native fallback cannot select a generated tactical route");
env::type=PATHFIND_NORMAL;
check(ai::spread::Route(&bot,goal,path,cost,.5f,&failure),"bent stair route accepts native endpoint beyond old projection tolerance");
check(cost>10&&env::geometryQueries==0,"route is measured without extra terrain or LOS samples");
env::type=PATHFIND_INCOMPLETE;env::path={{0,0,0},{0,5,8}};
check(!ai::spread::Route(&bot,goal,path,cost,.5f),"exact tactical destination rejects a legal prefix");
bool complete=true;
check(ai::spread::Route(&bot,goal,path,cost,.5f,nullptr,ai::spread::RouteEnd::Advance,&complete) && !complete,"ordinary approach carries prefix status and advances to the core endpoint");
env::retainedPrefix=true;env::type|=PATHFIND_SHORT;
check(ai::spread::Route(&bot,goal,path,cost,.5f,nullptr,ai::spread::RouteEnd::Advance),"retained point-limit prefix uses generation evidence instead of rejecting SHORT flags");
env::retainedPrefix=false;env::type=PATHFIND_INCOMPLETE;
env::hazard=true;check(ai::spread::Route(&bot,goal,path,cost,.5f,&failure,ai::spread::RouteEnd::Advance),"intermediate hazard cannot veto a safe partial-route endpoint");
env::hazard=false;env::endHazard=true;
check(!ai::spread::Route(&bot,goal,path,cost,.5f,&failure,ai::spread::RouteEnd::Advance),"projected endpoint inside a hazard still blocks movement");
env::endHazard=false;Unit idle;std::list<Unit*> units{&idle};
check(!castavoid::RemainingPathSafe(&bot,env::path,&failure,&units),"idle hostile intrusion still blocks movement");
for(int type:{PATHFIND_NOPATH,PATHFIND_SHORTCUT,PATHFIND_NOT_USING_PATH,PATHFIND_SHORT}){
 env::type=type;check(!ai::spread::Route(&bot,goal,path,cost,.5f),"failed shortcut is not treated as a walking route");}
env::type=PATHFIND_NORMAL;env::calculated=false;check(!ai::spread::Route(&bot,goal,path,cost,.5f),"failed calculation blocks movement");
env::calculated=true;env::path={{0,0,0}};check(!ai::spread::Route(&bot,goal,path,cost,.5f),"empty movement cannot launch");
std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;}
'''
    for marker, source, symbol in [
        ('@SEGMENT@', cast, '    inline bool SegmentSafe('),
        ('@REMAINING@', cast, '    inline bool RemainingPathSafe('),
        ('@ROUTE@', spread, '    inline bool Route('),
    ]:
        fixture = fixture.replace(marker, extract_function(source, symbol))
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='navmesh-movement-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out / 'fixture.cpp', out / 'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (out / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
