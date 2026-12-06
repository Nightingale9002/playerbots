#!/usr/bin/env python3
"""Exercise production party counting and totem planning with explicit group/spell doubles."""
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


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8')
out = args.output_dir or Path(tempfile.mkdtemp(prefix='resto-totem-'))
out.mkdir(parents=True, exist_ok=True)

# Both preparation and healing maintenance must use the same physical-party count.
for marker in ('bool ShTickTotemsPrep(', 'static bool HealTickTotems('):
    body = extract(source, marker)
    assert 'ShTotemPartyCount(ai, s.bot, true)' in body, marker
    assert '"totem_melee_min", 2.0' in body, marker
twist = extract(source, 'bool ShTwistEnabled(')
assert 'ShMeleeInParty(ai, s.bot)' in twist

stub = r'''
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
using uint32=uint32_t;
using int32=int32_t;
struct WorldTimer{ static uint32 getMSTime(){ return 1000; } };
enum { CLASS_HUNTER=3, TOTEM_SLOT_FIRE=0, TOTEM_SLOT_EARTH=1,
       TOTEM_SLOT_WATER=2, TOTEM_SLOT_AIR=3 };
struct Group;
struct Player {
 int cls=7, subgroup=0; bool melee=false, alive=true, combat=false; Group* group=nullptr;
 int getClass(){return cls;} Group* GetGroup(){return group;}
 bool IsInCombat(){return combat;}
};
struct GroupReference {
 Player* member=nullptr; GroupReference* following=nullptr;
 Player* getSource(){return member;} GroupReference* next(){return following;}
};
struct Group {
 GroupReference* first=nullptr; GroupReference* GetFirstMember(){return first;}
 bool SameSubGroup(Player* a,Player* b){return a->subgroup==b->subgroup;}
};
struct PlayerbotAI { bool IsMelee(Player* p,bool){return p->melee;} };
struct Facade { bool IsAlive(Player* p){return p->alive;} } sServerFacade;
struct BotMem {bool shFearFoe=false,shFearCasting=false,shSpellFoe=false,shEarthRescue=false,shFireBurst=false,shAoeNova=false;uint32 shTremorHoldUntil=0;};
struct Snapshot {Player* bot=nullptr;};
namespace partypos { bool EncounterPoisonTotem(Player*){return false;} }
std::set<std::string> known;
bool ShHasTotem(PlayerbotAI*,BotMem*,Snapshot&,char const* n){return known.count(n);}
bool fireElementalActive=false,spellReady=false;
bool ShElementalTotemActive(PlayerbotAI*,BotMem*,Snapshot&,int,char const* name){return fireElementalActive&&std::string(name)=="fire elemental totem";}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 1;}
bool Ready(Player*,uint32){return spellReady;}
bool ShManaTideWanted(PlayerbotAI*,BotMem*,Player*){return false;}
'''
test = r'''
int checks=0,failures=0;
void check(bool ok,char const* message){++checks;if(!ok){++failures;std::cerr<<message<<'\n';}}
int main(){
 PlayerbotAI ai; Player shaman,h1,h2,h3,caster,bear;
 h1.cls=h2.cls=h3.cls=CLASS_HUNTER;bear.melee=true;
 GroupReference refs[]={{&shaman},{&h1},{&h2},{&h3},{&bear},{&caster},{nullptr}};
 for(int i=0;i<6;++i)refs[i].following=&refs[i+1];
 Group g{refs};shaman.group=&g;
 check(ShTotemPartyCount(&ai,&shaman,true)==4,"three hunters plus bear are physical");
 check(ShMeleeInParty(&ai,&shaman)==1,"hunters must not enable melee twisting");
 check(ShTotemPartyCount(nullptr,&shaman,true)==0,"null AI");
 check(ShTotemPartyCount(&ai,nullptr,true)==0,"null bot");
 h3.subgroup=1;h2.alive=false;
 check(ShTotemPartyCount(&ai,&shaman,true)==2,"dead and other subgroup excluded");
 bear.melee=false;
 check(ShTotemPartyCount(&ai,&shaman,true)==1,"one physical stays below default threshold");
 h2.alive=true;
 check(ShTotemPartyCount(&ai,&shaman,true)==2,"two hunters reach default threshold");
 BotMem mem;Snapshot snapshot{&shaman};ShTotemCtx c;c.resto=true;
 known={"grace of air totem","wrath of air totem"};
 c.restoPhysical=ShTotemPartyCount(&ai,&shaman,true)>=2;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_AIR))=="grace of air totem","hunter group selects grace");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_EARTH))=="strength of earth totem","physical earth choice");
 c.preparing=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_AIR))=="grace of air totem","preparation selects grace too");
 mem.shSpellFoe=true;known.insert("grounding totem");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_AIR))=="grounding totem","grounding keeps priority");
 mem.shSpellFoe=false;known.erase("grace of air totem");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_AIR))=="windfury totem","existing missing-grace fallback");
 known.insert("grace of air totem");h1.cls=h2.cls=8;
 c.restoPhysical=ShTotemPartyCount(&ai,&shaman,true)>=2;
 check(!c.restoPhysical,"caster subgroup stays caster");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_AIR))=="wrath of air totem","caster selects wrath");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_EARTH))=="stoneskin totem","caster earth choice");
 // [2026-12-06 站长口径] 交战范围有已知恐惧怪时，大地槽必须换成战栗图腾（瞬发恐惧无法靠读条预判）。
 mem.shFearFoe=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_EARTH))=="tremor totem","fear source switches earth slot to tremor");
 mem.shFearCasting=true;
 check(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_EARTH)==nullptr,"active fear cast keeps tremor timing ownership");
 mem.shFearCasting=false;mem.shFearFoe=false;
 h1.melee=h2.melee=true;c.restoPhysical=ShTotemPartyCount(&ai,&shaman,true)>=2;
 check(c.restoPhysical&&ShMeleeInParty(&ai,&shaman)==2,"existing melee group unchanged");
 // A single-target elemental keeps Wrath even when a burst/elemental is active.
 c=ShTotemCtx{};c.elemental=true;shaman.combat=true;
 known.insert("totem of wrath");mem.shFireBurst=true;spellReady=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_FIRE))=="totem of wrath","elemental burst preserves wrath");
 fireElementalActive=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_FIRE))=="totem of wrath","active fire elemental yields to elemental wrath");
 c.elemental=false;c.enhance=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_FIRE))=="fire elemental totem","enhancement keeps fire elemental burst");
 c.enhance=false;c.elemental=true;c.inAoe=true;
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_FIRE))=="fire elemental totem","AOE fire elemental policy stays available");
 c.inAoe=false;known.erase("totem of wrath");
 check(std::string(ShDesiredTotem(&ai,&mem,snapshot,c,TOTEM_SLOT_FIRE))=="fire elemental totem","untalented shaman keeps elemental fallback");
 shaman.group=nullptr;
 check(ShTotemPartyCount(&ai,&shaman,true)==0,"solo healer has no physical party");
 std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
'''
parts = [stub, extract(source, 'struct ShTotemCtx') + ';',
         extract(source, 'char const* ShDesiredTotem('),
         extract(source, 'int ShTotemPartyCount('),
         extract(source, 'int ShMeleeInParty('), test]
cpp = out / 'restoration_totem_party.cpp'
cpp.write_text('\n'.join(parts), encoding='utf-8')
exe = out / 'restoration_totem_party'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                '-Wno-missing-field-initializers', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
