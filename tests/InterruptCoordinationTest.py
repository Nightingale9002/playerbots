#!/usr/bin/env python3
"""Compile native-state party de-duplication and real interrupt selection/admission."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
out = args.output_dir or Path(tempfile.mkdtemp(prefix='interrupt-coordination-'))
out.mkdir(parents=True, exist_ok=True)


def read(path):
    return (root / path).read_text(encoding='utf-8-sig')


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


stub = r'''
#include <algorithm>
#include <any>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;
/* native spell enums */
constexpr uint32 SPELL_EFFECT_DAMAGE=SPELL_EFFECT_SCHOOL_DAMAGE;
enum { EFFECT_MASK_ALL=7,MAX_EFFECT_INDEX=3,
 SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3 };
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
using SpellEffectIndex=int;
struct ObjectGuid {int id=0;ObjectGuid(int id=0):id(id){}bool operator==(ObjectGuid o)const{return id==o.id;}bool operator!=(ObjectGuid o)const{return id!=o.id;}};
struct SpellEntry {uint32 Id=1,Mechanic=0;int Effect[3]={},EffectMechanic[3]={},EffectApplyAuraName[3]={};bool positive=false;};
struct SpellAuraHolder {SpellEntry const* info=nullptr;bool deleted=false;
 SpellEntry const* GetSpellProto()const{return info;}bool IsDeleted()const{return deleted;}};
struct Spell {SpellEntry const* m_spellInfo=nullptr;uint32 remaining=1000;int state=SPELL_STATE_CASTING;
 struct Targets{ObjectGuid guid;ObjectGuid getUnitTargetGuid(){return guid;}}m_targets;
 Spell(SpellEntry const* info,uint32 ms):m_spellInfo(info),remaining(ms){}
 uint32 GetCastedTime(){return remaining;}int getState(){return state;}};
struct Unit {int guid=1,map=1,instance=1,entry=1,rank=3;unsigned ignore=0;float distance=10;bool alive=true,world=true,hostile=true,los=true,interruptible=true,controlled=false,rooted=false,legacyControl=true;
 Spell* casts[2]={};std::map<int,SpellAuraHolder*> auras;virtual ~Unit()=default;
 auto const& GetSpellAuraHolderMap()const{return auras;}
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map&&instance==u->instance;}
 ObjectGuid GetObjectGuid(){return guid;}int GetMapId(){return map;}int GetInstanceId(){return instance;}int GetEntry(){return entry;}
 Spell* GetCurrentSpell(CurrentSpellTypes type){return casts[type];}
 bool IsCrowdControlled(){return controlled;}bool HasAuraType(int aura){return aura==SPELL_AURA_MOD_ROOT&&rooted;}
 bool IsNonMeleeSpellCasted(bool,bool=false,bool=false){for(auto p:casts)if(p&&p->state!=SPELL_STATE_FINISHED)return true;return false;}
 bool IsInterruptible(){return interruptible;}
};
struct Pet:Unit {};
struct Player;
struct GroupReference {Player* player=nullptr;GroupReference* following=nullptr;Player* getSource(){return player;}GroupReference* next(){return following;}};
struct Group {GroupReference* first=nullptr;GroupReference* GetFirstMember(){return first;}};
struct Player:Unit {Group* group=nullptr;Pet* pet=nullptr;Group* GetGroup(){return group;}Pet* GetPet(){return pet;}};
/* native spell helpers */
bool IsPositiveEffect(SpellEntry const* s,int,Unit*,Unit*){return s->positive;}
bool IsSpellEffectDamage(SpellEntry const& s,int i){return s.Effect[i]==SPELL_EFFECT_DAMAGE;}
template<class T>struct Value {T v{};T Get(){return v;}void Set(T value){v=value;}};
struct Context {std::map<std::string,std::any> values;template<class T>Value<T>*GetValue(std::string key,std::string qualifier=""){
 if(!qualifier.empty())key+=':'+qualifier;
 if(!values.count(key))values[key]=Value<T>{};return &std::any_cast<Value<T>&>(values.at(key));}};
struct PlayerbotAI {Player* bot;Context context;Player*GetBot(){return bot;}Context*GetAiObjectContext(){return &context;}
 std::map<int,Unit*> units;Unit*GetUnit(ObjectGuid g){return units.count(g.id)?units[g.id]:nullptr;}
 bool IsSafe(Unit* u){return u&&bot->IsInMap(u);}float GetRange(std::string){return 30;}
 bool IsInterruptableSpellCasting(Unit* u,std::string){return u->legacyControl;}};
struct Facade {bool IsHostileTo(Unit* u,Unit*){return u->hostile;}float GetDistance2d(Unit*,Unit* u){return u->distance;}}sServerFacade;
struct Config {float sightDistance=60;}sPlayerbotAIConfig;
struct PossibleAttackTargetsValue {static int PriorityRankOf(Unit* u){return u?u->rank:0;}static void ObservePriorityCast(Unit*,uint32){}
 static ai::targetpolicy::IgnoreMode IgnoreModeOf(Unit* u){return ai::targetpolicy::IgnoreMode(u->ignore);}};
namespace ai {using ::PossibleAttackTargetsValue;}
struct Qualified {static bool isValidNumberString(std::string s){return !s.empty()&&s.find_first_not_of("0123456789.")==std::string::npos;}
 static std::vector<std::string>getMultiQualifiers(std::string s,std::string delimiter){std::vector<std::string>result;
 size_t end;while((end=s.find(delimiter))!=std::string::npos){result.push_back(s.substr(0,end));s.erase(0,end+delimiter.size());}result.push_back(s);return result;}};
struct EnemyCastingTargetValue {PlayerbotAI* ai;bool interruptibleOnly=true;std::string qualifier;
 std::string getQualifier(){return qualifier;}ObjectGuid Calculate();};
using WorldObject=Unit;
std::list<Unit*> nearby;
namespace MaNGOS {struct AnyUnfriendlyUnitInObjectRangeCheck {Unit* bot;float range;AnyUnfriendlyUnitInObjectRangeCheck(Unit* b,float r):bot(b),range(r){}};
 template<class Check>struct UnitListSearcher{std::list<Unit*>& units;Check& check;UnitListSearcher(std::list<Unit*>& u,Check& c):units(u),check(c){}};}
struct Cell {template<class Search>static void VisitAllObjects(WorldObject const*,Search& s,float range){
 for(auto u:nearby)if(u->distance<=range&&u->hostile&&u->los)s.units.push_back(u);}};
namespace ai {namespace spread {
 struct TimingRule {int mapId,entry;uint32 spell,remainingMs;};
 std::vector<TimingRule> timingRules;
 TimingRule const* InterruptTimingRules(size_t& count){count=timingRules.size();return timingRules.data();}
} namespace interrupts {
 struct Decision{Unit* target=nullptr;uint32 spell=0;};Decision selected;int selectCalls=0;
 bool IsInterruptSpell(Player*,uint32 id){return id==200||id==700;}
 // This fixture exercises actual emission; planning scope is tested separately.
 bool IsPlanningProbe(Unit*,SpellEntry const*,Unit*){return false;}
 Decision Select(PlayerbotAI*){++selectCalls;return selected;}
}}
bool IsPositiveSpell(SpellEntry const* info){return info->positive;}
int legacyCalls=0;bool legacyActive=true;
struct SpellTrigger {PlayerbotAI* ai;Context* context;std::string spell;
 SpellTrigger(PlayerbotAI* actor,std::string name):ai(actor),context(actor->GetAiObjectContext()),spell(name){}
 virtual ~SpellTrigger()=default;virtual std::string getName(){return spell;}
 virtual Value<ObjectGuid>* GetTargetValue(){return context->GetValue<ObjectGuid>("current target");}
 virtual bool IsActive(){++legacyCalls;return legacyActive;}};
struct InterruptSpellTrigger:SpellTrigger {using SpellTrigger::SpellTrigger;bool IsActive()override;};
struct EnemyHealerTargetValue {PlayerbotAI* ai;Player* bot;std::string qualifier;ObjectGuid Calculate();};
int checks=0,failures=0;
void check(bool result,char const* description){++checks;if(!result){++failures;std::cerr<<"FAIL "<<description<<'\n';}}
'''

core = '../../game/'
stub = stub.replace('/* native spell enums */', '\n'.join(block(read(path), marker) + ';' for path, marker in [
    (core + 'Globals/SharedDefines.h', 'enum Mechanics'),
    (core + 'Spells/SpellAuraDefines.h', 'enum AuraType'),
    (core + 'Spells/SpellEffectDefines.h', 'enum SpellEffects')]))
stub = stub.replace('/* native spell helpers */', 'template<class T>\n' +
    block(read(core + 'Globals/FlagConvertibleEnum.h'), 'constexpr uint32 const convertEnumToFlag(T item)') + '\n' +
    block(read(core + 'Spells/SpellMgr.h'), 'inline uint32 GetSpellMechanicMask(') + '\n' +
    block(read(core + 'Spells/SpellMgr.h'), 'inline bool IsAuraApplyEffect('))

production = '\n'.join(line for line in read('playerbot/PartyControl.h').splitlines()
                       if not line.startswith(('#include', '#pragma')))
production += '\nnamespace encountertactics {\n' + '\n'.join(block(read('playerbot/EncounterTactics.h'),
    marker) for marker in ['    inline bool InterruptWindowOpen(', '    inline bool InterruptAllowed(']) + '\n}\n'
target = read('playerbot/strategy/values/TargetValue.cpp')
production += '\n' + '\n'.join(block(target, marker) for marker in [
    '    static bool IsEnemyCastingCandidate(', '    static void ObservePriorityCastOf(',
    'ObjectGuid EnemyCastingTargetValue::Calculate()'])
admission = read('playerbot/TargetCastAdmission.h')
classification = admission[admission.index('        bool hostile = false'):admission.index('        // Clear native phoenixes')]
production += '\nnamespace partycontrol=ai::partycontrol;\nnamespace interrupts=ai::interrupts;\nbool Admitted(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target,uint8 mask=EFFECT_MASK_ALL,bool direct=true){\n'
production += classification + '\n(void)taunt;(void)damage;(void)disruption;return true;\n}\n'
generic = read('playerbot/strategy/triggers/GenericTriggers.cpp')
production += '\n' + block(read('playerbot/strategy/triggers/GenericTriggers.h'),
    '    class InterruptEnemyHealerTrigger') + ';\n'
production += '\n'.join(block(generic, marker) for marker in [
    'bool InterruptSpellTrigger::IsActive()',
    'Value<ObjectGuid>* InterruptEnemyHealerTrigger::GetTargetValue()',
    'bool InterruptEnemyHealerTrigger::IsActive()'])
production += '\n' + block(read('playerbot/strategy/values/EnemyHealerTargetValue.cpp'),
    'ObjectGuid EnemyHealerTargetValue::Calculate()')
driver = r'''
int main(){
 Player bot,mage;bot.guid=1;mage.guid=2;Group group;GroupReference one{&bot,nullptr},two{&mage,nullptr};
 one.following=&two;group.first=&one;bot.group=mage.group=&group;
 Unit three,four,five,ordinary;three.guid=3;three.rank=3;four.guid=4;four.rank=4;five.guid=5;five.rank=5;ordinary.guid=6;
 SpellEntry heal;heal.Id=100;Spell healing{&heal,500},damageCast{&heal,500};
 three.casts[0]=&damageCast;four.casts[0]=&healing;five.casts[0]=&healing;ordinary.casts[0]=&damageCast;
 SpellEntry kick;kick.Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;
 SpellEntry earth=kick;earth.Effect[1]=SPELL_EFFECT_DAMAGE;
 SpellEntry sheep;sheep.Effect[0]=SPELL_EFFECT_APPLY_AURA;sheep.EffectApplyAuraName[0]=SPELL_AURA_MOD_CONFUSE;
 SpellEntry root=sheep;root.EffectApplyAuraName[0]=SPELL_AURA_MOD_ROOT;
 SpellEntry fire;fire.Effect[0]=SPELL_EFFECT_DAMAGE;
 PlayerbotAI ai{&bot,{},{}};ai.units={{3,&three},{4,&four},{5,&five},{6,&ordinary}};
 EnemyCastingTargetValue value{&ai,true,""};
 for(int rank=0;rank<=5;++rank){ordinary.rank=rank;nearby={&ordinary};
  check(encountertactics::InterruptWindowOpen(&ordinary),"all interrupt ranks allowed inside deadline");
  check(value.Calculate()==ordinary.GetObjectGuid(),"selector accepts rank 0 through 5");
  check(Admitted(&bot,&bot,&earth,&ordinary),"native Earth Shock accepts every rank inside deadline");
 }
 ordinary.rank=2;check(Admitted(&bot,&bot,&fire,&ordinary),"normal damage remains allowed on low rank");
 ordinary.rank=4;ordinary.casts[0]=nullptr;check(!Admitted(&bot,&bot,&earth,&ordinary),"Earth Shock cannot be used as idle damage filler");
 ordinary.casts[0]=&damageCast;
 ordinary.interruptible=false;check(!Admitted(&bot,&bot,&earth,&ordinary),"Earth Shock is not spent as damage on an uninterruptible cast");ordinary.interruptible=true;
 ai.context.GetValue<ObjectGuid>("current target")->v=3;three.distance=1;four.distance=20;five.distance=25;nearby={&three,&four,&five};
 check(value.Calculate()==five.GetObjectGuid(),"priority 5 caster outranks current output target");
 five.interruptible=false;check(value.Calculate()==four.GetObjectGuid(),"noninterruptible 5 does not hide 4");five.interruptible=true;
 ai::spread::timingRules={{1,1,100,1}};check(value.Calculate()==ObjectGuid{},"encounter interrupt timing still applies");ai::spread::timingRules.clear();
 nearby={&ordinary};ordinary.rank=2;ai.context.GetValue<ObjectGuid>("current target")->v=0;
 for(uint32 ms:{501u,500u,499u,0u}){
  damageCast.remaining=ms;bool due=ms>0;
  check(encountertactics::InterruptWindowOpen(&ordinary)==due,"native admission accepts the full positive cast timer");
  check((value.Calculate()==ordinary.GetObjectGuid())==due,"native candidate discovery covers full active cast");
  check(Admitted(&bot,&bot,&earth,&ordinary)==due,"native emission has no artificial 500ms hard gate");
  check(Admitted(&bot,&bot,&fire,&ordinary),"ordinary damage ignores interrupt deadline");
  check(Admitted(&bot,&bot,&sheep,&ordinary),"ordinary crowd control ignores interrupt deadline");
 }
 damageCast.remaining=500;ai::spread::timingRules={{1,1,100,300}};
 check(value.Calculate()==ObjectGuid{},"boss 300ms rule still constrains native candidate execution");
 damageCast.remaining=300;check(value.Calculate()==ordinary.GetObjectGuid(),"boss intersection opens at 300ms");
 damageCast.remaining=2000;damageCast.state=SPELL_STATE_CHANNELING;
 check(encountertactics::InterruptWindowOpen(&ordinary),"channel is eligible immediately before last 500ms");
 check(value.Calculate()==ObjectGuid{},"boss rule can still reject channel");
 ai::spread::timingRules.clear();check(value.Calculate()==ordinary.GetObjectGuid(),"unrestricted channel is eligible immediately");
 damageCast.state=SPELL_STATE_FINISHED;check(!encountertactics::InterruptWindowOpen(&ordinary),"finished native cast cannot open deadline");
 damageCast.state=SPELL_STATE_CASTING;damageCast.remaining=500;nearby={&three,&four,&five};
 ordinary.instance=2;nearby={&ordinary};check(value.Calculate()==ObjectGuid{},"same-map different-instance caster is unsafe");ordinary.instance=1;nearby={&three,&four,&five};
 SpellEntry stun;stun.Id=200;stun.Effect[0]=SPELL_EFFECT_APPLY_AURA;stun.EffectApplyAuraName[0]=SPELL_AURA_MOD_STUN;
 damageCast.remaining=501;check(Admitted(&bot,&bot,&stun,&ordinary),"registered instant stun admission covers the full active cast");
 check(Admitted(&bot,&bot,&sheep,&ordinary),"ordinary cast-time control is not delayed by stun deadline");
 damageCast.remaining=500;check(Admitted(&bot,&bot,&stun,&ordinary),"registered instant stun is admitted at cast deadline");
 ordinary.casts[0]=nullptr;check(Admitted(&bot,&bot,&stun,&ordinary),"ordinary idle-target stun keeps control use");ordinary.casts[0]=&damageCast;
 value.qualifier="spellid::200";check(value.Calculate()==ObjectGuid{},"explicit spell filter retained");value.qualifier.clear();
 Spell polymorph{&sheep,100};polymorph.m_targets.guid=five.GetObjectGuid();mage.casts[0]=&polymorph;
 check(ai::partycontrol::Pending(&bot,&bot,&five,ai::partycontrol::StopsCast),"native teammate CC cast reserves its target");
 check(value.Calculate()==four.GetObjectGuid(),"pending CC target skipped for next dangerous caster");
 check(!Admitted(&bot,&bot,&kick,&five),"second interrupt does not overlap timely control");
 check(!Admitted(&bot,&bot,&sheep,&five),"second hard control does not overlap timely control");
 check(Admitted(&mage,&mage,&sheep,&five),"actor's own cast is not blocked during native emission");
 polymorph.remaining=2500;
 check(Admitted(&bot,&bot,&kick,&five),"CC arriving after enemy cast cannot reserve immediate interrupt");
 polymorph.remaining=100;polymorph.state=SPELL_STATE_FINISHED;
 check(Admitted(&bot,&bot,&kick,&five),"cancelled or completed cast releases immediately without timeout");
 polymorph.state=SPELL_STATE_CASTING;polymorph.m_spellInfo=&fire;
 check(Admitted(&bot,&bot,&kick,&five),"ordinary teammate damage does not claim control target");
 polymorph.m_spellInfo=&root;check(Admitted(&bot,&bot,&kick,&five),"root does not reserve an interrupt");
 mage.casts[0]=nullptr;five.controlled=true;
 check(!Admitted(&bot,&bot,&sheep,&five),"already controlled target does not consume second control");
 five.controlled=false;five.rooted=true;check(!Admitted(&bot,&bot,&root,&five),"existing root is not duplicated");
 check(Admitted(&bot,&bot,&kick,&five),"rooted caster can still be interrupted");five.rooted=false;
 Pet pet;pet.guid=9;mage.pet=&pet;polymorph.m_spellInfo=&sheep;pet.casts[0]=&polymorph;
 check(!Admitted(&bot,&bot,&kick,&five),"pet control participates in party coordination");
 pet.world=false;check(Admitted(&bot,&bot,&kick,&five),"invalid pet does not reserve control");
 pet.world=true;pet.map=2;check(Admitted(&bot,&bot,&kick,&five),"different map pet does not reserve control");
 ai.context.GetValue<uint32>("spell id","kick")->v=700;
 ai.context.GetValue<uint32>("spell id","kick on enemy healer")->v=999;
 InterruptEnemyHealerTrigger healerTrigger{&ai,"kick"};
 ai::interrupts::selected={&five,700};legacyCalls=0;
 check(healerTrigger.IsActive(),"enemy-healer trigger resolves protected spell without display-name suffix");
 check(legacyCalls==0,"registered healer interrupt uses shared selection instead of legacy trigger");
 check(healerTrigger.GetTargetValue()->Get()==five.GetObjectGuid(),"shared healer trigger writes its action target value");
 check(ai.context.GetValue<ObjectGuid>("current target")->Get()==five.GetObjectGuid(),"shared healer trigger also writes current target");
 ai::interrupts::selected={&four,701};check(!healerTrigger.IsActive(),"healer trigger cannot execute another assigned spell");
 ai::interrupts::selected={nullptr,700};check(!healerTrigger.IsActive(),"healer trigger cannot execute without assigned target");
 ai::interrupts::selected={&five,700};EnemyHealerTargetValue healerValue{&ai,&bot,"kick"};
 ai.context.GetValue<ObjectGuid>("current target")->v=three.GetObjectGuid();
 check(healerValue.Calculate()==five.GetObjectGuid(),"action healer target lookup repeats same shared allocation despite current target");
 ai::interrupts::selected={&five,701};check(healerValue.Calculate()==ObjectGuid{},"healer value cannot return target assigned to another spell");
 ai.context.GetValue<uint32>("spell id","repentance")->v=702;
 InterruptEnemyHealerTrigger repentanceTrigger{&ai,"repentance"};int beforeSelect=ai::interrupts::selectCalls;
 legacyActive=true;check(repentanceTrigger.IsActive(),"unregistered ordinary control retains legacy trigger");
 check(ai::interrupts::selectCalls==beforeSelect&&legacyCalls==1,"ordinary control does not consume shared interrupt selection");
 EnemyHealerTargetValue repentanceValue{&ai,&bot,"repentance"};heal.positive=true;
 ai.context.GetValue<std::list<ObjectGuid>>("possible attack targets")->v={four.GetObjectGuid()};
 check(repentanceValue.Calculate()==four.GetObjectGuid(),"unregistered ordinary control retains positive enemy-healer lookup");
 four.legacyControl=false;check(repentanceValue.Calculate()==ObjectGuid{},"ordinary control keeps legacy suitability rejection");
 std::cout<<checks<<" interrupt/coordination checks, "<<failures<<" failures\n";return failures?1:0;
}
'''
cpp, exe = out / 'fixture.cpp', out / 'fixture'
cpp.write_text(stub + production + driver, encoding='utf-8')
build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
    '-Wno-misleading-indentation', '-Wno-unused-parameter', '-Wno-ignored-qualifiers', '-fsanitize=address,undefined',
    '-fno-pie', '-no-pie', '-I' + str(root), str(cpp), '-o', str(exe)], capture_output=True, text=True)
(out / 'compile.log').write_text(build.stdout + build.stderr)
if build.returncode:
    print(build.stderr)
    raise SystemExit(build.returncode)
run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=20)
(out / 'result.log').write_text(run.stdout + run.stderr)
print(run.stdout + run.stderr, end='')
if run.returncode:
    raise SystemExit(run.returncode)

fsm = read('playerbot/strategy/DpsFsm.cpp')
for marker in ['    bool TickShaman(', '    ai::dpsfsm::TickResult TickShamanFsm(']:
    rotation = block(fsm, marker)
    assert '"earth shock"' not in rotation, marker + ' still spends Earth Shock on damage'
    assert '"flame shock"' not in rotation, marker + ' still casts Flame Shock'
for name in ['EnhancementShamanStrategy.cpp', 'ElementalShamanStrategy.cpp']:
    strategy = read('playerbot/strategy/shaman/' + name)
    assert '"earth shock"' not in strategy
    assert 'new NextAction("flame shock"' not in strategy
legacy = read('playerbot/strategy/shaman/ShamanStrategy.cpp')
assert 'ACTION_NODE_A(earth_shock' not in legacy
assert legacy.count('"earth shock interrupt"') == 3
assert 'DebuffTrigger(ai, "flame shock")' in read('playerbot/strategy/shaman/ShamanTriggers.h')
print('Shaman wiring: both FSM rotations exclude Flame Shock, six normal strategies omit Flame Shock, three interrupt entries and no damage fallback verified')

print('Enemy healer compatibility: production trigger and target-value functions executed with explicit selection and legacy-control stubs')
