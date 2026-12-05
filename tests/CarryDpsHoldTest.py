#!/usr/bin/env python3
"""Exercise the production carry hold with explicit group/world/MD doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir', type=Path)
a = p.parse_args()
root = Path(__file__).resolve().parents[1]
out = a.output_dir or Path(tempfile.mkdtemp(prefix='carry-dps-hold-'))
out.mkdir(parents=True, exist_ok=True)
source = (root/'playerbot/PullbackSafety.cpp').read_text(encoding='utf-8-sig')
code = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include "playerbot/BossPullGeometry.h"
using uint32=unsigned;using int32=std::int32_t;
enum {CLASS_HUNTER=3};enum class MovementOwner {Opening};
struct Player;struct Group;struct Map;
struct Unit {
    float x=0,y=0,z=0;
    float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
    bool alive=true,combat=true;Map* map=nullptr;Player* player=nullptr;
    bool IsPlayer(){return player;}bool IsAlive(){return alive;}bool IsInCombat(){return combat;}
    bool IsInMap(Unit* u){return map==u->map;}
};
struct GroupReference {Player* p=nullptr;GroupReference* link=nullptr;
    Player* getSource(){return p;}GroupReference* next(){return link;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Map {std::map<unsigned,Unit*> units;Unit* GetUnit(unsigned guid){return units[guid];}};
struct Motion {unsigned held=0;void HoldBotPosition(MovementOwner){++held;}};
struct Refs {Unit* receiver=nullptr;Unit* GetThreatRedirectionTarget(){return receiver;}};
struct Player:Unit {
    bool tank=false,heal=false,world=true,teleport=false,md=false;unsigned klass=0,mapid=565,instance=6;
    Group* group=nullptr;Motion motion;Refs refs;
    Player(){player=this;}bool IsInWorld(){return world;}bool IsBeingTeleported(){return teleport;}
    void* GetPlayerbotAI(){return this;}Group* GetGroup(){return group;}Map* GetMap(){return map;}
    unsigned GetMapId(){return mapid;}unsigned GetInstanceId(){return instance;}
    Motion* GetMotionMaster(){return &motion;}unsigned getClass(){return klass;}
    bool HasAura(unsigned id){return id==34477&&md;}Refs& getHostileRefManager(){return refs;}
};
struct PlayerbotAI {Player* bot;Player* GetBot(){return bot;}
    static bool IsTank(Player* p){return p->tank;}static bool IsHeal(Player* p){return p->heal;}};
struct WorldTimer {static unsigned now;static unsigned getMSTime(){return now;}};unsigned WorldTimer::now=100;
namespace ai::combatmovement {
struct State {unsigned bossCarryUntil=0,bossCarryTarget=1,manualPullbackUntil=0;
    ai::spread::Point bossCarryCenter;
    bool manualPullbackSet=false;unsigned manualPullbackMap=565,manualPullbackInstance=6;};
std::map<Player*,State> states;State& StateOf(Player* p){return states[p];}
}
namespace ai::dpsfsm {unsigned suspended=0;void SuspendOffense(Player*){++suspended;}}
namespace ai::pullback {
bool HoldDps(Player*,Unit* =nullptr);

@HOLD@
@POSITION@
}
unsigned checks=0;void check(bool ok,char const* why){++checks;if(!ok)throw std::runtime_error(why);}
int main(){try {
    Player tank,dps,heal,hunter;Unit boss,pet;Map map;Group group,other;
    GroupReference ref{&tank};group.first=&ref;
    for(auto* p:{&tank,&dps,&heal,&hunter}){p->map=&map;p->group=&group;}
    boss.map=&map;map.units[1]=&boss;tank.tank=true;heal.heal=true;hunter.klass=CLASS_HUNTER;
    auto& s=ai::combatmovement::StateOf(&tank);s.bossCarryUntil=2000;s.bossCarryCenter={10,0,0};
    using ai::pullback::HoldDps;
    check(HoldDps(&dps),"active boss carry stops ordinary DPS");
    check(!HoldDps(&tank)&&!HoldDps(&heal),"tank and healing continue");
    check(HoldDps(&hunter),"hunter waits before misdirection");
    hunter.md=true;hunter.refs.receiver=&tank;
    check(!HoldDps(&hunter)&&!HoldDps(&hunter,&hunter),"tank misdirection is exempt for the hunter");
    check(HoldDps(&hunter,&pet),"pet damage is not redirected by hunter misdirection");
    hunter.refs.receiver=&dps;check(HoldDps(&hunter),"non-tank redirection has no exemption");
    hunter.refs.receiver=&tank;tank.alive=false;check(!HoldDps(&hunter),"dead carry owner releases phase");tank.alive=true;
    hunter.refs.receiver=&heal;check(HoldDps(&hunter),"healer redirection cannot bypass carry hold");
    hunter.refs.receiver=&tank;hunter.md=false;check(HoldDps(&hunter),"expired misdirection resumes hold");
    PlayerbotAI ai{&dps};ai::pullback::HoldDpsPosition(&ai);
    check(ai::dpsfsm::suspended==1&&dps.motion.held==1,"active phase suspends existing offense and positioning");
    boss.x=5.0f;check(!HoldDps(&dps),"five-yard boundary releases DPS during an active carry");
    boss.x=5.01f;check(!HoldDps(&dps),"DPS continues while tank completes two-yard positioning");
    boss.x=4.99f;check(HoldDps(&dps),"outside five yards still holds DPS");
    boss.x=10;boss.z=5.01f;check(HoldDps(&dps),"vertical displacement uses the same three-dimensional radius");
    boss.z=0;boss.x=0;
    s.bossCarryUntil=0;check(!HoldDps(&dps),"completed boss arrival releases hold");
    s.manualPullbackSet=true;s.manualPullbackUntil=2000;
    check(HoldDps(&dps),"manual return holds through a stationary threat pause");
    s.manualPullbackInstance=7;check(!HoldDps(&dps),"stale instance cannot hold DPS");s.manualPullbackInstance=6;
    WorldTimer::now=2000;check(!HoldDps(&dps),"expired return releases hold");
    WorldTimer::now=100;s.manualPullbackUntil=0;s.bossCarryUntil=99;check(!HoldDps(&dps),"stale boss driver lease releases hold");
    s.bossCarryUntil=2000;boss.alive=false;check(!HoldDps(&dps),"dead boss releases hold");boss.alive=true;
    tank.combat=false;check(!HoldDps(&dps),"out-of-combat owner releases hold");tank.combat=true;
    dps.group=&other;check(!HoldDps(&dps),"unrelated group remains unaffected");dps.group=&group;
    check(!HoldDps(nullptr),"absent controller remains unaffected");
    std::cout<<checks<<" carry hold checks passed\n";return 0;
}catch(std::exception const& e){std::cerr<<e.what()<<'\n';return 1;}}
'''
code = code.replace('@HOLD@', extract(source, 'bool HoldDps('))
code = code.replace('@POSITION@', extract(source, 'void HoldDpsPosition('))
admission = (root/'playerbot/TargetCastAdmission.h').read_text(encoding='utf-8-sig')
assert 'if (bot && pullback::HoldDps(bot, caster)) return false;' in extract(admission, 'inline bool AllowsAttack(')
assert 'if (!bot->IsFriend(target) && pullback::HoldDps(bot, caster)) return false;' in extract(admission, 'inline bool Allows(')
cases = {'production': code,
    'negative_no_md': code.replace('if ((!caster || caster == bot)', 'if (false && (!caster || caster == bot)'),
    'negative_spline_only': code.replace('if (state.bossCarryUntil &&', 'if (false && state.bossCarryUntil &&'),
    'negative_active_carry_always_holds': code.replace('&& ai::spread::BossDamagePending(\n                        {boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ()}, state.bossCarryCenter)', '')}
for name, text in cases.items():
    cpp = out/(name+'.cpp');binary = out/name
    cpp.write_text(text, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-fno-pie', '-no-pie', '-I'+str(root), str(cpp), '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    (out/(name+'.log')).write_text(result.stdout+result.stderr, encoding='utf-8')
    assert (result.returncode == 0) == (name == 'production'), (name, result.stdout, result.stderr)
    print(name, result.stdout.strip() or result.stderr.strip())
