#!/usr/bin/env python3
"""Compile real Soaring Eagle target selection using the existing eagle fixture.

Live-eagle perception, native cast answers and encounter state are explicit
facts. Strategy thresholds, cluster counts and center selection run production
code; this does not run spell effects or a game server.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import runpy
import subprocess
import tempfile


CASES = r'''
namespace ai {namespace akilzon=::akilzon;namespace partypos=::partypos;}
namespace targetpolicy=ai::targetpolicy;
struct PossibleAttackTargetsValue {
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return ai::targetpolicy::IgnoreMode(u->ignore);}
 static bool AllowsTarget(Unit* u,Player*){return u->admitted;}
};
// ACTUAL_FOCUS
unsigned checks=0,failures=0;
void check(bool okay,char const* label){++checks;if(!okay){++failures;std::cerr<<"FAIL "<<label<<'\n';}}
struct Fixture {
 Map map;Player bot;Creature boss;std::vector<Creature> eagles;
 Fixture(size_t count):eagles(count){
  bot.guid=1;bot.map=&map;bot.classId=CLASS_WARLOCK;bot.ai.bot=&bot;bot.victim=&boss;
  boss.guid=2;boss.map=&map;boss.engaged=true;boss.x=1000;
  akilzon::focusBoss=&boss;akilzon::focusEagles.clear();sServerFacade.lookups=0;
  for(size_t i=0;i<eagles.size();++i){auto& eagle=eagles[i];eagle.guid=10+i;eagle.map=&map;
   eagle.x=float(i);akilzon::focusEagles.push_back(&eagle);}
  SpellEntry blast;blast.Id=akilzon::SeedExplosion;blast.EffectRadiusIndex[0]=1;
  sServerFacade.spells.rows[blast.Id]=blast;sSpellRadiusStore.rows[1]={1,8};
 }
 bool run(){return TrySoaringEagleFocus(&bot.ai);}
};
int main(){
 {Fixture f(akilzon::SeedPackSize);f.eagles[0].ignore=128;
  check(f.run()&&sServerFacade.lookups==0&&f.bot.ai.castProbes==0&&f.bot.ai.casts.empty(),
   "one masked eagle cannot complete the global Seed strategy threshold");}
 {Fixture f(akilzon::SeedPackSize+1);f.eagles[0].ignore=128;
  f.eagles.back().x=40;f.bot.ai.castable={f.eagles[0].guid};
  check(f.run()&&f.bot.ai.casts.empty(),
   "masked cluster neighbor cannot complete Seed minimum when another ordinary eagle is remote");}
 {Fixture f(akilzon::SeedPackSize+1);f.eagles[0].ignore=128;
  f.bot.ai.castable={f.eagles[0].guid};
  check(f.run()&&f.bot.ai.casts==std::vector<Unit*>{&f.eagles[0]},
   "masked eagle remains a legal Seed center for a qualifying ordinary cluster");}
 {Fixture f(akilzon::SeedPackSize);for(auto& eagle:f.eagles)eagle.ignore=128;
  check(f.run()&&sServerFacade.lookups==0&&f.bot.ai.castProbes==0&&f.bot.ai.casts.empty(),
   "all masked eagles contribute zero Seed strategy targets");}
 {Fixture f(akilzon::SeedPackSize);f.boss.x=0;
  check(f.run()&&f.bot.ai.casts==std::vector<Unit*>{&f.boss},
   "ordinary eagle cluster retains original boss-centered Seed selection");}
 {Fixture f(akilzon::SeedPackSize);f.bot.classId=CLASS_HUNTER;f.eagles[0].ignore=128;
  check(f.run()&&f.bot.victim==&f.eagles[0]&&f.bot.ai.casts.empty(),
   "masked neighbors do not make hunter reserve an undersized ordinary cluster for Seed");}
 {Fixture f(akilzon::SeedPackSize);f.bot.classId=CLASS_HUNTER;
  check(f.run()&&f.bot.victim==&f.boss,
   "hunter still reserves a qualifying ordinary eagle cluster for warlock Seed");}
 std::cout<<checks<<" Soaring Eagle strategy/center production checks, "<<failures
  <<" failures; explicit encounter/native facts, not live combat\n";
 return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='soaring-eagle-aoe-'))
    out.mkdir(parents=True, exist_ok=True)
    shared = root / 'tests/EagleGauntletStagesTest.in.cpp'
    fixture = shared.read_text(encoding='utf-8').split('namespace pullback\n{', 1)[0]

    def change(before, after):
        nonlocal fixture
        if fixture.count(before) != 1:
            raise ValueError('Shared eagle fixture boundary changed: ' + before)
        fixture = fixture.replace(before, after, 1)

    change('#include <vector>', '#include <vector>\n#include "playerbot/TargetRulePolicy.h"')
    native_classes = (root / '../../game/Globals/SharedDefines.h').read_text(encoding='utf-8-sig')
    hunter_class = re.search(r'CLASS_HUNTER\s*=\s*(\d+)', native_classes).group(1)
    change('constexpr uint32 CLASS_MAGE = 8, CLASS_WARLOCK = 9;',
           'constexpr uint32 CLASS_HUNTER = ' + hunter_class + ', CLASS_MAGE = 8, CLASS_WARLOCK = 9;')
    change('constexpr uint32 MAX_EFFECT_INDEX = 3;', 'constexpr uint32 MAX_EFFECT_INDEX = 3, EFFECT_INDEX_0 = 0;')
    change('DbcStore<SpellEntry> spells;\n    SpellEntry const* LookupSpellInfo(uint32 id) const { return spells.LookupEntry(id); }',
           'DbcStore<SpellEntry> spells;mutable unsigned lookups=0;\n'
           'SpellEntry const* LookupSpellInfo(uint32 id)const{++lookups;return spells.LookupEntry(id);}')
    change('uint32 guid = 0, entry = 0;', 'uint32 guid = 0, entry = 0, ignore = 0;')
    change('float GetAttackDistance(Player*) const { return attackDistance; }',
           'float GetAttackDistance(Player*) const { return attackDistance; }\n'
           'bool IsWithinDistInMap(Unit* u,float radius)const{return IsInMap(u)&&GetDistance(u)<=radius;}')
    change('struct PlayerbotAI\n{', r'''
template<class T>struct Value {T value{};void Set(T const& v){value=v;}};
struct Context {std::map<std::string,Value<ObjectGuid>> values;
 template<class T>Value<T>* GetValue(std::string const& name){return &values[name];}};
struct PlayerbotAI {
 Player* bot=nullptr;Context context;unsigned castProbes=0;
 std::set<uint32> castable;std::vector<Unit*> casts;
 Player* GetBot(){return bot;}Context* GetAiObjectContext(){return &context;}
 bool CanCastSpell(uint32,Unit* center,uint32){++castProbes;return castable.empty()||castable.count(center->guid);}
 bool CastSpell(uint32,Unit* center){casts.push_back(center);return true;}
''')
    change('bool CanAttack(Unit const*) const { return true; }',
           'bool CanAttack(Unit const*) const { return true; }\n'
           'bool Attack(Unit* u,bool){victim=u;return true;}void SetSelectionGuid(ObjectGuid){}')
    change('struct Log { template<class... Args> void outError(char const*, Args...) {} } sLog;',
           'struct Log {template<class...Args>void outError(char const*,Args...){}'
           'template<class...Args>void outDebug(char const*,Args...){} } sLog;')
    tactics = (root / 'playerbot/AkilzonTactics.h').read_text(encoding='utf-8-sig')
    constants = '\n'.join(re.search(r'    constexpr [^\n]*\b' + name + r'\b[^\n]*;', tactics).group(0)
                          for name in ['Seed', 'SeedExplosion', 'SeedPackSize'])
    fixture += '\nnamespace akilzon {\n' + constants + r'''
Creature* focusBoss=nullptr;std::vector<Creature*> focusEagles;
Creature* ActiveBoss(Player*){return focusBoss;}
bool OpeningHeld(Player*,Creature*){return false;}
std::vector<Creature*> LiveEagles(Creature*){return focusEagles;}
}
'''
    extract = runpy.run_path(str(root / 'tests/test_eagle_gauntlet_stages.py'), run_name='fixture_import')['extract']
    source = (args.source or root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    focus = extract(source, '    static bool TrySoaringEagleFocus(')
    generated = fixture + CASES.replace('// ACTUAL_FOCUS', focus)
    cpp, binary = out / 'soaring_eagle_aoe.cpp', out / 'SoaringEagleAoeTest'
    cpp.write_text(generated, encoding='utf-8')
    manifest = {'shared_fixture': str(shared), 'production_symbol': 'TrySoaringEagleFocus',
                'production_sha256': hashlib.sha256(focus.encode()).hexdigest(),
                'constants_sha256': hashlib.sha256(constants.encode()).hexdigest()}
    (out / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(root),
                            str(cpp), '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout, end='')
        return build.returncode
    result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    (out / 'result.log').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
