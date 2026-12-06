#!/usr/bin/env python3
"""Production Nightbane front escape + shared planner/ownership; world APIs are doubles."""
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
helper = extract(source, 'bool EvadeFront(')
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
code = code.replace('return h.dodge&&std::hypot(x-h.x,y-h.y)<=h.radius;', '''
 if(h.kind==HazardKind::FrontCone)return h.dodge&&x>h.x&&std::hypot(x-h.x,y-h.y)<=h.radius;
 return h.dodge&&std::hypot(x-h.x,y-h.y)<=h.radius;''')
code = code.replace('@HEADER@', header).replace('@ROUTING@', routing).replace('@UNSTUCK@', unstuck).replace('@POINT@', 'inline bool MoveToPoint('+point)
code = '#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+code
code += r'''
namespace hazard {
bool frontAvailable=true;
bool FrontConeHazard(Player*,Player*,Hazard& out) {
 if(!frontAvailable)return false;
 out={0,0,0,8};out.kind=HazardKind::FrontCone;out.source={17225};return true;
}
}
namespace ai::nightbane {
enum class Phase{Intro,Ground,Takeoff,Air,Landing};
struct Fight{Player* boss;Player* main;Player* adds;Phase phase=Phase::Ground;};
'''+helper+r'''
}
int main(){
 using namespace ai;using namespace ai::botmove;
 Player bot,boss,tank,adds;bot.at={4,0,0};nightbane::Fight fight{&boss,&tank,&adds};
 bot.motion.owned=MovementOwner::Mechanic;bot.motion.priority.Commit(MovementOwner::Mechanic);
 Check(!bot.motion.priority.MaySubmit(MovementOwner::Combat),"ordinary combat is blocked by encounter ownership");
 Check(bot.motion.priority.MaySubmit(MovementOwner::Escape),"urgent escape can take encounter movement");
 bool moving=false;
 {
  movementplanning::Frame notDue(false);
  Check(nightbane::EvadeFront(&bot,fight,moving)&&moving,"front escapes even between ordinary planning frames");
  Check(!movementplanning::Frame::Allowed(),"urgent scope restores the outer planning frame");
 }
 Check(bot.motion.owned==MovementOwner::Escape,"shared execution acquired escape ownership");
 Check(bot.map.paths>0&&bot.map.paths<=4,"front search bounds native queries");
 Check(OutsideHazards(&bot,combatmovement::cache.escapeHazards.hazards,bot.spline.path.back()),"issued endpoint clears the real supplied hazards");
 Check(combatmovement::cache.escapeHazards.hazards.size()==1,"missing boss front is supplied once");
 auto reset=[&](){bot.at={4,0,0};bot.spline.finalized=true;bot.motion.owned=MovementOwner::Mechanic;
  bot.motion.priority.Reset();bot.motion.priority.Commit(MovementOwner::Mechanic);bot.motion.allowed=true;
  bot.ai.movable=true;bot.map.paths=0;bot.map.route=true;combatmovement::cache={};obstacles.clear();moving=false;};
 reset();obstacles={{0,0,0,8}};obstacles[0].kind=hazard::HazardKind::FrontCone;obstacles[0].source={17225};
 obstacles.push_back({4,0,0,1});
 Check(nightbane::EvadeFront(&bot,fight,moving)&&moving,"front and overlapping floor use the shared escape together");
 Check(combatmovement::cache.escapeHazards.hazards.size()==2,"existing front is not duplicated and floor is retained");
 Check(HazardRouteSafe(&bot,obstacles,bot.spline.path),"escape obeys continuous floor route admission");
 reset();bot.map.route=false;
 Check(nightbane::EvadeFront(&bot,fight,moving)&&!moving,"no executable exit stays handled without reporting movement");
 Check(bot.map.paths==4,"failed search remains bounded");
 reset();bot.motion.allowed=false;
 Check(nightbane::EvadeFront(&bot,fight,moving)&&!moving,"native control restriction is preserved");
 Check(bot.map.paths==0,"native control denial never starts navigation");
 reset();bot.ai.movable=false;
 Check(nightbane::EvadeFront(&bot,fight,moving)&&!moving&&bot.map.paths==0,"AI immobility is preserved");
 reset();bot.at={-4,0,0};
 Check(!nightbane::EvadeFront(&bot,fight,moving)&&bot.map.paths==0,"safe player resumes normal slot handling");
 reset();bot.at={20,0,0};
 Check(!nightbane::EvadeFront(&bot,fight,moving)&&bot.map.paths==0,"outside melee front reach stays ordinary");
 reset();hazard::frontAvailable=false;obstacles={{4,0,0,1}};
 Check(nightbane::EvadeFront(&bot,fight,moving)&&moving,"floor-only danger uses the same shared escape before ordinary slots");
 Check(OutsideHazards(&bot,obstacles,bot.spline.path.back()),"floor-only escape reaches a safe endpoint");
 reset();hazard::frontAvailable=false;
 Check(!nightbane::EvadeFront(&bot,fight,moving),"no applicable front does not claim movement");hazard::frontAvailable=true;
 for(auto phase:{nightbane::Phase::Intro,nightbane::Phase::Takeoff,nightbane::Phase::Air,nightbane::Phase::Landing}) {
  fight.phase=phase;Check(!nightbane::EvadeFront(&bot,fight,moving),"flight/preparation phases remain unchanged");
 }
 fight.phase=nightbane::Phase::Ground;boss.combat=false;
 Check(!nightbane::EvadeFront(&bot,fight,moving),"prepull does not evade the resting boss");boss.combat=true;
 Check(!nightbane::EvadeFront(&tank,fight,moving),"boss tank keeps terrain-directed positioning");
 Check(!nightbane::EvadeFront(&adds,fight,moving),"add tank retains its existing tank policy");
 std::printf("PASS %u production Nightbane front/planner/ownership checks; native world APIs are doubles\n",checks);
}
'''
# This regression specifically exercises the call before any no-slot return or
# lower-priority Mechanic reservation; it must remain wired into the live tick.
tick = extract(source, 'bool Tick(PlayerbotAI* ai,bool& moving)')
assert tick.index('EvadeFront(bot,f,moving)') < tick.index('ReserveBotMovement(MovementOwner::Mechanic)') < tick.index('!MakeSlot(')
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
