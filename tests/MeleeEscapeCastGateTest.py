#!/usr/bin/env python3
"""Run the production melee-escape controller and its real FSM return branch.

World objects, route planning and spline launch are explicit doubles. This is
cast/rotation arbitration coverage, not a navigation or live encounter test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path, help='Controller override for a negative control')
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
core = module.parents[2]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='melee-escape-cast-gate-'))
out.mkdir(parents=True, exist_ok=True)
header = args.source or module / 'playerbot/MeleeTargetEscape.h'
production = '\n'.join(line for line in header.read_text().splitlines()
                       if not line.startswith(('#include', '#pragma')))
outer = (module / 'playerbot/PlayerbotAI.cpp').read_text()
dispatch = extract(outer, '    if (ai::meleeescape::Tick(ai, ai->meleeEscapeMovement))')
state = '\n'.join(line for line in (module / 'playerbot/BotMovementState.h').read_text().splitlines()
                  if not line.startswith(('#include', '#pragma')))
stub = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <vector>
using uint32=uint32_t;
namespace G3D {struct Vector3 {float x=0,y=0,z=0;
 Vector3()=default;Vector3(float a,float b,float c):x(a),y(b),z(c){};};}
'''
stub += '#include "' + (core / 'src/game/MotionGenerators/MovementOwnership.h').as_posix() + '"\n' + state
stub += r'''
constexpr int FORCED_MOVEMENT_RUN=1;
struct Unit {
 float x=0,y=0,z=0,radius=.5f;uint32 guid=2,map=568,instance=1;
 bool alive=true,world=true,hostile=true,melee=true,banished=false;Unit* victim=nullptr;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInMap(Unit* other){return map==other->map&&instance==other->instance;}
 Unit* GetVictim(){return victim;}float GetPositionX(){return x;}float GetPositionY(){return y;}
 float GetPositionZ(){return z;}float GetObjectBoundingRadius(){return radius;}
 uint32 GetGUIDLow(){return guid;}
};
struct Spline {bool finalized=true;uint32 id=1;bool Finalized(){return finalized;}uint32 GetId(){return id;}};
struct Player;
struct MotionMaster {
 Player* bot;MovementOwnership ownership;MovementOwner requested=MovementOwner::Ordinary;
 bool launch=true,physical=true;int attempts=0,stops=0;std::vector<G3D::Vector3> path;
 struct MovementScope {MotionMaster& m;MovementOwner previous;
  MovementScope(MotionMaster& m,MovementOwner o):m(m),previous(m.requested){m.requested=o;}
  ~MovementScope(){m.requested=previous;}};
 bool CanChangeMovement(){return physical&&ownership.MaySubmit(requested);}
 bool OwnsBotMovement(MovementOwner owner){return ownership.Owns(owner);}
 bool ReserveBotMovement(MovementOwner owner){return ownership.Reserve(owner);}
 void StopOwnedBotMovement(MovementOwner owner);
 void MovePath(std::vector<G3D::Vector3>&,int,bool,bool);
};
struct GroupReference {Player* source=nullptr;GroupReference* getNext=nullptr;
 Player* getSource(){return source;}GroupReference* next(){return getNext;}};
struct Group {GroupReference first;GroupReference* GetFirstMember(){return &first;}};
struct Player:Unit {
 bool teleport=false,real=false,charmed=false,tank=false,heal=true,ranged=false,casting=false;
 int interruptions=0;Group* group=nullptr;Spline spline;Spline* movespline=&spline;
 MotionMaster motion{this};std::set<Unit*> attackers;
 bool IsBeingTeleported(){return teleport;}bool isRealPlayer(){return real;}bool HasCharmer(){return charmed;}
 uint32 GetMapId(){return map;}uint32 GetInstanceId(){return instance;}
 Group* GetGroup(){return group;}void* GetMap(){return nullptr;}
 std::set<Unit*> const& getAttackers(){return attackers;}MotionMaster* GetMotionMaster(){return &motion;}
 float GetDistance(Unit* other){return std::max(0.f,std::sqrt((x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z))-radius-other->radius);}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return casting;}
 void InterruptNonMeleeSpells(bool){++interruptions;casting=false;}
};
void MotionMaster::StopOwnedBotMovement(MovementOwner owner){
 if(ownership.Owns(owner)){++stops;bot->spline.finalized=true;}ownership.Release(owner);}
void MotionMaster::MovePath(std::vector<G3D::Vector3>& points,int,bool,bool){
 ++attempts;if(!CanChangeMovement())return;
 if(!launch){bot->spline.finalized=true;ownership.Reset();return;}
 path=points;bot->spline.finalized=false;++bot->spline.id;ownership.Commit(requested);}
struct PlayerbotAI {
 Player* bot;bool movable=true;BotMeleeEscapeMovement meleeEscapeMovement;
 int resets=0,ordinary=0;
 Player* GetBot(){return bot;}bool CanMove(){return movable;}bool IsRanged(Player* p){return p->ranged;}
 static bool IsTank(Player* p){return p->tank;}static bool IsHeal(Player* p){return p->heal;}
 void ResetAIInternalUpdateDelay(){++resets;}void Update();
};
struct Facade{bool IsHostileTo(Player*,Unit* enemy){return enemy->hostile;}}sServerFacade;
namespace env {
 bool terrain=true,navigable=true,los=true,mechanic=false,seat=false;
 Unit* pursuer=nullptr;Player* receivingTank=nullptr;
 std::vector<Unit*> hostiles;std::set<Unit*> engaged;
 int emergency=0;
}
namespace ai {
struct PossibleAttackTargetsValue{static bool IsMeleeAttacker(Unit* e,bool){return e->melee;}};
namespace partypos {
 constexpr int ROLE_HEALER=3;
 bool MechanicOwnsPosition(Player*){return env::mechanic;}
 bool SeatActive(Player*){return env::seat;}auto SeatActiveProvider(){return &SeatActive;}
 bool EngagedByParty(Player*,Unit* e){return env::engaged.count(e);}
 auto ScanHostiles(Player*,float){return env::hostiles;}
 float UsableCombatRange(Player*,Unit*,int){return 35;}
 bool SlotHasLosTo(Unit*,void*,float,float,float){return env::los;}
 bool TerrainOK(void*,float bz,float,float,float& z){z=bz;return env::terrain;}
}
namespace fleerules {
 void StopObsolete(PlayerbotAI*){}bool Ignored(Player*,Unit*){return false;}
 Unit* Source(Player*,Unit*){return env::pursuer;}
 struct PursuitBounds{Player* tank;float radius=5;
  float Distance(float x,float y,float z)const{return tank?std::sqrt((x-tank->x)*(x-tank->x)+(y-tank->y)*(y-tank->y)+(z-tank->z)*(z-tank->z)):100;}};
 PursuitBounds Bounds(PlayerbotAI*,Unit*){return {env::receivingTank};}
 void Track(PlayerbotAI*,Unit*,uint32){}
}
namespace pullback {
 struct Point{float x,y,z;};
 bool MoveAllowed(Player* b,float x,float y,float z,std::vector<Point>* points){
  points->clear();if(!env::navigable)return false;
  *points={{b->x,b->y,b->z},{x,y,z}};return true;}
}
namespace dpsfsm {void TickEmergencyInstants(PlayerbotAI*){++env::emergency;}}
}
struct FleeManager {static bool CalculatePursuitPath(PlayerbotAI* ai,Unit*,std::vector<G3D::Vector3>& path){
 if(!env::navigable)return false;auto b=ai->GetBot();auto bounds=ai::fleerules::Bounds(ai,nullptr);
 if(bounds.tank&&bounds.Distance(b->x,b->y,b->z)<=bounds.radius)return false;
 path={{b->x,b->y,b->z},{b->x+4,b->y,b->z}};return true;}};
namespace WorldTimer{uint32 getMSTime(){return 1000;}uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}}
struct Log{template<class... Args>void outError(Args...) {}}sLog;
'''
integration = '\nnamespace dpsfsm=ai::dpsfsm;\nvoid PlayerbotAI::Update(){PlayerbotAI* ai=this;\n' + dispatch + '\n++ordinary;bot->casting=true;}\n'
test = r'''
int checks=0,failures=0;
void check(char const* name,bool ok){++checks;if(!ok){++failures;std::cout<<"FAIL "<<name<<'\n';}}
struct Scene {
 Player bot,tank;Unit enemy;PlayerbotAI ai{&bot};Group group;
 Scene(){env::terrain=env::navigable=env::los=true;env::mechanic=env::seat=false;
  env::pursuer=nullptr;env::receivingTank=nullptr;env::emergency=0;
  enemy.x=-5;enemy.victim=&tank;env::hostiles={&enemy};env::engaged={&enemy};}
 bool tick(){bot.motion.ownership.BeginUpdate();return ai::meleeescape::Tick(&ai,ai.meleeEscapeMovement);}
 void update(){bot.motion.ownership.BeginUpdate();ai.Update();}
};
int main(){
 for(bool pursued:{false,true}){
  Scene s;if(pursued){s.enemy.victim=&s.bot;s.bot.attackers={&s.enemy};env::pursuer=&s.enemy;}
  s.bot.casting=true;s.bot.motion.launch=false;
  for(int i=0;i<120;++i)s.update();
  std::cout<<"pursued="<<pursued<<" rejected_updates=120 normal_heal_starts="<<s.ai.ordinary<<" interruptions="<<s.bot.interruptions<<'\n';
  check("120 rejected launches never restart normal healing",s.ai.ordinary==0&&s.bot.interruptions==1&&!s.bot.casting);
  check("failed launch keeps escape cast gate and emergency support",env::emergency==120&&s.ai.resets==120&&s.bot.motion.attempts==120);
  check("failed launch reserves escape priority while position remains unsafe",s.bot.spline.finalized&&!s.bot.motion.ownership.MaySubmit(MovementOwner::Ordinary));
  s.bot.motion.launch=true;s.update();
  check("repaired launch continues escape without opening normal rotation",!s.bot.spline.finalized&&s.ai.ordinary==0);
  s.enemy.x=-20;s.update();
  check("safe clearance restores normal healing immediately",s.ai.ordinary==1&&s.bot.casting);
 }
 {Scene s;s.bot.casting=true;env::navigable=false;
  for(int i=0;i<25;++i)s.update();
  check("planner failure also keeps escape decision stable",s.ai.ordinary==0&&s.bot.interruptions==1&&s.bot.motion.attempts==0);
  env::navigable=true;s.update();check("planning resumes after route becomes available",s.bot.motion.attempts==1&&!s.bot.spline.finalized);}
 {Scene s;s.tick();s.bot.motion.launch=false;s.bot.casting=true;s.update();
  check("revalidation launch failure never falls through to ordinary healing",s.ai.ordinary==0&&!s.bot.casting&&s.bot.motion.attempts==2);}
 {Scene s;s.tick();env::navigable=false;s.update();
  check("invalidated active route stops but retains escape priority",s.bot.motion.stops==1&&s.bot.spline.finalized&&s.ai.ordinary==0);}
 {Scene s;s.enemy.banished=true;s.enemy.victim=nullptr;s.bot.casting=true;s.update();
  check("engaged banished melee still requires healer clearance",s.bot.motion.attempts==1&&s.bot.interruptions==1&&s.ai.ordinary==0);}
 {Scene s;env::pursuer=&s.enemy;env::receivingTank=&s.tank;s.bot.attackers={&s.enemy};s.enemy.victim=&s.bot;
  s.bot.casting=true;check("receiving tank area ends pursuit escape",!s.tick()&&s.bot.casting&&!s.bot.interruptions&&!s.bot.motion.attempts);}
 {Scene s;s.bot.casting=true;s.ai.movable=false;s.update();
  check("native immobility retains spell decisions",s.ai.ordinary==1&&s.bot.casting&&!s.bot.interruptions);}
 for(bool seat:{false,true}){Scene s;s.bot.casting=true;if(seat)env::seat=true;else env::mechanic=true;
  check("assigned encounter position retains its movement authority",!s.tick()&&s.bot.casting&&!s.bot.interruptions);}
 {Scene s;s.bot.motion.ownership.Commit(MovementOwner::Escape);s.bot.casting=true;
  check("floor escape retains higher movement priority",!s.tick()&&s.bot.casting&&!s.bot.interruptions);}
 {Scene s;s.bot.map=s.enemy.map=1;s.bot.casting=true;s.update();
  check("escape cast gate is independent of map",s.ai.ordinary==0&&s.bot.interruptions==1);}
 {Scene s;env::engaged.clear();s.bot.casting=true;
  check("idle pack never takes over healing",!s.tick()&&s.bot.casting&&!s.bot.interruptions);}
 {Scene s;s.enemy.alive=false;s.bot.casting=true;
  check("dead threat releases healing",!s.tick()&&s.bot.casting);}
 {Scene s;s.bot.tank=true;s.bot.casting=true;check("tank rotation is unaffected",!s.tick()&&s.bot.casting);}
 std::cout<<"checks="<<checks<<" failures="<<failures<<'\n';return failures?1:0;
}
'''
cpp = out / 'fixture.cpp'
cpp.write_text('#include "'+str(module/'playerbot/MovementPlanningTick.h')+'"\n'+stub + '\n' + production + integration + test)
binary = out / 'fixture'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers',
                '-Wno-misleading-indentation', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)], check=True, timeout=60)
run = subprocess.run([str(binary)], text=True, capture_output=True, timeout=30)
(out / 'result.log').write_text(run.stdout + run.stderr)
(out / 'manifest.json').write_text(json.dumps({
    'source': str(header), 'source_sha256': hashlib.sha256(header.read_bytes()).hexdigest(),
    'exit_code': run.returncode,
    'scope': 'Complete production MeleeTargetEscape.h, core MovementOwnership and actual FSM escape return branch.',
    'limits': 'Explicit world, roles, pursuit boundary/planner, navigation and spline-launch doubles; no live game or actual pathfinding.'
}, indent=2))
print(run.stdout, end='')
run.check_returncode()
