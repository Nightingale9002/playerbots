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
using uint8=uint8_t;using uint32=uint32_t;using int32=int32_t;
enum { EFFECT_MASK_ALL=7,MAX_EFFECT_INDEX=3,MECHANIC_BANISH=1,
 SPELL_EFFECT_APPLY_AURA=1,SPELL_EFFECT_INTERRUPT_CAST=2,SPELL_EFFECT_ATTACK_ME=3,SPELL_EFFECT_DAMAGE=4,
 SPELL_AURA_MOD_CONFUSE=1,SPELL_AURA_MOD_FEAR,SPELL_AURA_MOD_STUN,SPELL_AURA_MOD_CHARM,
 SPELL_AURA_MOD_POSSESS,SPELL_AURA_MOD_SILENCE,SPELL_AURA_MOD_PACIFY_SILENCE,SPELL_AURA_MOD_ROOT,SPELL_AURA_MOD_TAUNT,
 SPELL_STATE_CASTING=1,SPELL_STATE_CHANNELING=2,SPELL_STATE_FINISHED=3 };
enum CurrentSpellTypes {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL};
using SpellEffectIndex=int;
struct ObjectGuid {int id=0;ObjectGuid(int id=0):id(id){}bool operator==(ObjectGuid o)const{return id==o.id;}bool operator!=(ObjectGuid o)const{return id!=o.id;}};
struct SpellEntry {uint32 Id=1,Mechanic=0;int Effect[3]={},EffectMechanic[3]={},EffectApplyAuraName[3]={};bool positive=false;};
struct Spell {SpellEntry const* m_spellInfo=nullptr;uint32 remaining=1000;int state=SPELL_STATE_CASTING;
 struct Targets{ObjectGuid guid;ObjectGuid getUnitTargetGuid(){return guid;}}m_targets;
 Spell(SpellEntry const* info,uint32 ms):m_spellInfo(info),remaining(ms){}
 uint32 GetCastedTime(){return remaining;}int getState(){return state;}};
