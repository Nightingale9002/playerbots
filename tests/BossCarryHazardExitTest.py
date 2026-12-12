#!/usr/bin/env python3
"""Replay the recorded Gruul carry rejection with production route/exit gates.

World objects, hazards and PathFinder are doubles. The recorded polyline is
supplied explicitly; this is not native mesh/collision or encounter validation.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
sys.dont_write_bytecode=True
from TankPullOrdersTest import extract

TEMPLATE=r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <list>
#include <limits>
#include <map>
#include <vector>
#include "playerbot/EscapePathSafety.h"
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
struct Player;
namespace hazard {
 struct Guid {unsigned long long GetRawValue()const{return 0;}};
 enum class HazardKind {GroundAoe,SelfAuraAoe,ScriptPoint,IdleMobCircle,CastAoe,PlayerAura,FrontCone,EnemyBuffGround};
 enum class WarningClock {None};
 struct Hazard {float x=0,y=0,z=0,radius=10.5f;Guid source;HazardKind kind=HazardKind::GroundAoe;uint32 spell=0,expiresAt=0;
  struct {WarningClock clock=WarningClock::None;} warning;};
 float Reach(Hazard const& h){return h.radius;}
 bool Dodges(Player*,Hazard const&){return true;}
 bool HazardBlocks(Player*,Hazard const& h,float x,float y,float){return std::hypot(x-h.x,y-h.y)<=h.radius;}
}
struct WorldPosition {float x=0,y=0;uint32 map=565;uint32 getMapId()const{return map;}float getX()const{return x;}float getY()const{return y;}};
struct HazardPosition {WorldPosition first;hazard::Hazard info;};
struct HazardValue {std::list<HazardPosition> hazards;auto Get(){return hazards;}};
struct Context {HazardValue value;template<class T>HazardValue* GetValue(char const*){return &value;}};
struct AI {Context ctx;Context* GetAiObjectContext(){return &ctx;}bool IsJumping(){return false;}};
using PlayerbotAI=AI;
struct Player {G3D::Vector3 at;AI ai;
 float GetPositionX(){return at.x;}float GetPositionY(){return at.y;}float GetPositionZ(){return at.z;}
 uint32 GetMapId(){return 565;}uint32 GetGUIDLow(){return 3973;}AI* GetPlayerbotAI(){return &ai;}
 char const* GetName(){return "Kafpitzgky";}bool IsFalling(){return false;}};
struct Unit {bool IsInWorld(){return true;}bool IsAlive(){return true;}bool IsInCombat(){return false;}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetCombatReach(){return 1;}};
struct Logger {template<class...T>void outError(char const*,T...){}} sLog;
namespace env {Movement::PointsArray path;bool calculated=true,executable=true,complete=true;}
struct PathFinder {explicit PathFinder(Player*){}bool calculate(float,float,float){return env::calculated;}
 bool IsPathExecutable(){return env::executable;}bool IsPathComplete(){return env::complete;}
 auto const& getPath(){return env::path;}};
namespace partypos {
 constexpr float IDLE_MOB_MARGIN=8;
 bool SafeFromIdleHostiles(Player*,float,float,std::list<Unit*>const&){return true;}
 bool SafeFromHazards(Player* bot,float x,float y){for(auto const& h:bot->ai.ctx.value.hazards)if(hazard::HazardBlocks(bot,h.info,x,y,bot->at.z))return false;return true;}
 bool PathSafeFromHazards(Player* bot,float ax,float ay,float,float bx,float by,float){
  for(int i=0;i<=8;++i)if(!SafeFromHazards(bot,ax+(bx-ax)*i/8,ay+(by-ay)*i/8))return false;return true;}
}
namespace ai::nightbane {bool MayCrossCharredEarth(Player*){return false;}}
namespace ai::botmove {
 using Point=G3D::Vector3;
 bool OutsideHazards(Player* bot,std::vector<hazard::Hazard> const& zones,G3D::Vector3 const& p){for(auto const& h:zones)if(hazard::HazardBlocks(bot,h,p.x,p.y,p.z))return false;return true;}
 bool RouteHazardBlocks(Player* bot,hazard::Hazard const& h,float x,float y,float z){return hazard::HazardBlocks(bot,h,x,y,z);}
 @HAZARD@
}
namespace ai::pullback {
 struct Point {float x,y,z;};struct FailureDetails {char const* reason=nullptr;Point probe,obstacle;float distance=0,radius=0;unsigned long long sourceGuid=0;};
 float SegmentDistance(Point p,Point a,Point b){G3D::Vector3 x{a.x,a.y,a.z},d{b.x-a.x,b.y-a.y,b.z-a.z},v{p.x-a.x,p.y-a.y,p.z-a.z};float t=d.squaredLength()?std::clamp(v.dot(d)/d.squaredLength(),0.f,1.f):0;return (v-d*t).length();}
 bool NeedsAggroClearance(Unit*){return true;}
 @LIVE@
}
namespace ai::janalai {bool FirewallPathSafe(Player*,std::vector<ai::pullback::Point> const&){return true;}}
namespace ai::kargath {bool Active(Player*){return false;}}
namespace ai::bossarena {struct Bounds{};bool Inside(Bounds,float,float){return true;}}
namespace ai::kargath {ai::bossarena::Bounds const* OccupiedBounds(Player*){return nullptr;}}
namespace ai::pullback {@PLAYER@}
namespace castavoid {@SEGMENT@
@REMAINING@}
namespace ai::spread {
 struct Point {float x=0,y=0,z=0;};enum class RouteEnd {Exact,Advance};
 @ROUTE@
 bool CarryRoute(Player* bot,Point const& probe,Movement::PointsArray& path,float& cost){
  struct {struct {float arrivalTolerance=.25f;}geometry;} profile;
  char const* failure=nullptr;auto trace=[](char const*){};auto hold=[](){};
  @CALL@
  return true;
 }
}
unsigned checks=0;
void Check(bool ok){++checks;if(!ok){std::fprintf(stderr,"failed check %u\n",checks);std::abort();}}
void Circle(Player& p,float x,float y,float r=10.5f){p.ai.ctx.value.hazards.push_back({{x,y,565},{x,y,0,r}});}
int main(){
 Player bot;Movement::PointsArray path;float cost=0;
 // Actual rejected native path segments and Cave In centers, packet replay.
 struct Recorded {G3D::Vector3 a,b;float x,y;};
 for(auto const& s:std::vector<Recorded>{
  {{192.157f,371.067f,-2.308f},{196.004f,369.971f,-3.597f},182.850922f,370.250061f},
  {{194.342f,369.944f,-2.936f},{198.200f,368.885f,-4.314f},189.784317f,378.221222f},
  {{194.686f,369.319f,-3.126f},{198.554f,368.299f,-4.422f},189.784317f,378.221222f}}){
  bot.at=s.a;bot.ai.ctx.value.hazards.clear();Circle(bot,s.x,s.y);env::path={s.a,s.b};
  ai::spread::Point goal{s.b.x,s.b.y,s.b.z};
  Check(ai::spread::Route(&bot,goal,path,cost,.25f)); // safe endpoint admits an unsafe origin
  Check(ai::spread::CarryRoute(&bot,goal,path,cost));Check(cost>0); // actual driver opts in
 }
 bot.at={0,0,0};bot.ai.ctx.value.hazards.clear();Circle(bot,-2,0,3);
 ai::spread::Point goal{4,0,0};env::path={{0,0,0},{4,0,0}};
 Check(ai::spread::CarryRoute(&bot,goal,path,cost));
 // A native projected prefix still inside the circle cannot be a carry stop.
 env::path={{0,0,0},{.5f,0,0}};Check(!ai::spread::CarryRoute(&bot,goal,path,cost));
 // Unsafe origins may bend toward the center before leaving.
 env::path={{0,0,0},{-1,0,0},{4,0,0}};Check(ai::spread::CarryRoute(&bot,goal,path,cost));
 // Unsafe origins admit re-entry and other fire; safe origins still reject traversal.
 env::path={{0,0,0},{4,0,0},{-1,0,0},{4,0,0}};Check(ai::spread::CarryRoute(&bot,goal,path,cost));
 bot.at={-6,0,0};env::path={{-6,0,0},{4,0,0}};Check(!ai::spread::CarryRoute(&bot,goal,path,cost));
 bot.at={0,0,0};Circle(bot,2,0,.5f);env::path={{0,0,0},{4,0,0}};Check(ai::spread::CarryRoute(&bot,goal,path,cost));
 // A projected start cannot hide fire between the bot and that prefix.
 bot.ai.ctx.value.hazards.clear();Circle(bot,2,0,.5f);env::path={{3,0,0},{4,0,0}};
 Check(!ai::spread::CarryRoute(&bot,goal,path,cost));
 bot.ai.ctx.value.hazards.clear();env::path={{0,0,0},{4,0,0}};
 env::executable=false;Check(!ai::spread::CarryRoute(&bot,goal,path,cost));env::executable=true;
 env::complete=false;Check(ai::spread::CarryRoute(&bot,goal,path,cost));
 Check(!ai::spread::Route(&bot,goal,path,cost,.25f));
 std::printf("%u checks passed\n",checks);
}
'''

def main():
 parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output-dir',type=Path);args=parser.parse_args()
 root=Path(__file__).resolve().parents[1];out=args.output_dir or Path(tempfile.mkdtemp(prefix='boss-carry-exit-'));out.mkdir(parents=True,exist_ok=True)
 sources={name:(root/'playerbot'/name).read_text(encoding='utf-8-sig') for name in ('EncounterSpread.h','EncounterPositioning.h','CastAvoidance.h','PullbackSafety.cpp','strategy/values/HazardsValue.cpp')}
 driver=sources['EncounterPositioning.h'];start=driver.index('if (!Route(bot, candidate,');stop=driver.index('auto const endpoint=path.back();',start)
 call=driver[start:stop].strip().replace('candidate, path', 'probe, path')
 code=TEMPLATE
 for marker,body in {
  '@HAZARD@':'\n'.join(extract(sources['strategy/values/HazardsValue.cpp'],name) for name in
      ('bool HazardChecksRoute(', 'static bool IsGroundObstacle(', 'static bool ClearsGroundObstacle(', 'bool HazardRouteSafe(')),
  '@LIVE@':extract(sources['PullbackSafety.cpp'],'bool LiveHazardRouteSafe('),
  '@PLAYER@':extract(sources['PullbackSafety.cpp'],'bool PlayerPullbackPathAllowed('),
  '@SEGMENT@':extract(sources['CastAvoidance.h'],'inline bool SegmentSafe('),
  '@REMAINING@':extract(sources['CastAvoidance.h'],'inline bool RemainingPathSafe('),
  '@ROUTE@':extract(sources['EncounterSpread.h'],'inline bool Route('),
  '@CALL@':call,
 }.items():code=code.replace(marker,body)
 cases={'production':code}
 results={}
 for name,body in cases.items():
  cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(body,encoding='utf8')
  build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(root),str(cpp),'-o',str(binary)],capture_output=True,text=True)
  (out/(name+'_compile.log')).write_text(build.stdout+build.stderr)
  if build.returncode:raise RuntimeError(build.stderr)
  run=subprocess.run([str(binary)],capture_output=True,text=True);results[name]=dict(returncode=run.returncode,output=run.stdout+run.stderr)
  assert (run.returncode==0)==(name=='production'),(name,results[name])
 receipt=dict(passed=True,scope=__doc__,source_sha256={n:hashlib.sha256(s.encode()).hexdigest() for n,s in sources.items()},results=results)
 (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))

if __name__=='__main__':main()
