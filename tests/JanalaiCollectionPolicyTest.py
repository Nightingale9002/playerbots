#!/usr/bin/env python3
"""Exercise real Janalai collection helper and FSM dispel deferral.

World, assigned tanks, live adds and control auras are explicit fixtures. This
does not reproduce GCD scheduling or a live encounter.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

from IllhoofAoeTest import extract


FIXTURE = r'''
#include <cassert>
#include <cstdint>
#include <iostream>
#include <set>
#include <vector>
using uint32=uint32_t;
constexpr uint32 NPC_HATCHLING=23598;
enum {SPELL_AURA_MOD_ROOT=1,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_FEAR,
      SPELL_AURA_MOD_CONFUSE,SPELL_AURA_MOD_SILENCE};
struct Unit {
    uint32 entry=NPC_HATCHLING,map=568;Unit* victim=nullptr;
    float threat=1000,hp=100;bool reachable=true,friendly=true;
    std::set<int> controls;
    uint32 GetEntry(){return entry;}uint32 GetMapId(){return map;}
    Unit* GetVictim(){return victim;}Unit& getThreatManager(){return *this;}
    float getThreat(Unit*){return threat;}
    bool CanReachWithMeleeAttack(Unit*){return reachable;}
    float GetHealthPercent(){return hp;}
    bool HasAuraType(int aura){return controls.count(aura)!=0;}
};
struct Player:Unit {bool active=true,tank=false;};
struct Creature:Unit {};
struct Config {float criticalHealth=20;}sPlayerbotAIConfig;
struct Facade {bool IsFriendlyTo(Player*,Unit* target){return target->friendly;}}sServerFacade;
namespace ai::janalai {
struct Tanks {Player* main=nullptr;Player* adds=nullptr;} tanks;
std::vector<Creature*> adds;
bool ActiveInstance(Player* bot){return bot->active && bot->map==568;}
Tanks AssignTanks(Player*){return tanks;}
std::vector<Creature*> Hatchlings(Player*){return adds;}
// HELPERS
}
namespace janalai=ai::janalai;
// ENGINE_HELPER
'''

DRIVER = r'''
int main(){
    unsigned checks=0;
    auto expect=[&](bool value){++checks;assert(value);};
    Player bot,collector,mainTank,otherTank;Creature enemy;Unit friendly,hostile;
    hostile.friendly=false;
    janalai::tanks={&mainTank,&collector};janalai::adds={&enemy};
    enemy.victim=&collector;
    expect(janalai::CollectingHatchlings(&collector));
    expect(!janalai::CollectingHatchlings(&bot));
    expect(!janalai::CollectingHatchlings(&mainTank));
    collector.active=false;expect(!janalai::CollectingHatchlings(&collector));
    collector.active=true;collector.map=532;expect(!janalai::CollectingHatchlings(&collector));
    collector.map=568;janalai::adds.clear();expect(!janalai::CollectingHatchlings(&collector));
    janalai::adds={&enemy};janalai::tanks={&mainTank,nullptr};
    expect(janalai::CollectingHatchlings(&mainTank));
    expect(!janalai::CollectingHatchlings(&collector));
    janalai::tanks={&mainTank,&collector};

    janalai::tanks={&mainTank,&collector};
    expect(TankCollectionDispelDeferred(&collector,&friendly));
    expect(!TankCollectionDispelDeferred(&collector,nullptr));
    expect(!TankCollectionDispelDeferred(&collector,&hostile)); // Offensive dispel unchanged.
    expect(!TankCollectionDispelDeferred(&otherTank,&friendly));
    expect(!TankCollectionDispelDeferred(&mainTank,&friendly));
    friendly.hp=19;expect(!TankCollectionDispelDeferred(&collector,&friendly));
    friendly.hp=20;expect(!TankCollectionDispelDeferred(&collector,&friendly));
    friendly.hp=21;expect(TankCollectionDispelDeferred(&collector,&friendly));
    for(int aura:{SPELL_AURA_MOD_ROOT,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_FEAR,
                  SPELL_AURA_MOD_CONFUSE,SPELL_AURA_MOD_SILENCE}){
        friendly.controls={aura};
        expect(!TankCollectionDispelDeferred(&collector,&friendly));
    }
    friendly.controls.clear();collector.active=false;
    expect(!TankCollectionDispelDeferred(&collector,&friendly));collector.active=true;
    janalai::adds.clear();expect(!TankCollectionDispelDeferred(&collector,&friendly));
    janalai::adds={&enemy};janalai::tanks={&mainTank,nullptr};
    expect(TankCollectionDispelDeferred(&mainTank,&friendly));
    std::cout<<"{\"checks\":"<<checks<<",\"failed\":0,\"scope\":\"real collection/Engine deferral helpers with explicit world/auras\"}\n";
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    tactics = (module / 'playerbot/JanalaiTactics.h').read_text(encoding='utf-8-sig')
    engine = (module / 'playerbot/strategy/FsmStrategyActions.cpp').read_text(encoding='utf-8-sig')
    shared = extract(engine, 'bool ai::dpsfsm::detail::TickRegisteredActions(')
    if 'TankCollectionDispelDeferred(ai->GetBot(), actionTarget)' not in shared:
        raise AssertionError('The production shared FSM executor no longer uses this deferral helper')
    helpers = '\n'.join(extract(tactics, '    inline bool ' + name + '(')
                        for name in ('CollectingHatchlings',))
    generated = FIXTURE.replace('// HELPERS', helpers).replace(
        '// ENGINE_HELPER', extract(engine, 'static bool TankCollectionDispelDeferred(')) + DRIVER
    with tempfile.TemporaryDirectory(prefix='janalai-collection-policy-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiCollectionPolicyTest.cpp', output / 'JanalaiCollectionPolicyTest'
        cpp.write_text(generated)
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp),
                                '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=60)
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        return subprocess.run([str(binary)], timeout=20).returncode


if __name__ == '__main__':
    raise SystemExit(main())
