#!/usr/bin/env python3
"""Nightbane keeps floor escape without reacting to the live boss head; world APIs are doubles."""
from pathlib import Path
import argparse, hashlib, json, subprocess, tempfile
from TankPullOrdersTest import extract
from BotHazardPathTest import production

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='nightbane-front-'))
out.mkdir(parents=True, exist_ok=True)
source = (root/'playerbot/encounters/nightbane/nightbane.cpp').read_text()
helper = extract(source, 'bool EvadeHazards(')
header, routing, point = production(root)
unstuck, point = point.split('\ninline bool MoveToPoint(', 1)
code = (root/'tests/BotHazardPathTest.in.cpp').read_text().split('int main(){', 1)[0]
start = code.index('enum class MovementOwner ')
end = code.index('struct MotionMaster ', start)
code = code[:start] + '#include "'+str(root.parents[1]/'game/MotionGenerators/MovementOwnership.h')+'"\n' + code[end:]
code = code.replace('bool allowed=true;\n struct MovementScope', 'bool allowed=true;MovementOwnership priority;\n struct MovementScope')
code = code.replace('return allowed;}bool OwnsBotMovement', 'return allowed&&priority.MaySubmit(requested);}bool OwnsBotMovement')
code = code.replace('if(owned==o)owned=MovementOwner::Ordinary;', 'if(owned==o)owned=MovementOwner::Ordinary;priority.Release(o);')
code = code.replace('bot->motion.owned=bot->motion.requested;', 'bot->motion.owned=bot->motion.requested;bot->motion.priority.Commit(bot->motion.requested);')
code = code.replace('bool real=false;', 'bool combat=true;bool IsInCombat()const{return combat;}bool real=false;')
code = code.replace('struct Player : Unit {', 'struct Player : Unit {unsigned GetGUIDLow(){return 1;}', 1)
code = code.replace('namespace partypos {', 'namespace ai { namespace botmove { extern std::vector<hazard::Hazard> obstacles; } }\nnamespace hazard { inline std::vector<Hazard> CurrentHazards(Player*){return ai::botmove::obstacles;} }\nnamespace partypos {', 1)
code = code.replace('bool SafeFromHazards(Player*,float,float){return true;}',
    'bool SafeFromHazards(Player* bot,float x,float y){for(auto const& h:ai::botmove::obstacles)if(hazard::HazardBlocks(bot,h,x,y,bot->at.z))return false;return true;}')
code = code.replace('unsigned expiresAt=0;', 'unsigned expiresAt=0;unsigned dodgeRoles=0;')
code = code.replace('return h.dodge&&std::hypot(x-h.x,y-h.y)<=h.radius;', '''
 if(h.kind==HazardKind::FrontCone)return h.dodge&&x>h.x&&std::hypot(x-h.x,y-h.y)<=h.radius;
 return h.dodge&&std::hypot(x-h.x,y-h.y)<=h.radius;''')
