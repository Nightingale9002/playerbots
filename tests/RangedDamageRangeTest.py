#!/usr/bin/env python3
"""Exercise production FSM range/center selection and Nightbane released-wave positions.

Spell metadata, roles, collection state and bounded world queries are explicit
fixtures; the range calculation and point admission are production C++.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract
from NightbaneGridFixture import movement_options_fixture

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
module = Path(__file__).resolve().parents[1]
fsm = (module/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
header = (module/'playerbot/strategy/DpsFsm.h').read_text(encoding='utf-8-sig')
night = (module/'playerbot/encounters/nightbane/nightbane.cpp').read_text(encoding='utf-8-sig')
code = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <list>
#include <limits>
#include <map>
#include <string>
#include <vector>
using uint32=unsigned;
enum {CLASS_MAGE=8,CLASS_WARLOCK=9,CLASS_PRIEST=5,CLASS_DRUID=11,CLASS_SHAMAN=7,
 CLASS_HUNTER=3,CLASS_WARRIOR=1,CLASS_ROGUE=4,CLASS_PALADIN=2,TARGET_FLAG_DEST_LOCATION=64};
enum class Spec{Unknown,Fire,Frost,Arcane,Affliction,Destruction,Feral};
struct BotMem {Spec spec=Spec::Frost;double blizzard=1;};
std::map<unsigned,BotMem> memories;
BotMem* Mem(unsigned guid){return &memories[guid];}
double TP(BotMem* m,char const*,double){return m->blizzard;}
struct Player;struct PlayerbotAI;
struct Unit {float x=0,y=0,z=91;float GetPositionX(){return x;}float GetPositionY(){return y;}float GetPositionZ(){return z;}
 float GetObjectBoundingRadius(){return .5f;}};
using CreatureList=std::list<Unit*>;
struct Player:Unit {unsigned guid=1,cls=CLASS_MAGE;bool heal=false,tank=false,melee=false;PlayerbotAI* ai=nullptr;
 PlayerbotAI* GetPlayerbotAI(){return ai;}unsigned GetGUIDLow(){return guid;}unsigned getClass(){return cls;}
 float GetCombinedCombatReach(Unit*,bool){return 3;}};
struct SpellEntry {unsigned Id,Targets;};
std::map<std::string,unsigned> ids{{"blizzard",27085},{"seed of corruption",27243},{"rain of fire",27212},{"frost nova",122}};
std::map<unsigned,SpellEntry> spells{{27085,{27085,TARGET_FLAG_DEST_LOCATION}},{27243,{27243,0}},
 {27212,{27212,TARGET_FLAG_DEST_LOCATION}},{122,{122,0}}};
struct Server {SpellEntry const* LookupSpellInfo(unsigned id){auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;}}sServerFacade;
struct Manager {unsigned GetFirstSpellInChain(unsigned id){return id==27085?10:id;}}sSpellMgr;
namespace policy {constexpr unsigned kSeedLearnedSpell=27243;}
namespace ai {namespace dpsfsm {namespace policy=::policy;}}
struct PlayerbotAI {Player* bot;float baseRange=30;Unit const* rangeTarget=nullptr;
 bool IsMelee(Player* p){return p->melee;}static bool IsHeal(Player* p){return p->heal;}static bool IsTank(Player* p){return p->tank;}
 bool GetSpellRange(char const*,float* maximum,float*,Unit const* target){rangeTarget=target;*maximum=baseRange+(target?3:0);return true;}};
unsigned SpellId(PlayerbotAI*,Player*,BotMem*,char const* name,bool){return ids.count(name)?ids[name]:0;}
Spec DetectSpec(PlayerbotAI*){return Spec::Frost;}
namespace partypos {float RangedRotationRange(Player*,float){return 30;}}
namespace WorldTimer {unsigned getMSTime(){return 1000;}}
bool opening=false;bool RangedOpeningWindow(Player*,unsigned){return opening;}
struct Snapshot{Player* bot;Unit* target;float dist=0;};
namespace G3D {struct Vector3{float x,y,z;};}
enum class Phase{Intro,Takeoff,Air,Landing,Ground};
struct Fight{Player* main=nullptr;Player* adds=nullptr;Phase phase=Phase::Air;};
bool collected=true;unsigned scans=0;CreatureList live;
bool SkeletonsCollected(Player*,Fight const&){return collected;}
CreatureList LivingSkeletons(Fight const&){++scans;return live;}
'''
code += extract(header,'struct DamageRange')+';\n'
for marker in ('char const* SpecAoeSpellName(', 'bool AoeUsesTargetCenter(',
               'bool AoeWantBlizzard(', 'DamageRange RangedDamageRange('):
    code += extract(fsm,marker)+'\n'
code += 'namespace dpsfsm {using ::DamageRange;using ::RangedDamageRange;}\n'
code += movement_options_fixture(module)+extract(night,'struct Geometry')+';\n'
code += extract(night,'struct SkeletonWork')+';\n'
code += extract(night,'SkeletonWork SkeletonWorkingPosition(')+'\n'
code += r'''
unsigned checks=0;void check(bool value){++checks;assert(value);}
int main(){
 Player mage;PlayerbotAI mageAI{&mage};mage.ai=&mageAI;Unit target;
 auto range=RangedDamageRange(&mage,&target,true);
 check(range.minimum==16&&range.maximum==30&&mageAI.rangeTarget==nullptr);
 check(!range.Contains(4*4)&&range.Contains(20*20)&&!range.Contains(31*31));
 mageAI.baseRange=36;range=RangedDamageRange(&mage,&target,true);check(range.maximum==36);
 auto single=RangedDamageRange(&mage,&target,false);check(single.minimum==9&&single.maximum==33);
 opening=true;check(RangedDamageRange(&mage,&target,false).minimum==16);opening=false;
 mage.heal=true;check(RangedDamageRange(&mage,&target,true).maximum==0);mage.heal=false;
 mage.melee=true;check(RangedDamageRange(&mage,&target,true).maximum==0);mage.melee=false;
 mage.tank=true;check(RangedDamageRange(&mage,&target,true).maximum==0);mage.tank=false;
 BotMem* mem=Mem(mage.guid);Snapshot snapshot{&mage,&target,2};
 check(AoeWantBlizzard(&mageAI,mem,snapshot));mem->blizzard=0;check(!AoeWantBlizzard(&mageAI,mem,snapshot));mem->blizzard=1;
 check(AoeUsesTargetCenter(&mageAI,&mage,mem,true));
 Player warlock;warlock.guid=2;warlock.cls=CLASS_WARLOCK;PlayerbotAI lockAI{&warlock};warlock.ai=&lockAI;
 auto lockMem=Mem(2);lockMem->spec=Spec::Destruction;
 check(std::string(SpecAoeSpellName(&warlock,lockMem,true))=="seed of corruption");
 check(AoeUsesTargetCenter(&lockAI,&warlock,lockMem,true));
 auto seedRange=RangedDamageRange(&warlock,&target,true);
 check(seedRange.minimum==16&&seedRange.maximum==33&&lockAI.rangeTarget==&target);
 Fight fight;std::vector<Unit> bones(5);for(unsigned i=0;i<5;++i){bones[i].x=float(i)*.5f;live.push_back(&bones[i]);}
 for(auto phase:{Phase::Air,Phase::Landing,Phase::Ground}){
  fight.phase=phase;auto work=SkeletonWorkingPosition(&mage,fight);auto before=scans;
  check(!work.Allows({0,0,91}));check(work.Allows({23,0,91}));check(!work.Allows({45,0,91}));
  check(work.Allows({10,0,91})); // Preferred 15 yards must not reject a safe shorter endpoint.
  check(!work.Allows({23,0,130}));check(scans==before);
  auto lockWork=SkeletonWorkingPosition(&warlock,fight);
  check(!lockWork.Allows({0,0,91})&&lockWork.Allows({23,0,91}));
 }
 collected=false;check(SkeletonWorkingPosition(&mage,fight).skeletons.empty());collected=true;
 for(auto phase:{Phase::Intro,Phase::Takeoff}){fight.phase=phase;check(SkeletonWorkingPosition(&mage,fight).skeletons.empty());}
 fight.phase=Phase::Air;mage.heal=true;check(SkeletonWorkingPosition(&mage,fight).skeletons.empty());mage.heal=false;
 fight.adds=&mage;check(SkeletonWorkingPosition(&mage,fight).skeletons.empty());fight.adds=nullptr;
 // A landing waypoint which was safe before an add moved must now expire.
 auto beforeMove=SkeletonWorkingPosition(&mage,fight);check(beforeMove.Allows({23,0,91}));
 bones.front().x=22;auto moved=SkeletonWorkingPosition(&mage,fight);check(!moved.Allows({23,0,91}));
 // Fewer than three remaining enemies use sustained single-target working range.
 live={&bones.back()};auto final=SkeletonWorkingPosition(&mage,fight);check(final.range.minimum==9);
 std::cout<<"PASS "<<checks<<" production range/target-center and released-wave position checks; world APIs are doubles\n";
}
'''
out = args.output_dir or Path(tempfile.mkdtemp(prefix='ranged-damage-range-'))
out.mkdir(parents=True,exist_ok=True)
results={}
for name,body in {
    'production':code,
    'negative_blizzard_reach':code.replace('ground ? nullptr : target','target'),
    'negative_seed_center':code.replace('|| sSpellMgr.GetFirstSpellInChain(sp->Id) == ai::dpsfsm::policy::kSeedLearnedSpell','|| false'),
    'negative_near_seat':code.replace('if (distance<minimum*minimum) return false;','if (false && distance<minimum*minimum) return false;'),
}.items():
    assert name=='production' or body!=code
    cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(body,encoding='utf8')
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],check=True)
    run=subprocess.run([str(binary)],capture_output=True,text=True)
    results[name]={'returncode':run.returncode,'output':run.stdout+run.stderr}
    assert (run.returncode==0)==(name=='production'),results[name]
(out/'REGRESSION.json').write_text(json.dumps(results,indent=2),encoding='utf8')
print(results['production']['output'],end='')
