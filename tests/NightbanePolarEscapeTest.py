#!/usr/bin/env python3
"""Independent terrace escapes and melee attack/retreat order; world APIs are doubles."""
import argparse, hashlib, json, subprocess, tempfile
from pathlib import Path
from TankPullOrdersTest import extract

ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
root=Path(__file__).resolve().parents[1];source=(root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
out=args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-polar-escape-'));out.mkdir(parents=True,exist_ok=True)
code=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <map>
#include <mutex>
#include <cstdlib>
using uint32=unsigned;using uint64=unsigned long long;
struct ObjectGuid {unsigned value=0;bool operator==(ObjectGuid b)const{return value==b.value;}};
struct Group {unsigned GetId(){return 1;}};
namespace WorldTimer {unsigned getMSTime(){return 1;}}
struct Log {void outError(char const*,...){}}sLog;
constexpr float M_PI_F=3.14159265359f,TerraceX=-11126,TerraceY=-1923.7f,GridStep=M_PI_F/60;
namespace G3D {struct Vector3 {float x,y,z;Vector3(float x=0,float y=0,float z=91):x(x),y(y),z(z){}Vector3 operator-(Vector3 b)const{return {x-b.x,y-b.y,z-b.z};}float squaredLength()const{return x*x+y*y+z*z;}};}
namespace Movement {using PointsArray=std::vector<G3D::Vector3>;}
struct Player;
struct PlayerbotAI {bool melee=false;bool IsMelee(Player*){return melee;}static bool IsHeal(Player*){return false;}};
struct Player {G3D::Vector3 pos;unsigned guid=1;PlayerbotAI ai;PlayerbotAI* GetPlayerbotAI(){return &ai;}float GetCombinedCombatReach(Player*,bool){return 11;}unsigned GetGUIDLow(){return guid;}unsigned GetInstanceId(){return 15;}Group* GetGroup(){static Group g;return &g;}ObjectGuid GetObjectGuid(){return {guid};}float GetPositionX(){return pos.x;}float GetPositionY(){return pos.y;}float GetPositionZ(){return pos.z;}};
enum class Phase{Intro,Ground,Landing};
struct Fight {Player* boss;Phase phase=Phase::Ground;float groundX=0,groundY=0;uint64 generation=1;std::vector<Player*> members;Player* main=nullptr;Player* adds=nullptr;} fight;
Fight Find(Player*){return fight;}
namespace partypos {bool SafeFromHazards(Player* p,float x,float y){return std::hypot(x-p->pos.x,y-p->pos.y)>.25f;}}
unsigned admissionCalls=0;bool admit=true,visible=true;float blockedX=0;
using HealingSlots=std::vector<int>;HealingSlots PlannedHealingSlots(Fight const&){return {};}
bool PointAllowed(Player*,Fight const&,G3D::Vector3 const& p,char const** = nullptr,bool escaping=false,HealingSlots const* = nullptr,float = 0.0f){++admissionCalls;return admit&&p.x!=blockedX&&(escaping||visible);}
'''
for signature in ('bool GroundMelee(', 'int PolarAngle(', 'int EscapeTurn(', 'bool OrderEscapePoints('):code+='\n'+extract(source,signature)
code+=r'''
G3D::Vector3 polar(float r,int angle){return {TerraceX+r*std::cos(angle*GridStep),TerraceY+r*std::sin(angle*GridStep),91};}
int main(){
Player boss{polar(38,40)},bot{polar(38,50)},other=bot;other.guid=2;other.pos=polar(38,52);fight={&boss};fight.members={&bot,&other};
// Moving away from the boss's terrace angle no longer removes a safe exit.
auto far=polar(50,50),near=polar(38,49),away=polar(38,51),towards=polar(38,44);
Movement::PointsArray points{away,towards,near,far};assert(OrderEscapePoints(&bot,points));
assert(points.size()==4&&PolarAngle(points[0].x,points[0].y)==50);
// Another trapped member on the opposite side of the boss cannot veto this
// player's exit. Each caller consumes and orders its own candidate pool.
other.pos=polar(38,32);points={near};assert(OrderEscapePoints(&bot,points));assert(points.size()==1);
points={near};assert(OrderEscapePoints(&other,points));assert(points.size()==1);
fight.members.clear();++fight.generation;
// Point admission happens before native route work; angular ties use distance.
blockedX=far.x;points={far,towards,near};assert(OrderEscapePoints(&bot,points));assert(points.size()==2&&points[0].x==near.x);blockedX=0;
++fight.generation;auto closer=polar(40,50);points={far,closer};OrderEscapePoints(&bot,points);assert(points[0].x==closer.x);
// Melee prefers a safe attack point even when retreat has the smaller turn.
bot.ai.melee=true;auto attack=polar(38,44);points={far,attack};OrderEscapePoints(&bot,points);assert(points.size()==2&&points.front().x==attack.x);
bot.ai.melee=false;bot.pos=polar(38,41);points={away};OrderEscapePoints(&bot,points);assert(points.size()==1);bot.pos=polar(38,50);points={away};OrderEscapePoints(&bot,points);assert(points.size()==1);bot.ai.melee=true;
// Without an attack point, keep retreat destinations. Escape ignores LOS;
// ordinary output admission remains blocked until visibility is restored.
visible=false;points={far,attack};OrderEscapePoints(&bot,points);assert(points.size()==2);assert(!PointAllowed(&bot,fight,points.front()));visible=true;bot.ai.melee=false;
// The closed arc ends never become neighbours through atan2 wrapping.
++fight.generation;boss.pos=polar(38,90);bot.pos=polar(38,95);points={polar(38,1),polar(38,94)};OrderEscapePoints(&bot,points);assert(PolarAngle(points.front().x,points.front().y)==94);
// Landing uses the fixed landing endpoint; a flying boss cannot reverse sorting.
fight.phase=Phase::Landing;fight.groundX=polar(38,40).x;fight.groundY=polar(38,40).y;boss.pos=polar(38,80);bot.pos=polar(38,50);points={away,near};OrderEscapePoints(&bot,points);assert(points.size()==2&&EscapeTurn(&bot,points[0])==1);
admit=false;OrderEscapePoints(&bot,points);assert(points.empty());
fight.boss=nullptr;assert(!OrderEscapePoints(&bot,points));
std::puts("PASS independent escape in either angular direction, melee attack preference, retreat without LOS and minimum-turn ordering");
}
'''
results={}
for name,body in {'production':code,'negative_turn':code.replace('std::make_pair(turn,(point-start).squaredLength())', 'std::make_pair((point-start).squaredLength(),float(turn))'),'negative_melee':code.replace('melee && !canAttack(point)', 'false')}.items():
 cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(body)
 build=subprocess.run(['g++','-std=c++17','-O1','-g','-no-pie','-fsanitize=address,undefined',str(cpp),'-o',str(binary)],capture_output=True,text=True)
 if build.returncode:raise RuntimeError(build.stderr)
 r=subprocess.run([str(binary)],capture_output=True,text=True);results[name]=dict(rc=r.returncode,output=r.stdout+r.stderr)
 assert (r.returncode==0)==(name=='production'),(name,results[name])
(out/'REGRESSION.json').write_text(json.dumps(dict(passed=True,scope=__doc__,source_sha256=hashlib.sha256(source.encode()).hexdigest(),results=results),indent=2));print(results['production']['output'])