code = code.replace('@HEADER@', header).replace('@ROUTING@', routing).replace('@UNSTUCK@', unstuck).replace('@POINT@', 'inline bool MoveToPoint('+point)
code = '#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+code
public_front = extract((root/'playerbot/strategy/values/HazardsValue.cpp').read_text(), 'bool FrontConeHazard(')
code += r'''
namespace frontpolicy {
enum {DODGE_MELEE=1,DODGE_RANGED=2,DODGE_HEALER=4};
struct Unit {
 unsigned map=532,entry=17225;bool tank=false,alive=true,combat=true,attack=true,melee=true;Unit* victim=nullptr;
 bool IsInMap(Unit* u){return map==u->map;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}
 bool CanAttackSpell(Unit* u){return u->attack;}Unit* GetVictim(){return victim;}
 unsigned GetMapId(){return map;}unsigned GetEntry(){return entry;}ObjectGuid GetObjectGuid(){return {entry};}
 float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
 float GetCombinedCombatReach(Unit*,bool){return 10;}
};
using Player=Unit;using hazard::Hazard;using hazard::HazardKind;
struct PlayerbotAI {static bool IsTank(Player* p){return p->tank;}};
namespace vexallus {constexpr unsigned MapId=585,PureEnergy=24745;}
namespace nightbane {bool active=true;bool Active(Player*){return active;}}
namespace ai {struct PossibleAttackTargetsValue {static bool IsMeleeAttacker(Unit* u,bool){return u->melee;}};}
'''+public_front+r'''
void CheckPolicy(){
 Player bot;Unit boss;Hazard h;
 for(unsigned role=0;role<3;++role)
  Check(!FrontConeHazard(&bot,&boss,h),"every non-tank role ignores Nightbane's live head under its strategy");
 boss.entry=123;Check(FrontConeHazard(&bot,&boss,h),"other enemies retain public frontal avoidance");
 boss.entry=17225;nightbane::active=false;
 Check(FrontConeHazard(&bot,&boss,h),"Nightbane without an active strategy retains public defaults");
 nightbane::active=true;bot.tank=true;
 Check(!FrontConeHazard(&bot,&boss,h),"tanks retain their public policy");
}
}
namespace WorldTimer { inline unsigned getMSTime(){return 1;} }
struct TestLog { void outError(char const*,...){}};
TestLog sLog;
namespace ai::nightbane {
enum class Phase{Intro,Ground,Takeoff,Air,Landing};
struct Fight{Player* boss;Player* main;Player* adds;Phase phase=Phase::Ground;};
'''+helper+r'''
}
int main(){
 using namespace ai;using namespace ai::botmove;
 frontpolicy::CheckPolicy();
 Player bot,boss,tank,adds;bot.at={4,0,0};nightbane::Fight fight{&boss,&tank,&adds};
 bot.motion.owned=MovementOwner::Mechanic;bot.motion.priority.Commit(MovementOwner::Mechanic);
 Check(!bot.motion.priority.MaySubmit(MovementOwner::Combat),"ordinary combat is blocked by encounter ownership");
 Check(bot.motion.priority.MaySubmit(MovementOwner::Escape),"urgent escape can take encounter movement");
 bool moving=false;
 Check(!nightbane::EvadeHazards(&bot,fight,moving)&&bot.map.paths==0,"live boss head alone does not trigger movement");
 obstacles={{4,0,0,1}};
 {
  movementplanning::Frame notDue(false);
  Check(nightbane::EvadeHazards(&bot,fight,moving)&&moving,"floor escapes even between ordinary planning frames");
  Check(!movementplanning::Frame::Allowed(),"urgent scope restores the outer planning frame");
 }
 Check(bot.motion.owned==MovementOwner::Escape,"shared execution acquired escape ownership");
 Check(bot.map.paths>0&&bot.map.paths<=4,"floor search bounds native queries");
 Check(OutsideHazards(&bot,combatmovement::cache.escapeHazards.hazards,bot.spline.path.back()),"issued endpoint clears the real supplied hazards");
 Check(combatmovement::cache.escapeHazards.hazards.size()==1,"only supplied floor danger is retained");
 auto reset=[&](){bot.at={4,0,0};bot.spline.finalized=true;bot.motion.owned=MovementOwner::Mechanic;
  bot.motion.priority.Reset();bot.motion.priority.Commit(MovementOwner::Mechanic);bot.motion.allowed=true;
  bot.ai.movable=true;bot.map.paths=0;bot.map.route=true;combatmovement::cache={};obstacles.clear();moving=false;};
 reset();obstacles={{4,0,0,1}};
 Check(nightbane::EvadeHazards(&bot,fight,moving)&&moving,"floor danger uses shared escape");
 Check(HazardRouteSafe(&bot,obstacles,bot.spline.path),"escape obeys continuous floor route admission");
 reset();obstacles={{4,0,0,1}};bot.map.route=false;
 Check(nightbane::EvadeHazards(&bot,fight,moving)&&!moving,"no executable exit stays handled without reporting movement");
 Check(bot.map.paths==4,"failed search remains bounded");
 reset();obstacles={{4,0,0,1}};bot.motion.allowed=false;
 Check(nightbane::EvadeHazards(&bot,fight,moving)&&!moving,"native control restriction is preserved");
 Check(bot.map.paths==0,"native control denial never starts navigation");
 reset();obstacles={{4,0,0,1}};bot.ai.movable=false;
 Check(nightbane::EvadeHazards(&bot,fight,moving)&&!moving&&bot.map.paths==0,"AI immobility is preserved");
 reset();bot.at={-4,0,0};
 Check(!nightbane::EvadeHazards(&bot,fight,moving)&&bot.map.paths==0,"safe player resumes normal slot handling");
 reset();bot.at={20,0,0};
 Check(!nightbane::EvadeHazards(&bot,fight,moving)&&bot.map.paths==0,"safe ranged player stays ordinary");
 reset();obstacles={{4,0,0,1}};
 Check(nightbane::EvadeHazards(&bot,fight,moving)&&moving,"floor-only danger uses the same shared escape before ordinary slots");
 Check(OutsideHazards(&bot,obstacles,bot.spline.path.back()),"floor-only escape reaches a safe endpoint");
 reset();
 Check(!nightbane::EvadeHazards(&bot,fight,moving),"no applicable danger does not claim movement");
 for(auto phase:{nightbane::Phase::Intro,nightbane::Phase::Takeoff,nightbane::Phase::Air,nightbane::Phase::Landing}) {
  fight.phase=phase;Check(!nightbane::EvadeHazards(&bot,fight,moving),"flight/preparation phases remain unchanged");
 }
 fight.phase=nightbane::Phase::Ground;boss.combat=false;
 Check(!nightbane::EvadeHazards(&bot,fight,moving),"prepull does not evade the resting boss");boss.combat=true;
 obstacles={{4,0,0,1}};tank.at=bot.at;
 Check(!nightbane::EvadeHazards(&tank,fight,moving),"boss tank keeps terrain-directed positioning");
 obstacles.clear();
 Check(!nightbane::EvadeHazards(&adds,fight,moving),"safe add tank holds position");
 std::printf("PASS %u production Nightbane floor/planner/ownership checks; native world APIs are doubles\n",checks);
}
'''
# This regression specifically exercises the call before any no-slot return or
# lower-priority Mechanic reservation; it must remain wired into the live tick.
tick = extract(source, 'bool Tick(PlayerbotAI* ai,bool& moving)')
assert tick.index('EvadeHazards(bot,f,moving)') < tick.index('ReserveBotMovement(MovementOwner::Mechanic)') < tick.index('!MakeSlot(')
results = {}
for name, body in {
    'production': code,
    'negative_cadence': code.replace('movementplanning::Frame urgent(true);', 'movementplanning::Frame urgent(false);'),
    'negative_priority': code.replace('MovementOwner::Escape: return 100;', 'MovementOwner::Escape: return 65;'),
}.items():
    # Ownership is a real header, so materialize only the negative override.
    if name == 'negative_priority':
        ownership = (root.parents[1]/'game/MotionGenerators/MovementOwnership.h').read_text()
        altered = ownership.replace('MovementOwner::Escape: return 100;', 'MovementOwner::Escape: return 65;')
        assert altered != ownership
        body = code.replace('#include "'+str(root.parents[1]/'game/MotionGenerators/MovementOwnership.h')+'"', altered)
    cpp = out/(name+'.cpp');binary = out/name;cpp.write_text(body)
    build = subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
    assert not build.returncode, build.stderr
    run = subprocess.run([str(binary)],capture_output=True,text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), results[name]
(out/'REGRESSION.json').write_text(json.dumps(dict(scope=__doc__,source_sha256=hashlib.sha256(helper.encode()).hexdigest(),results=results),indent=2))
print(results['production']['output'],end='')
