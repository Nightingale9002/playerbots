#!/usr/bin/env python3
"""Compile actual team-school, filler and pet preparation decisions offline.

Group membership, learned spells, auras and cast results are explicit facts.
No server, database, pet spawn or combat is started.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from CombatDecisionLayersTest import block

FIXTURE = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint32=uint32_t;using uint64=uint64_t;
enum {CLASS_PRIEST=5,CLASS_MAGE=8,CLASS_WARLOCK=9};
enum class Spec {Destruction,Affliction,Demonology};
struct Pet {uint32 entry=416;uint32 GetEntry(){return entry;}};
struct Unit {std::set<uint32> auras;bool HasAura(uint32 id)const{return auras.count(id);}};
struct Group;
struct Player:Unit {
 int cls=CLASS_WARLOCK;bool alive=true,world=true,inMap=true,combat=false;Group*group=nullptr;Pet*pet=nullptr;
 std::set<uint32> learned;int getClass(){return cls;}bool IsAlive(){return alive;}bool IsInWorld(){return world;}
 bool IsInMap(Player*){return inMap;}bool IsInCombat(){return combat;}Group*GetGroup(){return group;}
 bool HasSpell(uint32 id){return learned.count(id);}Pet*GetPet(){return pet;}
};
struct GroupReference {Player*player=nullptr;GroupReference*after=nullptr;
 Player*getSource(){return player;}GroupReference*next(){return after;}};
struct Group {std::vector<GroupReference>refs;void members(std::vector<Player*>const&list){
 refs.resize(list.size());for(size_t i=0;i<list.size();++i)refs[i]={list[i],i+1<list.size()?&refs[i+1]:nullptr};}
 GroupReference*GetFirstMember(){return refs.empty()?nullptr:&refs[0];}};
@POLICY@
namespace warlockaura=ai::warlockaura;
struct PlayerbotAI {};
struct BotMem {Spec spec=Spec::Destruction;uint32 demoPetAt=0;};
struct Snapshot {Player*bot=nullptr;};
std::map<std::string,uint32> learned;
std::vector<std::string> casts;
bool castOkay=true;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*name,bool=false){return learned.count(name)?learned.at(name):0;}
double TP(BotMem*,char const*,double fallback){return fallback;}
struct WorldTimer {static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;}};
bool PetPresent(Snapshot const&s){return s.bot->pet!=nullptr;}
bool WarlockSacrificeAuraActive(Player*bot){return bot->HasAura(18789)||bot->HasAura(18791);}
bool WarlockSacrificeActive(PlayerbotAI*,BotMem*,Snapshot&s){return WarlockSacrificeAuraActive(s.bot);}
@KEEPS_PET@
bool TryCastSelf(PlayerbotAI*,BotMem*,Snapshot&,char const*name){casts.push_back(name);return castOkay;}
bool SummonPetIfNeeded(PlayerbotAI*,BotMem*,Snapshot&s,char const*name){
 if(PetPresent(s)||WarlockSacrificeAuraActive(s.bot))return false;casts.push_back(name);return castOkay;}
bool CastFirst(PlayerbotAI*,BotMem*,Snapshot&,std::initializer_list<char const*>names){casts.push_back(*names.begin());return castOkay;}
@USES_FIRE@
@PET_NAME@
@PET_PREP@
@SACRIFICE@
@FILLER@
unsigned checks=0,failures=0;
void check(bool okay,char const*message){++checks;if(!okay){++failures;std::cerr<<"FAIL "<<message<<'\n';}}
int main(){
 Player bot,mage,priest,other;mage.cls=CLASS_MAGE;priest.cls=CLASS_PRIEST;Group group;
 PlayerbotAI ai;BotMem mem;Snapshot snapshot{&bot};Pet imp{416},succubus{1863};
 learned={{"incinerate",1},{"demonic sacrifice",2}};
 for(uint32 scorch:{11095u,12872u,12873u})for(uint32 weave:{15257u,15331u,15332u,15333u,15334u}){
  mage.learned={scorch};priest.learned={weave};other.learned={17803};bot.group=&group;
  for(int mask=0;mask<8;++mask){std::vector<Player*> members{&bot};
   if(mask&1)members.push_back(&mage);if(mask&2)members.push_back(&priest);if(mask&4)members.push_back(&other);
   group.members(members);bool const fire=!(mask&2)&&((mask&1)||!(mask&4));
   check(warlockaura::TeamPrefersFire(&bot)==fire,"same talents choose school from team debuff providers");
   check(WarlockDestructionUsesFire(&ai,&mem,snapshot)==fire,"filler decision uses team composition before sacrifice");
   casts.clear();check(CastWarlockDestructionFiller(&ai,&mem,snapshot)&&casts.back()==(fire?"incinerate":"shadow bolt"),
    "production filler emits the selected school");
   check(std::string(WarlockPetForTeam(&ai,&mem,snapshot))==(fire?"summon imp":"summon succubus"),
    "sacrifice pet selection follows the same team school");
  }
 }
 group.members({&bot,&priest});priest.learned={15334};
 for(int inactive=0;inactive<3;++inactive){priest.alive=inactive!=0;priest.world=inactive!=1;priest.inMap=inactive!=2;
  check(warlockaura::TeamPrefersFire(&bot),"dead absent or other-map providers do not decide the school");}
 priest.alive=priest.world=priest.inMap=true;
 bot.auras={18789};bot.pet=nullptr;casts.clear();mem.demoPetAt=1;
 check(PrepareWarlockPet(&ai,&mem,snapshot)&&casts.back()=="summon succubus","out-of-combat fire sacrifice is replaced for a shadow team");
 check(mem.demoPetAt==0,"replacement restarts the existing pet maturity wait");
 bot.combat=true;casts.clear();
 check(!PrepareWarlockPet(&ai,&mem,snapshot)&&casts.empty(),"composition changes never resummon during combat");
 bot.combat=false;bot.auras={18791};casts.clear();
 check(!PrepareWarlockPet(&ai,&mem,snapshot)&&casts.empty(),"matching shadow sacrifice does not trigger a summon loop");
 bot.auras.clear();bot.pet=&imp;casts.clear();
 check(PrepareWarlockPet(&ai,&mem,snapshot)&&casts.back()=="summon succubus","existing wrong pet is replaced during preparation");
 mem.demoPetAt=1;check(!WarlockCanSacrifice(&ai,&mem,snapshot,10000),"wrong pet cannot be sacrificed while replacement prepares");
 bot.pet=&succubus;check(WarlockCanSacrifice(&ai,&mem,snapshot,10000),"matching prepared pet can be sacrificed after native wait");
 bot.pet=nullptr;mem.spec=Spec::Demonology;casts.clear();
 check(PrepareWarlockPet(&ai,&mem,snapshot)&&casts.back()=="summon felguard","Demonology keeps its felguard policy");
 check(!WarlockCanSacrifice(&ai,&mem,snapshot,10000),"Demonology never sacrifices its pet");
 mem.spec=Spec::Destruction;learned.erase("incinerate");group.members({&bot});
 check(!WarlockDestructionUsesFire(&ai,&mem,snapshot),"unlearned Incinerate falls back to Shadow Bolt");
 check(std::string(WarlockPetForTeam(&ai,&mem,snapshot))=="summon succubus","unlearned Incinerate uses the matching shadow sacrifice pet");
 check(!warlockaura::TeamPrefersFire(nullptr),"missing bot has no team policy");
 std::cout<<checks<<" warlock team/pet/filler checks, "<<failures<<" failures; explicit world/cast facts\n";
 return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-controls', action='store_true')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='warlock-team-'))
    output.mkdir(parents=True, exist_ok=True)
    source = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    policy = (module / 'playerbot/strategy/warlock/WarlockAuraPolicy.h').read_text(encoding='utf-8-sig')
    sections = {'POLICY': block(policy, 'namespace ai::warlockaura')}
    for key, marker in {'KEEPS_PET': '    bool WarlockKeepsPet(', 'PET_NAME': '    char const* WarlockPetForTeam(',
                        'PET_PREP': '    bool PrepareWarlockPet(', 'SACRIFICE': '    bool WarlockCanSacrifice(',
                        'USES_FIRE': '    bool WarlockDestructionUsesFire(',
                        'FILLER': '    bool CastWarlockDestructionFiller('}.items():
        sections[key] = block(source, marker)
    manifest = {key: hashlib.sha256(value.encode()).hexdigest() for key, value in sections.items()}
    (output / 'scope.json').write_text(json.dumps(manifest, indent=2) + '\n')

    def run(name, values):
        generated = FIXTURE
        for key, value in values.items():
            generated = generated.replace('@' + key + '@', value)
        cpp, binary = output / (name + '.cpp'), output / name
        cpp.write_text(generated)
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                                '-Wno-misleading-indentation', '-O0', '-g', '-fno-pie', '-no-pie',
                                '-fsanitize=address,undefined', str(cpp), '-o', str(binary)],
                               capture_output=True, text=True, timeout=60)
        (output / (name + '.compile.log')).write_text(built.stdout + built.stderr)
        if built.returncode:
            raise RuntimeError(built.stdout + built.stderr)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        (output / (name + '.result.log')).write_text(result.stdout + result.stderr)
        return result

    result = run('WarlockTeamPolicyTest', sections)
    print(result.stdout + result.stderr, end='')
    result.check_returncode()
    if args.negative_controls:
        old = sections['USES_FIRE'].replace('m->spec == Spec::Destruction && warlockaura::TeamPrefersFire(s.bot)',
                                           'warlockaura::PrefersFire(s.bot)')
        assert old != sections['USES_FIRE']
        result = run('negative_sacrifice_decides_school', {**sections, 'USES_FIRE': old})
        assert result.returncode and 'FAIL ' in result.stderr
        print('PASS old sacrifice-driven filler rejected by behavior assertions')
    for marker in ['    ai::dpsfsm::TickResult TickPrepCore(',
                   '    ai::dpsfsm::TickResult TickWarlockFsmCore(']:
        assert 'PrepareWarlockPet(ai, m, s)' in block(source[source.rindex(marker):], marker)
    print('PASS both preparation paths use the common pet decision')


if __name__ == '__main__':
    main()