struct Unit {int guid=1,map=1,rank=3;float distance=10;bool alive=true,world=true,hostile=true,los=true,interruptible=true,controlled=false,rooted=false;
 Spell* casts[2]={};virtual ~Unit()=default;
 bool IsAlive(){return alive;}bool IsInWorld(){return world;}bool IsInMap(Unit* u){return map==u->map;}
 ObjectGuid GetObjectGuid(){return guid;}int GetMapId(){return map;}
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
bool IsAuraApplyEffect(SpellEntry const* s,int i){return s->Effect[i]==SPELL_EFFECT_APPLY_AURA;}
bool IsPositiveEffect(SpellEntry const* s,int,Unit*,Unit*){return s->positive;}
bool IsSpellEffectDamage(SpellEntry const& s,int i){return s.Effect[i]==SPELL_EFFECT_DAMAGE;}
template<class T>struct Value {T v{};T Get(){return v;}};
struct Context {std::map<std::string,std::any> values;template<class T>Value<T>*GetValue(std::string key){
 if(!values.count(key))values[key]=Value<T>{};return &std::any_cast<Value<T>&>(values.at(key));}};
struct PlayerbotAI {Player* bot;Context context;Player*GetBot(){return bot;}Context*GetAiObjectContext(){return &context;}
 std::map<int,Unit*> units;Unit*GetUnit(ObjectGuid g){return units.count(g.id)?units[g.id]:nullptr;}
 bool IsSafe(Unit* u){return !u->hostile;}};
struct Facade {bool IsHostileTo(Unit* u,Unit*){return u->hostile;}float GetDistance2d(Unit*,Unit* u){return u->distance;}}sServerFacade;
struct Config {float sightDistance=60;}sPlayerbotAIConfig;
struct PossibleAttackTargetsValue {static int PriorityRankOf(Unit* u){return u?u->rank:0;}static void ObservePriorityCast(Unit*,uint32){}};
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
namespace encountertactics {bool timing=true;bool InterruptAllowed(Unit*){return timing;}}
int checks=0,failures=0;
void check(bool result,char const* description){++checks;if(!result){++failures;std::cerr<<"FAIL "<<description<<'\n';}}
'''

production = '\n'.join(line for line in read('playerbot/PartyControl.h').splitlines()
                       if not line.startswith(('#include', '#pragma')))
production += '\nnamespace encountertactics {\n' + block(read('playerbot/EncounterTactics.h'),
    '    inline bool InterruptPriorityAllowed(') + '\n}\n'
target = read('playerbot/strategy/values/TargetValue.cpp')
production += '\n' + '\n'.join(block(target, marker) for marker in [
    '    static bool IsEnemyCastingCandidate(', '    static void ObservePriorityCastOf(',
    'ObjectGuid EnemyCastingTargetValue::Calculate()'])
admission = read('playerbot/TargetCastAdmission.h')
classification = admission[admission.index('        bool hostile = false'):admission.index('        // Clear native phoenixes')]
production += '\nnamespace partycontrol=ai::partycontrol;\nbool Admitted(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target,uint8 mask=EFFECT_MASK_ALL,bool direct=true){\n'
production += classification + '\n(void)taunt;(void)damage;(void)disruption;return true;\n}\n'
driver = r'''
int main(){
 Player bot,mage;bot.guid=1;mage.guid=2;Group group;GroupReference one{&bot,nullptr},two{&mage,nullptr};
 one.following=&two;group.first=&one;bot.group=mage.group=&group;
 Unit three,four,five,ordinary;three.guid=3;three.rank=3;four.guid=4;four.rank=4;five.guid=5;five.rank=5;ordinary.guid=6;
 SpellEntry heal;heal.Id=100;Spell healing{&heal,2000},damageCast{&heal,2000};
 three.casts[0]=&damageCast;four.casts[0]=&healing;five.casts[0]=&healing;ordinary.casts[0]=&damageCast;
 SpellEntry kick;kick.Effect[0]=SPELL_EFFECT_INTERRUPT_CAST;
 SpellEntry earth=kick;earth.Effect[1]=SPELL_EFFECT_DAMAGE;
 SpellEntry sheep;sheep.Effect[0]=SPELL_EFFECT_APPLY_AURA;sheep.EffectApplyAuraName[0]=SPELL_AURA_MOD_CONFUSE;
 SpellEntry root=sheep;root.EffectApplyAuraName[0]=SPELL_AURA_MOD_ROOT;
 SpellEntry fire;fire.Effect[0]=SPELL_EFFECT_DAMAGE;
 PlayerbotAI ai{&bot,{},{}};ai.units={{3,&three},{4,&four},{5,&five},{6,&ordinary}};
 EnemyCastingTargetValue value{&ai,true,""};
 for(int rank=0;rank<=5;++rank){ordinary.rank=rank;nearby={&ordinary};
  check(encountertactics::InterruptPriorityAllowed(&ordinary)==(rank>=3),"interrupt ranks restricted to 3/4/5");
  check((value.Calculate()==ordinary.GetObjectGuid())==(rank>=3),"selector applies rank restriction");
  check(Admitted(&bot,&bot,&earth,&ordinary)==(rank>=3),"native Earth Shock applies rank restriction");
 }
 ordinary.rank=2;check(Admitted(&bot,&bot,&fire,&ordinary),"normal damage remains allowed on low rank");
 ordinary.rank=4;ordinary.casts[0]=nullptr;check(!Admitted(&bot,&bot,&earth,&ordinary),"Earth Shock cannot be used as idle damage filler");
 ordinary.casts[0]=&damageCast;
 ordinary.interruptible=false;check(!Admitted(&bot,&bot,&earth,&ordinary),"Earth Shock is not spent as damage on an uninterruptible cast");ordinary.interruptible=true;
 ai.context.GetValue<ObjectGuid>("current target")->v=3;three.distance=1;four.distance=20;five.distance=25;nearby={&three,&four,&five};
 check(value.Calculate()==five.GetObjectGuid(),"priority 5 caster outranks current output target");
 five.interruptible=false;check(value.Calculate()==four.GetObjectGuid(),"noninterruptible 5 does not hide 4");five.interruptible=true;
 encountertactics::timing=false;check(value.Calculate()==ObjectGuid{},"encounter interrupt timing still applies");encountertactics::timing=true;
 value.qualifier="spellid::200";check(value.Calculate()==ObjectGuid{},"explicit spell filter retained");value.qualifier.clear();
 Spell polymorph{&sheep,1000};polymorph.m_targets.guid=five.GetObjectGuid();mage.casts[0]=&polymorph;
 check(ai::partycontrol::Pending(&bot,&bot,&five,ai::partycontrol::StopsCast),"native teammate CC cast reserves its target");
 check(value.Calculate()==four.GetObjectGuid(),"pending CC target skipped for next dangerous caster");
 check(!Admitted(&bot,&bot,&kick,&five),"second interrupt does not overlap timely control");
 check(!Admitted(&bot,&bot,&sheep,&five),"second hard control does not overlap timely control");
 check(Admitted(&mage,&mage,&sheep,&five),"actor's own cast is not blocked during native emission");
 polymorph.remaining=2500;
 check(Admitted(&bot,&bot,&kick,&five),"CC arriving after enemy cast cannot reserve immediate interrupt");
 polymorph.remaining=1000;polymorph.state=SPELL_STATE_FINISHED;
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
 std::cout<<checks<<" interrupt/coordination checks, "<<failures<<" failures\n";return failures?1:0;
}
'''
cpp, exe = out / 'fixture.cpp', out / 'fixture'
cpp.write_text(stub + production + driver, encoding='utf-8')
build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
    '-Wno-misleading-indentation', '-Wno-unused-parameter', '-fsanitize=address,undefined',
    '-fno-pie', '-no-pie', str(cpp), '-o', str(exe)], capture_output=True, text=True)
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
