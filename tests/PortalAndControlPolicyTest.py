#!/usr/bin/env python3
"""Run production portal learning and tank control classifiers with explicit doubles.

These checks cover spell learning and distance policy, not native login,
spell impacts, terrain, or a dungeon fight.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
from FsmDispatchTest import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    factory = (root / 'playerbot/PlayerbotFactory.cpp').read_text(encoding='utf-8-sig')
    controls = (root / 'playerbot/PartyControl.h').read_text(encoding='utf-8-sig')
    learning = extract_function(factory, 'void PlayerbotFactory::InitPortalSpells(')
    classifier = '\n'.join(extract_function(controls, marker) for marker in (
        '    inline bool IsBreakableIncapacitation(',
        '    inline bool IsLongControl(',
        '    inline bool IsTankSeparationControl(',
        '    inline bool HasTankSeparationControl('))
    constructor = extract_function((root / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig'),
                                   'PlayerbotAI::PlayerbotAI(Player* bot)')
    assert 'PlayerbotFactory::InitPortalSpells(bot);' in constructor
    assert 'InitPortalSpells(bot);' in extract_function(factory, 'void PlayerbotFactory::InitSpells(')
    fixture = r'''
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
using uint32=std::uint32_t;
// Symbolic spell records/world objects below are explicit test doubles.
enum {CLASS_WARRIOR=1,CLASS_MAGE=8,ALLIANCE=1,HORDE=2};
struct Player {
 bool real=false;int cls=CLASS_MAGE,team=HORDE,learns=0;std::set<uint32> spells;
 bool isRealPlayer(){return real;}int getClass(){return cls;}int GetTeam(){return team;}
 bool HasSpell(uint32 spell){return spells.count(spell);}
 void learnSpell(uint32 spell,bool){spells.insert(spell);++learns;}
};
struct PlayerbotFactory {static void InitPortalSpells(Player*);};
@LEARNING@
enum {MECHANIC_POLYMORPH=1,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,
 MECHANIC_BANISH,MECHANIC_SHACKLE,MECHANIC_FEAR,MECHANIC_STUN,MECHANIC_KNOCKOUT,
 MECHANIC_DISORIENTED,MECHANIC_HORROR,MECHANIC_TURN};
enum {SPELL_AURA_MOD_STUN=1,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_CONFUSE,
 SPELL_AURA_MOD_CHARM,SPELL_AURA_MOD_POSSESS,SPELL_AURA_MOD_ROOT};
using SpellEffectIndex=uint32;
constexpr uint32 MAX_EFFECT_INDEX=3,EFFECT_MASK_ALL=7,AURA_INTERRUPT_FLAG_DAMAGE=1;
struct SpellEntry {uint32 AuraInterruptFlags=0,mechanicMask=0,EffectApplyAuraName[3]={};};
bool IsAuraApplyEffect(SpellEntry const* s,SpellEffectIndex i){return s->EffectApplyAuraName[i]!=0;}
uint32 GetSpellMechanicMask(SpellEntry const* s,uint32){return s->mechanicMask;}
struct Aura {SpellEntry const* spell=nullptr;bool deleted=false;int duration=10000;
 bool IsDeleted()const{return deleted;}int GetAuraDuration()const{return duration;}
 SpellEntry const* GetSpellProto()const{return spell;}};
struct Unit {std::map<int,Aura*> auras;auto const& GetSpellAuraHolderMap(){return auras;}};
namespace ai::partycontrol {
@CLASSIFIER@
}
int main(){
 int checks=0,failures=0;
 auto check=[&](bool ok,char const* label){++checks;if(!ok){++failures;std::cerr<<label<<'\n';}};
 PlayerbotFactory::InitPortalSpells(nullptr);
 Player horde;horde.spells={11417,133};PlayerbotFactory::InitPortalSpells(&horde);
 check(horde.spells==std::set<uint32>({133,11417,11420,11418,32267,35717}),"existing Horde mage gains missing portals only");
 check(horde.learns==4,"known portal is not relearned");
 PlayerbotFactory::InitPortalSpells(&horde);check(horde.learns==4,"repeated login is idempotent");
 Player alliance;alliance.team=ALLIANCE;PlayerbotFactory::InitPortalSpells(&alliance);
 check(alliance.spells==std::set<uint32>({10059,11416,11419,32266,35717}),"Alliance capital portals and Shattrath");
 Player human;human.real=true;PlayerbotFactory::InitPortalSpells(&human);check(human.spells.empty(),"real mage is untouched");
 Player warrior;warrior.cls=CLASS_WARRIOR;PlayerbotFactory::InitPortalSpells(&warrior);check(warrior.spells.empty(),"other classes are untouched");
 using namespace ai::partycontrol;
 check(!IsTankSeparationControl(nullptr),"null spell");
 for(uint32 mechanic:{MECHANIC_POLYMORPH,MECHANIC_SAPPED,MECHANIC_SLEEP,MECHANIC_FREEZE,MECHANIC_SHACKLE}){
  SpellEntry spell;spell.mechanicMask=1u<<(mechanic-1);
  check(IsTankSeparationControl(&spell),"stationary long control retains clearance");
 }
 SpellEntry fear;fear.mechanicMask=1u<<(MECHANIC_FEAR-1);fear.EffectApplyAuraName[0]=SPELL_AURA_MOD_FEAR;
 check(IsLongControl(&fear)&&!IsTankSeparationControl(&fear),"fear protects damage without tank separation");
 fear.mechanicMask=0;check(!IsTankSeparationControl(&fear),"fear aura without mechanic is also excluded");
 SpellEntry banish;banish.mechanicMask=1u<<(MECHANIC_BANISH-1);
 check(IsLongControl(&banish)&&!IsTankSeparationControl(&banish),"banish protects damage without tank separation");
 SpellEntry stun;stun.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
 check(!IsTankSeparationControl(&stun),"ordinary stun does not separate");
 stun.AuraInterruptFlags=AURA_INTERRUPT_FLAG_DAMAGE;
 check(!IsTankSeparationControl(&stun),"damage-breakable stun does not move the held pack");
 SpellEntry sheep;sheep.mechanicMask=1u<<(MECHANIC_POLYMORPH-1);
 SpellEntry freeze;freeze.mechanicMask=1u<<(MECHANIC_FREEZE-1);freeze.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
 check(IsTankSeparationControl(&freeze),"freezing trap keeps stationary separation despite stun aura");
 SpellEntry shackle;shackle.mechanicMask=1u<<(MECHANIC_SHACKLE-1);shackle.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
 check(IsTankSeparationControl(&shackle),"shackle keeps stationary separation despite stun aura");
 Aura controlled{&sheep},frightened{&fear},banished{&banish};Unit target;
 target.auras={{1,&frightened},{2,&banished}};
 check(!HasTankSeparationControl(&target),"fear and banish together still do not separate");
 target.auras[3]=&controlled;check(HasTankSeparationControl(&target),"stationary polymorph still needs clearance");
 controlled.duration=0;check(!HasTankSeparationControl(&target),"expired aura releases clearance");
 controlled.duration=10000;controlled.deleted=true;
 check(!HasTankSeparationControl(&target),"deleted aura releases clearance");
 check(!HasTankSeparationControl(nullptr),"null target");
 std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''.replace('@LEARNING@', learning).replace('@CLASSIFIER@', classifier)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='portal-control-'))
    out.mkdir(parents=True, exist_ok=True)
    cpp, binary = out / 'fixture.cpp', out / 'fixture'
    cpp.write_text(fixture, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                            str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (out / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    if build.returncode:
        print(build.stderr)
        return build.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
    (out / 'results.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
