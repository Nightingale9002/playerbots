#!/usr/bin/env python3
"""Execute complete production movement/group-wait gates with explicit unit-state stubs."""
import argparse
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='manual-opening-move-'))
    out.mkdir(parents=True, exist_ok=True)
    source = (module / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    fixture = r'''
#include <cmath>
#include <ctime>
#include <iostream>
#include <string>
using uint32=unsigned;
enum {SPELL_AURA_SPIRIT_OF_REDEMPTION,PLAYER_FLAGS,PLAYER_FLAGS_GHOST,UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL,
      UNIT_FIELD_FLAGS,UNIT_FLAG_CLIENT_CONTROL_LOST};
enum MovementGeneratorType {IDLE_MOTION_TYPE,TAXI_MOTION_TYPE,FALL_MOTION_TYPE};
struct MotionMaster{MovementGeneratorType type=IDLE_MOTION_TYPE;MovementGeneratorType GetCurrentMovementGeneratorType(){return type;}bool IsBotKnockback()const{return false;}};
struct Player;struct PlayerbotAI;struct PullStrategy;
struct GroupReference{Player*member=nullptr;GroupReference*n=nullptr;Player*getSource(){return member;}GroupReference*next(){return n;}};
struct Group{GroupReference*first=nullptr;int GetMembersCount(){return 3;}GroupReference*GetFirstMember(){return first;}}group;
struct Player {
    bool tank=true,combat=false,bg=false,frozen=false,roots=false,feared=false,charmed=false,stunned=false,spirit=false,poly=false,
         taxi=false,dead=false,ghost=false,teleport=false,lost=false,clientLost=false,falling=false,jumping=false;
    float x=0;Group*g=&group;MotionMaster motion;
    bool InBattleGround(){return bg;}Group*GetGroup(){return g;}uint32 GetMapId(){return 1;}uint32 GetInstanceId(){return 1;}
    bool IsBeingTeleported(){return teleport;}bool IsStopped(){return true;}bool IsStunned(){return stunned;}
    bool HasAuraType(int){return spirit;}bool IsPolymorphed(){return poly;}bool IsTaxiFlying(){return taxi;}
    bool HasFlag(int field,int){return field==PLAYER_FLAGS?ghost:clientLost;}bool hasUnitState(int){return lost;}
    bool IsFalling(){return falling;}bool IsJumping(){return jumping;}MotionMaster*GetMotionMaster(){return &motion;}
};
struct Config{bool tankWaitForGroupEnabled=true;float tankWaitForGroupDistance=25;int tankWaitForGroupTimeout=20;}sPlayerbotAIConfig;
struct Facade {
    bool IsAlive(Player*p){return !p->dead;}float GetDistance2d(Player*a,Player*b){return std::fabs(a->x-b->x);}
    bool IsFrozen(Player*p){return p->frozen;}bool IsInRoots(Player*p){return p->roots;}bool IsFeared(Player*p){return p->feared;}
    bool IsCharmed(Player*p){return p->charmed;}bool UnitIsDead(Player*p){return p->dead;}bool IsInCombat(Player*p){return p->combat;}
}sServerFacade;
namespace ai::encounterlock{bool locked=false;bool Active(Player*){return locked;}}
namespace dpsfsm{bool PartyInCombat(Player*,bool){return false;}}
enum class PlayerbotSecurityLevel{PLAYERBOT_SECURITY_ALLOW_ALL};
#define BOT_TEXT(S) std::string(S)
struct PlayerbotAI {
    Player*bot=nullptr,*master=nullptr;PullStrategy*command=nullptr;time_t tankWaitForGroupStart=0,tankWaitForGroupResumeAt=0;
    bool vehicle=false,driver=false,jumping=false;
    bool IsInVehicle(bool onlyDriver=false){return onlyDriver?driver:vehicle;}bool IsJumping(){return jumping;}
    bool IsTank(Player*p){return p->tank;}Player*GetMaster(){return master;}Player*GetGroupMaster(){return master;}
    void TellPlayerNoFacing(Player*,std::string const&,PlayerbotSecurityLevel,bool){}
    bool ShouldTankWaitForGroup();bool CanMove();
};
struct PullStrategy {
    enum class Mode{Automatic,Ranged,Push};Mode mode=Mode::Push;bool pending=true,manual=true;
    static PullStrategy*Get(PlayerbotAI*a){return a->command;}
    bool HasPendingPlayerOpening(){return pending&&manual&&mode!=Mode::Automatic;}
};
// INSERT_WAIT
// INSERT_MOVE
int main(){
    int checks=0,failures=0;auto check=[&](bool v,char const*l){++checks;if(!v){++failures;std::cout<<"FAIL "<<l<<'\n';}};
    Player bot,master,lagging;lagging.x=100;GroupReference a{&bot},b{&master},c{&lagging};a.n=&b;b.n=&c;group.first=&a;
    PlayerbotAI ai;ai.bot=&bot;ai.master=&master;PullStrategy command;ai.command=&command;
    for(auto mode:{PullStrategy::Mode::Push,PullStrategy::Mode::Ranged}){
        command.mode=mode;ai.tankWaitForGroupStart=10;ai.tankWaitForGroupResumeAt=20;
        check(!ai.ShouldTankWaitForGroup()&&!ai.tankWaitForGroupStart&&!ai.tankWaitForGroupResumeAt,"manual opening clears prior group wait and does not wait for lagging member");
        check(ai.CanMove(),"manual opening moves immediately despite lagging member");
        bot.roots=true;check(!ai.CanMove(),"manual opening cannot bypass native roots");bot.roots=false;
        bot.stunned=true;check(!ai.CanMove(),"manual opening cannot bypass native stun");bot.stunned=false;
        ai::encounterlock::locked=true;check(!ai.CanMove(),"manual opening cannot bypass encounter movement lock");ai::encounterlock::locked=false;
        bot.lost=true;check(!ai.CanMove(),"manual opening cannot bypass lost native control");bot.lost=false;
        bot.frozen=true;check(!ai.CanMove(),"manual opening cannot bypass frozen state");bot.frozen=false;
        bot.falling=true;check(!ai.CanMove(),"manual opening cannot bypass native falling state");bot.falling=false;
    }
    command.mode=PullStrategy::Mode::Automatic;ai.tankWaitForGroupStart=ai.tankWaitForGroupResumeAt=0;
    check(ai.ShouldTankWaitForGroup(),"automatic route still waits for lagging member");
    check(!ai.CanMove(),"automatic movement still respects group wait");
    command.mode=PullStrategy::Mode::Push;command.pending=false;ai.tankWaitForGroupStart=ai.tankWaitForGroupResumeAt=0;
    check(ai.ShouldTankWaitForGroup(),"finished manual opening has no group wait exemption");
    command.pending=true;command.manual=false;ai.tankWaitForGroupStart=ai.tankWaitForGroupResumeAt=0;
    check(ai.ShouldTankWaitForGroup(),"unauthorized opening has no group wait exemption");
    std::cout<<"checks="<<checks<<" failures="<<failures<<"; complete production ShouldTankWaitForGroup and CanMove, unit-state stubs\n";
    return failures?1:0;
}
'''
    fixture = fixture.replace('// INSERT_WAIT', extract(source, 'bool PlayerbotAI::ShouldTankWaitForGroup()'))
    fixture = fixture.replace('// INSERT_MOVE', extract(source, 'bool PlayerbotAI::CanMove()'))
    mutations = [
        ('wait_bypass_removed', 'if (command->HasPendingPlayerOpening())', 'if (false && command->HasPendingPlayerOpening())',
         'manual opening clears prior group wait and does not wait for lagging member'),
        ('native_roots_ignored', 'if (sServerFacade.IsInRoots(bot))', 'if (false && sServerFacade.IsInRoots(bot))',
         'manual opening cannot bypass native roots')]
    variants = [('fixed', fixture, None)]
    for name, before, after, expected in mutations:
        assert fixture.count(before) == 1
        variants.append((name, fixture.replace(before, after, 1), expected))
    for name, code, expected in variants:
        cpp = out / (name + '.cpp')
        cpp.write_text(code, encoding='utf-8')
        binary = out / name
        build = subprocess.run(['g++', '-std=c++17', '-DMANGOSBOT_ONE', '-DCMANGOS', '-Wall', '-Wextra', '-Werror',
                                '-Wno-missing-field-initializers', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                                str(cpp), '-o', str(binary)], capture_output=True, text=True, timeout=60)
        (out / (name + '.compile.log')).write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr)
            return build.returncode
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
        (out / (name + '.results.txt')).write_text(ran.stdout + ran.stderr, encoding='utf-8')
        passed = ran.returncode != 0 and ('FAIL ' + expected in ran.stdout) if expected else ran.returncode == 0
        print(name + ': ' + ('PASS' if passed else 'FAIL') + '\n' + ran.stdout, end='')
        if not passed:
            return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
