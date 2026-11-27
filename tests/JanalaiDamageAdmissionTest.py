#!/usr/bin/env python3
"""Run real Jan'alai collection admission in AOE and seed explosion footprints.

World, native spell effects and threat results are explicit fixtures. This does
not validate real spell damage, movement or a complete encounter.
"""
import argparse
import ast
from pathlib import Path
import subprocess
import tempfile

from IllhoofAoeTest import extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    tactics = (module / 'playerbot/JanalaiTactics.h').read_text(encoding='utf-8-sig')
    # Reuse only the fixture declaration; never execute the other test at import.
    tree = ast.parse((module / 'tests/EmergencyExecutionTest.py').read_text())
    mock = next(ast.literal_eval(node.value) for node in tree.body
                if isinstance(node, ast.Assign) and any(
                    isinstance(target, ast.Name) and target.id == 'mock'
                    for target in node.targets))
    mock = mock.replace('#include <vector>', '#include <vector>\n#include <tuple>')
    mock = mock.replace('struct Unit {', '''struct Unit {
    uint32 entry=23598; float threat=1000;
    float GetPositionX(){return 0;}float GetPositionY(){return 0;}float GetPositionZ(){return 0;}
''')
    mock = mock.replace('uint32 GetEntry(){return 0;}', 'uint32 GetEntry(){return entry;}')
    mock = mock.replace('struct Player : Unit {', '''struct Creature : Unit {};
struct Player : Unit {
    bool tank=false,active=true;
''')
    mock = mock.replace('static bool IsTank(Player*){return false;}',
                        'static bool IsTank(Player* bot){return bot->tank;}')
    mock = mock.replace('namespace janalai {bool DamageTargetCollected(Player*,Unit*){return true;}}', 'namespace janalai {}')
    helper = extract(tactics, '    inline bool DamageTargetCollected(')
    dependencies = r'''
constexpr uint32 NPC_HATCHLING=23598;
namespace ai::janalai {
struct Tanks{Player* main=nullptr;Player* adds=nullptr;} tanks;
bool ActiveInstance(Player* bot){return bot->active && bot->map==568;}
Tanks AssignTanks(Player*){return tanks;}
bool HeldBy(Player* tank,Creature* add){return add->GetVictim()==tank && add->threat>0;}
// HELPER
}
namespace ai::dpsfsm::policy {
bool WithinRadius(float x,float y,float z,float radius){return x*x+y*y+z*z<=radius*radius;}
}
'''.replace('// HELPER', helper)
    seed = extract(source, '    bool WarlockSeedThreatSafe(')
    start = seed.index('        std::vector<Unit*> blast;')
    end = seed.index('        if (std::none_of(blast.begin()', start)
    seed_footprint = '''bool SeedFootprint(PlayerbotAI* ai,Player* bot,Unit* primary,
    SpellEntry const* explosion,float blastRadius) {
    struct {Player* bot;} s{bot};
''' + seed[start:end] + '\nreturn blast.size()>=2;\n}\n'
    driver = r'''
int main(){
    Player bot,collector,mainTank;PlayerbotAI control;control.bot=&bot;PlayerbotAI::active=&control;
    bot.map=collector.map=mainTank.map=568;bot.classId=8;
    janalai::tanks={&mainTank,&collector};
    Creature a,b;a.map=b.map=568;a.victim=b.victim=&collector;
    nearby={&a,&b};
    SpellEntry damage;damage.area=true;damage.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
    damage.EffectRadiusIndex[0]=10;
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0));
    assert(SeedFootprint(&control,&bot,&a,&damage,10));
    b.victim=&mainTank;
    assert(!FsmAreaCanAffect(&bot,&damage,0,0,0));
    assert(!FsmAreaCanAffect(&bot,&damage,0,0,0,false));
    assert(!SeedFootprint(&control,&bot,&a,&damage,10));
    b.victim=&collector;b.threat=0;
    assert(!FsmAreaCanAffect(&bot,&damage,0,0,0));
    assert(!SeedFootprint(&control,&bot,&a,&damage,10));
    b.threat=1000;b.threatHold=true;
    assert(!FsmAreaCanAffect(&bot,&damage,0,0,0));
    assert(!SeedFootprint(&control,&bot,&a,&damage,10));
    b.threatHold=false;b.immune=true;b.victim=&bot;
    // An immune add is outside the actual spell footprint.
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0,true,nullptr,true));
    b.immune=false;bot.tank=true;bot.classId=CLASS_PALADIN;damage.Id=26573;
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0));
    bot.tank=false;bot.classId=8;
    damage.Effect[0]=SPELL_EFFECT_APPLY_AURA; // Pure control still admits loose adds.
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0));
    damage.Effect[0]=SPELL_EFFECT_SCHOOL_DAMAGE;
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0,true,nullptr,true));
    bot.map=a.map=b.map=532;b.victim=&mainTank;
    assert(FsmAreaCanAffect(&bot,&damage,0,0,0));
    assert(SeedFootprint(&control,&bot,&a,&damage,10));
    std::cout<<"{\"checks\":17,\"failed\":0,\"scope\":\"real area function and real seed footprint with explicit world/threat stubs\"}\n";
}
'''
    generated = mock + dependencies + extract(source, '    bool FsmAreaCanAffect(') + seed_footprint + driver
    with tempfile.TemporaryDirectory(prefix='janalai-damage-admission-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiDamageAdmissionTest.cpp', output / 'JanalaiDamageAdmissionTest'
        cpp.write_text(generated)
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(module),
                                str(cpp), '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=60)
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        return subprocess.run([str(binary)], timeout=20).returncode


if __name__ == '__main__':
    raise SystemExit(main())
