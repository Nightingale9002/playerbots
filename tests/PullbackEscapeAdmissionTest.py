#!/usr/bin/env python3
"""Production idle-route gate and geometry; controlled hazard predicate, no native navigation."""
import argparse, json, subprocess, tempfile
from pathlib import Path
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
root=Path(__file__).resolve().parents[1];out=args.output_dir or Path(tempfile.mkdtemp(prefix='pullback-escape-'));out.mkdir(parents=True,exist_ok=True)
(out/'Common.h').write_text('#pragma once\n#include <cstdint>\nusing uint32=uint32_t;using uint64=uint64_t;\n')
source=(root/'playerbot/PullbackSafety.cpp').read_text()
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
struct Player{};
namespace partypos {bool danger=false;bool SafeFromHazards(Player*,float x,float){return !danger||x!=0;}}
namespace G3D {struct Vector3 {float x,y,z;Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}Vector3 operator+(Vector3 b)const{return {x+b.x,y+b.y,z+b.z};}Vector3 operator*(float n)const{return {x*n,y*n,z*n};}float length()const{return std::sqrt(x*x+y*y+z*z);}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
'''
code+='\n#include "'+(root/'playerbot/PullbackSafety.h').as_posix()+'"\nnamespace ai::pullback {\n'
for signature in ('float Distance(Point a, Point b)', 'float ObstacleDistance(', 'bool RouteSafe('):code+='\n'+extract(source,signature)
code+=r'''
}
int main(){using namespace ai::pullback;Player p;
Obstacle at;at.radius=1;at.points={{0,0,0}};Obstacle next;next.radius=1;next.points={{4,0,0}};
assert(RouteSafe(&p,{{0,0,0},{3,0,0},{0,0,0},{8,0,0}},{at,next}));
assert(!RouteSafe(&p,{{0,0,0},{4,0,0}},{at,next}));
assert(!RouteSafe(&p,{{-3,0,0},{8,0,0}},{at,next}));
assert(RouteSafe(&p,{{-3,3,0},{8,3,0}},{at,next}));
partypos::danger=true;assert(RouteSafe(&p,{{0,0,0},{8,0,0}},{next},false));
assert(!RouteSafe(&p,{{-3,0,0},{0,0,0}},{},true));
assert(!RouteSafe(&p,{},{}));std::puts("PASS 7 idle/hazard escape admission checks");}
'''
cpp=out/'production.cpp';binary=out/'production';cpp.write_text(code)
r=subprocess.run(['g++','-std=c++17','-O1','-g','-no-pie','-fsanitize=address,undefined','-I'+str(out),str(cpp),'-o',str(binary)],capture_output=True,text=True)
if r.returncode:raise RuntimeError(r.stderr)
r=subprocess.run([str(binary)],capture_output=True,text=True);assert r.returncode==0,r.stderr
(out/'REGRESSION.json').write_text(json.dumps(dict(passed=True,scope=__doc__,output=r.stdout),indent=2));print(r.stdout)
