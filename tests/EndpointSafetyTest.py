#!/usr/bin/env python3
"""Exercise actual tactical endpoint gates with explicit unit/nav/hazard doubles.

Checks destination admission for melee escape, bounded pursuit, Janalai, Zuljin
and wolf scoring. Does not validate native collision, maps or live encounters.
"""
from pathlib import Path
import argparse,json,subprocess,tempfile,hashlib
from TankPullOrdersTest import extract

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir',type=Path)
    args=ap.parse_args()
    root=Path(__file__).resolve().parents[1]
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='endpoint-safety-'))
    out.mkdir(parents=True,exist_ok=True)
    files=['MeleeTargetEscape.h','FleeManager.cpp','encounters/janalai/janalai.h',
           'encounters/zuljin/zuljin.cpp','BigBadWolfKite.h']
    sources={n:(root/'playerbot'/n).read_text(encoding='utf-8-sig') for n in files}
    code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>
using uint32=unsigned;
namespace G3D {struct Vector3 {
 float x=0,y=0,z=0;Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){}
 Vector3 operator-(Vector3 b)const{return{x-b.x,y-b.y,z-b.z};}
 float length()const{return std::sqrt(x*x+y*y+z*z);}
};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct Map {uint32 GetCurrentUpdateDiff(){return 100;}};
constexpr int MOVE_RUN=1;
struct Unit {
 float x=0,y=0,z=0;
 float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
 float GetObjectBoundingRadius()const{return .5f;}
 float GetDistance(float a,float b,float c)const{return G3D::Vector3{a-x,b-y,c-z}.length();}
};
struct Player:Unit {
 Map map;std::vector<Unit*> attackers;
 Map* GetMap(){return &map;}float GetSpeed(int)const{return 7;}
 float GetDistance(Unit* u)const{return Unit::GetDistance(u->x,u->y,u->z);}
 std::vector<Unit*> const& getAttackers(){return attackers;}
};
using Creature=Unit;
struct PlayerbotAI {Player* bot;Player* GetBot(){return bot;}};
class FleeManager {public:static bool CalculatePursuitPath(PlayerbotAI*,Unit*,std::vector<G3D::Vector3>&);};
namespace ai::fleerules {
struct Limits {Player* tank=nullptr;float x=0,y=0,radius=8;
 float Distance(float a,float b,float)const{return std::hypot(a-x,b-y);}} limits;
bool Pursuing(Player*,Unit*){return true;}bool Ignored(Player*,Unit*){return false;}
Limits Bounds(PlayerbotAI*,Unit*){return limits;}
Unit* ViewedTarget(PlayerbotAI*){return nullptr;}bool KeepsView(Player*,Unit*,float,float,float){return true;}
}
namespace partypos {
bool TerrainOK(Map*,float,float,float,float& z){z=0;return true;}
bool SlotHasLosTo(Player*,Map*,float,float,float){return true;}
}
namespace ai::pullback {
using Point=G3D::Vector3;bool badEnd=false,nearEnd=false;
bool MoveAllowed(Player* bot,float x,float y,float z,std::vector<Point>* path){
 *path={{bot->x,bot->y,bot->z},{100,100,0},{badEnd?100.0f:nearEnd?-1.0f:x,nearEnd?0.0f:y,z}};return true;}
}
namespace ai::meleeescape {
constexpr float Clearance=8;
@MELEE@
}
namespace ai::janalai {
bool active=true;void* ActiveInstance(Player*){return active?&active:nullptr;}
bool FirewallPointSafe(Player*,float x,float y){return std::hypot(x,y)>2 && std::abs(x)<20;}
@JANALAI@
}
namespace ai::zuljin {
bool Eagle(Player*){return true;}float VortexRadius(){return 2;}
std::vector<Creature*> winds;
auto Vortexes(Player*){return winds;}
bool VortexPathNear(Unit* v,float x,float y,float radius,uint32){return std::hypot(x-v->x,y-v->y)<=radius;}
@ZULJIN@
}
namespace wolf {
using Point=G3D::Vector3;constexpr float RenewSeconds=2;
float Distance(Point a,Point b){return std::hypot(a.x-b.x,a.y-b.y);}
@WOLF@
}
using namespace ai;
@FLEE@
unsigned checks=0;
void Check(bool ok){++checks;if(!ok)std::fprintf(stderr,"failed check %u\n",checks);assert(ok);}
int main(){
 Player bot,tank;Unit enemy;enemy.x=-2;bot.attackers={&enemy};PlayerbotAI ai{&bot};
 using Movement::PointsArray;
 Check(meleeescape::RouteClear(&bot,{&enemy},{{10,0,0},{-2,0,0},{10,0,0}}));
 Check(!meleeescape::RouteClear(&bot,{&enemy},{{10,0,0},{-2,0,0}}));
 Check(!meleeescape::RouteClear(&bot,{&enemy},{}));
 fleerules::limits={&tank,20,0,5};PointsArray path;
 Check(FleeManager::CalculatePursuitPath(&ai,&enemy,path));
 Check(path[1].x==100 && path.back().x==4);
 pullback::badEnd=true;Check(!FleeManager::CalculatePursuitPath(&ai,&enemy,path));
 pullback::badEnd=false;fleerules::limits={nullptr,0,0,8};
 Check(FleeManager::CalculatePursuitPath(&ai,&enemy,path));
 pullback::nearEnd=true;Check(!FleeManager::CalculatePursuitPath(&ai,&enemy,path));pullback::nearEnd=false;
 Check(janalai::FirewallPathSafe(&bot,PointsArray{{5,0,0},{0,0,0},{5,0,0}}));
 Check(!janalai::FirewallPathSafe(&bot,PointsArray{{5,0,0},{0,0,0}}));
 Check(!janalai::FirewallPathSafe(&bot,PointsArray{{5,0,0},{30,0,0}}));
 Check(!janalai::FirewallPathSafe(&bot,PointsArray{}));
 enemy.x=0;zuljin::winds={&enemy};
 Check(zuljin::EagleReturnSafe(&bot,{{-10,0,0},{0,0,0},{10,0,0}}));
 Check(!zuljin::EagleReturnSafe(&bot,{{-10,0,0},{0,0,0}}));
 Check(!zuljin::EagleReturnSafe(&bot,{}));
 Check(std::isfinite(wolf::EntryScore({{10,0,0},{0,0,0},{-10,0,0}},{0,0,0},7,20)));
 Check(!std::isfinite(wolf::EntryScore({}, {}, 7,0)));
 Check(!std::isfinite(wolf::EntryScore({{10,0,0},{-10,0,0}}, {},0,20)));
 std::printf("PASS %u endpoint policy checks; units, navigation and hazard geometry are doubles\n",checks);
}
'''
    bodies={
        '@MELEE@':'\n'.join(extract(sources['MeleeTargetEscape.h'],m) for m in
            ['inline float Radius(', 'inline bool ClearAt(', 'inline bool RouteClear(']),
        '@FLEE@':extract(sources['FleeManager.cpp'],'bool FleeManager::CalculatePursuitPath('),
        '@JANALAI@':extract(sources['encounters/janalai/janalai.h'],'template<class Points> inline bool FirewallPathSafe('),
        '@ZULJIN@':extract(sources['encounters/zuljin/zuljin.cpp'],'bool EagleReturnSafe('),
        '@WOLF@':extract(sources['BigBadWolfKite.h'],'inline float EntryScore('),
    }
    for marker,body in bodies.items():code=code.replace(marker,body)
    cpp=out/'endpoint.cpp';exe=out/'endpoint';cpp.write_text(code)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(exe)],check=True)
    run=subprocess.run([str(exe)],capture_output=True,text=True)
    receipt=dict(exit_code=run.returncode,output=run.stdout+run.stderr,scope=__doc__,
                 source_sha256={n:hashlib.sha256(s.encode()).hexdigest() for n,s in sources.items()})
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt));run.check_returncode()

if __name__=='__main__':main()
