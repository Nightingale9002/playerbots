#!/usr/bin/env python3
"""Execute bot cast dismount wrappers and the three native admission switches.

Extracted production code, explicit spell/world stubs; no game simulation.
"""
from pathlib import Path
import argparse
import hashlib
import json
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
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='spell-dismount-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = ['playerbot/BotActionTrace.h', 'playerbot/PlayerbotAI.cpp']
    sources = {p: (root/p).read_bytes() for p in paths}
    trace = sources[paths[0]].decode('utf-8-sig').replace('\r\n', '\n')
    ai = sources[paths[1]].decode('utf-8-sig').replace('\r\n', '\n')
    wrappers = '\n'.join(extract(trace, marker) for marker in [
        'inline void DismountForCast(', 'template<class... Args>',
        'inline SpellCastResult Start('])
    probes = []
    for name, marker in [
        ('UnitProbe', 'bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit*'),
        ('ObjectProbe', 'bool PlayerbotAI::CanCastSpell(uint32 spellid, GameObject*'),
        ('GroundProbe', 'bool PlayerbotAI::CanCastSpell(uint32 spellid, float')]:
        switch = extract(extract(ai, marker), 'switch (result)')
        probes.append('bool '+name+'(SpellCastResult result, bool ignoreRange=false, '
                      'bool ignoreInCombat=false, bool ignoreMount=false) { '+switch+' }')
    cpp = r"""
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <utility>
using uint32=std::uint32_t;
using uint64=std::uint64_t;
enum SpellCastResult { SPELL_FAILED_NOT_INFRONT, SPELL_FAILED_NOT_STANDING,
 SPELL_FAILED_UNIT_NOT_INFRONT, SPELL_FAILED_MOVING, SPELL_FAILED_TRY_AGAIN,
 SPELL_CAST_OK, SPELL_FAILED_OUT_OF_RANGE, SPELL_FAILED_LINE_OF_SIGHT,
 SPELL_FAILED_AFFECTING_COMBAT, SPELL_FAILED_NOT_MOUNTED,
 SPELL_FAILED_NO_POWER, SPELL_FAILED_BAD_TARGETS, SPELL_FAILED_NOT_READY };
struct PlayerbotAI;
struct Unit {
 bool mounted=false, taxi=false; int nativeCalls=0;
 virtual ~Unit()=default;
 virtual bool IsPlayer() const { return false; }
 bool IsMounted() const { return mounted; }
 bool IsTaxiFlying() const { return taxi; }
 SpellCastResult next=SPELL_CAST_OK;
 SpellCastResult CastSpell(Unit*,uint32,int) {
  ++nativeCalls; return mounted ? SPELL_FAILED_NOT_MOUNTED : next;
 }
};
struct Player : Unit {
 bool real=false; PlayerbotAI* ai=nullptr;
 bool IsPlayer() const override { return true; }
 bool isRealPlayer() const { return real; }
 PlayerbotAI* GetPlayerbotAI() const { return ai; }
};
struct PlayerbotAI {
 Player* bot; int unmounts=0;
 explicit PlayerbotAI(Player* b):bot(b) { bot->ai=this; }
 void Unmount() { ++unmounts; bot->mounted=false; }
 bool IsRealPlayer() const { return bot->real; }
 // INSERT_PROBES
};
struct SpellEntry { uint32 Id=27173; };
struct SpellCastTargets {
 Unit* target=nullptr;
 Unit* getUnitTarget() const { return target; }
};
struct Spell {
 Unit* caster; SpellEntry info; SpellEntry* m_spellInfo=&info;
 Unit* GetCaster() { return caster; }
 SpellCastResult SpellStart(SpellCastTargets const* targets) {
  return caster->CastSpell(targets->getUnitTarget(),info.Id,0);
 }
};
namespace bottrace {
 bool Enabled(Unit*) { return false; }
 uint64 Next() { return 1; }
 void CastLog(Unit*,uint64,char const*,char const*,uint32,Unit*,uint32) {}
 // INSERT_WRAPPERS
}
unsigned checks=0;
void Expect(bool ok,char const* message) {
 ++checks; if (!ok) throw std::runtime_error(message);
}
int main() {
 Player bot; PlayerbotAI ai(&bot); Unit enemy;
 using Probe=bool(PlayerbotAI::*)(SpellCastResult,bool,bool,bool);
 for (Probe probe : {&PlayerbotAI::UnitProbe,&PlayerbotAI::ObjectProbe,&PlayerbotAI::GroundProbe}) {
  bot.mounted=true;
  Expect((ai.*probe)(SPELL_FAILED_NOT_MOUNTED,false,false,false),"mounted bot can select a spell");
  Expect(bot.mounted && ai.unmounts==0,"capability probe cannot dismount or mutate movement");
  Expect(!(ai.*probe)(SPELL_FAILED_NO_POWER,false,false,false),"resource rejection stays rejected");
  Expect(!(ai.*probe)(SPELL_FAILED_BAD_TARGETS,false,false,false),"target rejection stays rejected");
  Expect(!(ai.*probe)(SPELL_FAILED_NOT_READY,false,false,false),"cooldown rejection stays rejected");
  bot.taxi=true;
  Expect(!(ai.*probe)(SPELL_FAILED_NOT_MOUNTED,false,false,false),"taxi casting is not auto admitted");
  bot.taxi=false; bot.real=true;
  Expect(!(ai.*probe)(SPELL_FAILED_NOT_MOUNTED,false,false,false),"human probe retains native mount policy");
  Expect((ai.*probe)(SPELL_FAILED_NOT_MOUNTED,false,false,true),"explicit ignoreMount remains supported");
  bot.real=false;
 }
 bot.mounted=true;
 Expect(bottrace::Cast(&bot,"test",&enemy,27173,0)==SPELL_CAST_OK,"FSM native cast dismounts before admission");
 Expect(!bot.mounted && ai.unmounts==1 && bot.nativeCalls==1,"native cast issues once after dismount");
 bot.mounted=true; Spell spell; spell.caster=&bot; SpellCastTargets targets{&enemy};
 Expect(bottrace::Start(&spell,&targets)==SPELL_CAST_OK,"AI SpellStart dismounts before admission");
 Expect(!bot.mounted && ai.unmounts==2 && bot.nativeCalls==2,"SpellStart issues once after dismount");
 bot.next=SPELL_FAILED_NO_POWER; bot.mounted=true;
 Expect(bottrace::Cast(&bot,"test",&enemy,27173,0)==SPELL_FAILED_NO_POWER,"native resource failure still propagates");
 bot.next=SPELL_CAST_OK;
 int const before=ai.unmounts;
 Expect(bottrace::Cast(&bot,"test",&enemy,27173,0)==SPELL_CAST_OK && ai.unmounts==before,"unmounted casting is unchanged");
 bot.real=true; bot.mounted=true;
 Expect(bottrace::Cast(&bot,"test",&enemy,27173,0)==SPELL_FAILED_NOT_MOUNTED && bot.mounted,"human cast is untouched");
 bot.real=false; bot.taxi=true;
 Expect(bottrace::Start(&spell,&targets)==SPELL_FAILED_NOT_MOUNTED && bot.mounted,"taxi mount is untouched");
 bot.taxi=false;
 Unit pet;
 Expect(bottrace::Cast(&pet,"pet",&enemy,123,0)==SPELL_CAST_OK && bot.mounted,"pet spell cannot dismount owner");
 bottrace::DismountForCast(nullptr);
 bot.ai=nullptr; bottrace::DismountForCast(&bot);
 Expect(bot.mounted,"missing AI cannot mutate player mount");
 std::cout << "PASS " << checks << " spell dismount checks\n";
}
"""
    cpp = cpp.replace('// INSERT_PROBES', '\n'.join(probes))
    cpp = cpp.replace('// INSERT_WRAPPERS', wrappers)
    (out/'generated.cpp').write_text(cpp)
    manifest = {p: hashlib.sha256(data).hexdigest() for p,data in sources.items()}
    (out/'source_hashes.json').write_text(json.dumps(manifest,indent=2)+'\n')
    for name,command in [('compile',['g++','-std=c++17','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-pie','-no-pie',str(out/'generated.cpp'),'-o',str(out/'test')]),
        ('results',[str(out/'test')])]:
        result = subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        (out/(name+'.log')).write_text(result.stdout)
        if result.returncode or name=='results': print(result.stdout,end='')
        if result.returncode: return result.returncode
    return 0


if __name__=='__main__':
    raise SystemExit(main())
