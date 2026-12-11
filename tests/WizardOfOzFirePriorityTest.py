#!/usr/bin/env python3
"""Execute the real Oz focus and fire-spell functions with explicit engine facts.

Run in WSL Ubuntu-20.04. Map/encounter inspection, duty assignments, skull source,
native spell admission and movement are mocks; this is not a live encounter test.
--source accepts a pre-change DpsFsm.cpp for a behavioral negative control.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from CombatDecisionLayersTest import block as extract


FIXTURE = r'''
#include <iostream>
#include <map>
#include <string>
#include <vector>
using uint32 = unsigned;
using ObjectGuid = unsigned;
constexpr int UNIT_FIELD_FLAGS=0, UNIT_FLAG_IMMUNE_TO_PLAYER=1, CURRENT_GENERIC_SPELL=0;
constexpr int CLASS_MAGE=8, CLASS_WARLOCK=9, CLASS_SHAMAN=7, CLASS_WARRIOR=1;
struct Unit;
struct SpellEntry { uint32 Id=0; };
struct SpellTargets { Unit* target=nullptr; Unit* getUnitTarget(){return target;} };
struct Spell { SpellEntry const* m_spellInfo=nullptr; SpellTargets m_targets; };
struct Unit {
 ObjectGuid guid=0; uint32 mapId=532;
 bool combat=true, immune=false, allowed=true, nativeAllowed=true, emissionAllowed=true;
 virtual ~Unit()=default;
 bool IsInCombat(){return combat;}
 bool HasFlag(int,int){return immune;}
 ObjectGuid GetObjectGuid(){return guid;}
};
struct Map {std::map<ObjectGuid,Unit*> units;
 Unit* GetUnit(ObjectGuid guid){auto it=units.find(guid);return it==units.end()?nullptr:it->second;}};
struct Group {ObjectGuid skull=0;bool playerSet=false;
 bool IsPlayerTargetIcon(int icon){return icon==7&&playerSet;}};
struct Player:Unit {
 Group* group=nullptr;Map* map=nullptr;Unit* victim=nullptr;ObjectGuid selection=0;
 bool busy=false;int cls=CLASS_MAGE;int interrupted=0,stops=0,attacks=0;
 Group* GetGroup(){return group;} Map* GetMap(){return map;}
 Unit* GetVictim(){return victim;}
 void InterruptNonMeleeSpells(bool){++interrupted;busy=false;}
 void MeleeAttackStop(Unit*){++stops;}
 bool Attack(Unit* target,bool){victim=target;++attacks;return true;}
 void SetSelectionGuid(ObjectGuid guid){selection=guid;}
 bool IsNonMeleeSpellCasted(bool,bool,bool){return busy;}
 Spell* GetCurrentSpell(int){return nullptr;}
 bool IsFriend(Unit*){return false;}
};
template<class T> struct Value {T value{};void Set(T v){value=v;}T Get(){return value;}};
struct Context {Value<ObjectGuid> current;
 template<class T> Value<T>* GetValue(std::string name){return name=="current target"?&current:nullptr;}};
struct PlayerbotAI {Player* bot;Context context;
 Player* GetBot(){return bot;} Context* GetAiObjectContext(){return &context;}};
struct BotMem {};
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;};
struct CastEvent {std::string spell;Unit* target;};
std::vector<CastEvent> nativeChecks,emissions,reaches;
bool threatHeld=false,reachAllowed=false;int threatChecks=0;
struct Facade {SpellEntry spell{100};SpellEntry const* LookupSpellInfo(uint32 id){return id?&spell:nullptr;}}sServerFacade;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 100;}
int GetSpellCastTime(SpellEntry const*,Player*){return 1000;}
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const*,Unit*){return 10000;}
struct PossibleAttackTargetsValue {static bool AllowsTarget(Unit* target,Player* bot){
 return target&&target->allowed&&target->mapId==bot->mapId;}};
struct AttackAction {static bool WaitingForTankThreat(PlayerbotAI*,Player*,Unit*){
 ++threatChecks;return threatHeld;}};
namespace encountertactics {
// Resolve the skull through the explicit group/map fixture. Source filtering is
// intentionally left to the two extracted production functions under test.
Unit* ManualFocus(Player* bot){return bot->group?bot->map->GetUnit(bot->group->skull):nullptr;}
}
namespace wizardofoz {
struct Fight {bool active=false;Unit* straw=nullptr;Unit* lion=nullptr;} fight;
Player* assignedFire=nullptr;
Fight Inspect(Player* bot){auto result=fight;result.active=result.active&&bot->mapId==532;return result;}
Player* FireOwner(Player*){return assignedFire;}
bool ControlLion(Player*,Fight const&){return false;}
Player* FearOwner(Player*){return nullptr;}
char const* FireSpell(Player* bot){switch(bot->cls){
 case CLASS_MAGE:return "scorch";case CLASS_WARLOCK:return "searing pain";
 case CLASS_SHAMAN:return "flame shock";default:return nullptr;}}
}
// Explicit engine admission: immune, forbidden and native-rejected targets do
// not emit. This fixture does not claim to execute Spell::CheckCast or the DBC.
bool TryCast(PlayerbotAI*,BotMem*,Snapshot&,char const* spell,Unit* target){
 nativeChecks.push_back({spell,target});
 if(target->immune||!target->allowed||!target->nativeAllowed)return false;
 if(!target->emissionAllowed)return false;
 emissions.push_back({spell,target});return true;
}
bool ReachWizardOfOzSpell(PlayerbotAI*,Unit* target,char const* spell){
 reaches.push_back({spell,target});return reachAllowed;
}
// ACTUAL_PRODUCTION_FUNCTIONS
int checks=0,failures=0;
void check(bool okay,std::string const& name){++checks;if(!okay){++failures;std::cerr<<"FAIL "<<name<<"\n";}}
struct Fixture {
 Player bot,otherOwner;Unit straw,other;Group group;Map map;PlayerbotAI ai;BotMem mem;
 Fixture():ai{&bot,{}}{
  bot.guid=1;straw.guid=10;other.guid=20;otherOwner.guid=2;
  map.units={{10,&straw},{20,&other}};bot.map=&map;bot.group=&group;bot.victim=&other;
  wizardofoz::fight={true,&straw,nullptr};wizardofoz::assignedFire=&bot;
  nativeChecks.clear();emissions.clear();reaches.clear();threatHeld=false;reachAllowed=false;threatChecks=0;
 }
 void skull(Unit* target,bool human){group.skull=target?target->guid:0;group.playerSet=human;}
 bool focus(){return WizardOfOzFireFocus(&ai);}
 bool fire(){return TryWizardOfOzSpells(&ai,&mem);}
 bool selected(Unit* target){return bot.victim==target&&bot.selection==target->guid&&ai.context.current.value==target->guid;}
};
int main(){
 for(int cls:{CLASS_MAGE,CLASS_WARLOCK,CLASS_SHAMAN}){
  std::string const role=cls==CLASS_MAGE?"mage":cls==CLASS_WARLOCK?"warlock":"shaman";
  std::string const spell=cls==CLASS_MAGE?"scorch":cls==CLASS_WARLOCK?"searing pain":"flame shock";
  {Fixture f;f.bot.cls=cls;f.skull(&f.other,false);
   check(f.focus()&&f.selected(&f.straw),role+" automatic skull on another actor cannot redirect assigned fire target");
   check(f.bot.interrupted==1&&f.bot.stops==1&&f.bot.attacks==1,role+" changes victim through production interrupt/attack path");
   check(f.fire()&&emissions.size()==1&&emissions[0].target==&f.straw&&emissions[0].spell==spell,
    role+" automatic skull and target path agree on straw fire spell");
   check(nativeChecks.size()==1&&nativeChecks[0].target==&f.straw&&threatChecks==1&&reaches.empty(),role+" preserves threat and native admission gates");}
  {Fixture f;f.bot.cls=cls;f.skull(&f.other,true);
   check(f.focus()&&f.selected(&f.other),role+" player skull on another actor overrides fire focus");
   check(!f.fire()&&nativeChecks.empty()&&emissions.empty()&&reaches.empty(),role+" player skull on another actor suppresses straw fire");}
  for(int marking:{0,1,2}){Fixture f;f.bot.cls=cls;
   if(marking)f.skull(&f.straw,marking==2);
   check(f.focus()&&f.selected(&f.straw),role+" absent/automatic/player straw mark keeps straw target "+std::to_string(marking));
   check(f.fire()&&emissions.size()==1&&emissions[0].target==&f.straw&&emissions[0].spell==spell,
    role+" absent/automatic/player straw mark keeps fire spell "+std::to_string(marking));}
 }
 {Fixture f;f.bot.victim=&f.straw;
  check(f.focus()&&f.selected(&f.straw)&&!f.bot.interrupted&&!f.bot.stops&&!f.bot.attacks,"same victim does not restart attack");}
 for(int gate:{0,1,2,3,4,5}){Fixture f;f.skull(&f.other,false);
  std::string gateName;
  switch(gate){
   case 0:gateName="non-owner";wizardofoz::assignedFire=&f.otherOwner;break;
   case 1:gateName="inactive encounter";wizardofoz::fight.active=false;break;
   case 2:gateName="different map";f.bot.mapId=1;break;
   case 3:gateName="missing straw";wizardofoz::fight.straw=nullptr;break;
   case 4:gateName="straw not engaged";f.straw.combat=false;break;
   case 5:gateName="forbidden target";f.straw.allowed=false;break;
  }
  check(!f.focus()&&f.bot.victim==&f.other&&!f.bot.attacks&&!f.bot.interrupted,gateName+" cannot take over target");
  check(!f.fire()&&nativeChecks.empty()&&emissions.empty()&&reaches.empty(),gateName+" cannot attempt fire or movement");
 }
 {Fixture f;f.skull(&f.other,false);f.straw.immune=true;
  check(!f.focus()&&f.bot.victim==&f.other&&!f.bot.attacks,"immune straw cannot take over target");
  check(!f.fire()&&nativeChecks.size()==1&&emissions.empty(),"native admission rejects immune fire without emission");}
 {Fixture f;f.skull(&f.other,false);threatHeld=true;
  check(f.focus()&&f.selected(&f.straw),"assigned target selection remains independent of threat admission");
  check(!f.fire()&&threatChecks==1&&nativeChecks.empty()&&emissions.empty()&&reaches.empty(),"tank threat hold blocks native fire and approach");
  threatHeld=false;
  check(f.fire()&&threatChecks==2&&emissions.size()==1&&emissions[0].target==&f.straw,"fire resumes after tank threat gate opens");}
 {Fixture f;f.skull(&f.other,false);f.straw.nativeAllowed=false;
  check(f.focus()&&f.selected(&f.straw),"native rejection does not select automatic skull");
  check(!f.fire()&&nativeChecks.size()==1&&emissions.empty()&&reaches.size()==1&&reaches[0].target==&f.straw,"native rejection preserves no-emission and correct reach target");}
 {Fixture f;f.bot.busy=true;
  check(!f.fire()&&nativeChecks.empty()&&reaches.empty(),"existing non-melee cast blocks fire attempt");}
 {Fixture f;f.bot.cls=CLASS_WARRIOR;
  check(!f.fire()&&nativeChecks.empty()&&emissions.empty(),"missing assigned fire spell cannot emit");}
 {Fixture f;f.straw.nativeAllowed=false;reachAllowed=true;
  check(f.fire()&&emissions.empty()&&reaches.size()==1&&reaches[0].target==&f.straw,"out-of-range fixture follows assigned fire approach");}
 std::cout<<checks<<" Oz production-function checks, "<<failures<<" failures; explicit engine facts, not live encounter\n";
 return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source_path = args.source or module / 'playerbot/strategy/DpsFsm.cpp'
    source = source_path.read_text(encoding='utf-8-sig')
    markers = ['    static bool WizardOfOzFireFocus(', '    static bool TryWizardOfOzSpells(']
    focus_source = (source_path.parents[0].parent / 'EncounterTactics.cpp').read_text(encoding='utf-8-sig') if not args.source else source
    functions = [extract(focus_source if 'WizardOfOzFireFocus(' in marker else source, marker) for marker in markers]
    manifest = {'source': str(source_path), 'source_sha256': hashlib.sha256(source_path.read_bytes()).hexdigest(),
                'functions': [{'symbol': marker.strip(), 'sha256': hashlib.sha256(value.encode()).hexdigest()}
                              for marker, value in zip(markers, functions)]}
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='oz-fire-priority-'))
    output.mkdir(parents=True, exist_ok=True)
    cpp, binary = output / 'WizardOfOzFirePriorityTest.cpp', output / 'WizardOfOzFirePriorityTest'
    cpp.write_text(FIXTURE.replace('// ACTUAL_PRODUCTION_FUNCTIONS', '\n\n'.join(functions)), encoding='utf-8')
    (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
                            '-fsanitize=address,undefined', str(cpp), '-o', str(binary)],
                           capture_output=True, text=True, timeout=60)
    (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    (output / 'compile.exit').write_text(str(build.returncode) + '\n', encoding='utf-8')
    if build.returncode:
        print(build.stdout + build.stderr, end='')
        return build.returncode
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    (output / 'result.exit').write_text(str(result.returncode) + '\n', encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
