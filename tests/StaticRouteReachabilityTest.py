#!/usr/bin/env python3
"""Production static reachability: distinguish partial routes from complete seating routes."""
from pathlib import Path
import argparse, json, subprocess, tempfile
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--output-dir',type=Path)
args=ap.parse_args()
root=Path(__file__).resolve().parents[1]
out=args.output_dir or Path(tempfile.mkdtemp(prefix='static-route-'))
out.mkdir(parents=True,exist_ok=True)
body=extract((root/'playerbot/PartyPositionCoordinator.h').read_text(),'inline bool PathLooksWalkable(')
code=r'''
#include <cassert>
#include <cstdio>
#include <vector>
namespace G3D {struct Vector3 {Vector3(float,float,float){}};}
enum {PATHFIND_NOPATH=1,PATHFIND_SHORTCUT=2,PATHFIND_NOT_USING_PATH=4,PATHFIND_SHORT=8};
struct Map {unsigned GetId(){return 532;}unsigned GetInstanceId(){return 15;}};
bool calculated=true,complete=true;unsigned type=0,count=2;
struct PathFinder {PathFinder(unsigned,unsigned){}bool calculate(G3D::Vector3,G3D::Vector3){return calculated;}
unsigned getPathType(){return type;}std::vector<int> getPath(){return std::vector<int>(count);}
bool IsPathComplete(){return complete;}};
'''+body+r'''
int main(){Map map;unsigned checks=0;auto check=[&](bool v){++checks;assert(v);};
auto route=[&](bool strict){return PathLooksWalkable(&map,0,0,0,25,0,0,strict);};
check(route(false)&&route(true));
complete=false;check(route(false));check(!route(true));
// A partial path remains unsuitable even when it has several useful segments.
count=10;check(!route(true));complete=true;check(route(true));
for(unsigned bad:{1u,2u,4u,8u}){type=bad;check(!route(false)&&!route(true));}
type=0;count=1;check(!route(true));count=2;calculated=false;check(!route(true));
check(!PathLooksWalkable(nullptr,0,0,0,0,0,0,true));
std::printf("PASS %u static route checks; native navmesh responses are doubles\n",checks);
}
'''
results={}
for name,source in {'production':code,'negative_partial':code.replace('(!requireComplete || finder.IsPathComplete())','true')}.items():
    assert name=='production' or source!=code
    cpp=out/(name+'.cpp');cpp.write_text(source)
    binary=out/name
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],check=True)
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]={'returncode':run.returncode,'output':run.stdout+run.stderr}
    assert (run.returncode==0)==(name=='production'),results[name]
(out/'REGRESSION.json').write_text(json.dumps({'scope':__doc__,'results':results},indent=2))
print(results['production']['output'],end='')
