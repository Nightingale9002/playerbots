#!/usr/bin/env python3
"""Extract real Illhoof/ordinary AOE routing; run with local WSL g++.

Snapshot counts, native spell admission and Jan'alai area casting are explicit
fixture inputs. These checks do not measure live combat or engine admission.
"""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from CombatDecisionLayersTest import block as extract

CASES = r'''
void pack(Fixture& f,unsigned n){
 f.bot.map=f.a.map=f.b.map=f.s.map=532;f.s.entry=15688;f.a.entry=f.b.entry=17267;
 f.s.x=22;f.a.areaCount=f.b.areaCount=f.s.areaCount=int(n);
 world={&f.s};if(n>=2)world.push_back(&f.a);if(n>=3)world.push_back(&f.b);
 // 肥血包：价值模型要求"预计能跳 >=2 跳"，否则多目标会正确地拒绝铺 DoT。
 f.s.health=f.a.health=f.b.health=100000;
}
int main(){
 // Spell identifiers here are fixture-only, not DBC assertions.
 spellIds["seed of corruption"]=600;spellIds["rain of fire"]=601;
 for(auto const& e:spellIds)spellBook[e.second]={e.second};
 // fixture 事实：腐蚀 = 3 秒一跳 / 18 秒 / 每跳 60。
 spellBook[300].duration=18000;spellBook[300].EffectApplyAuraName[0]=SPELL_AURA_PERIODIC_DAMAGE;
 spellBook[300].EffectBasePoints[0]=60;spellBook[300].EffectAmplitude[0]=3000;
 {Fixture f;check(AoEPack(&f.mem)==3,"real ordinary AOE default is three");}
 {size_t count=0;auto rules=spread::CombatRules(count);bool found=false;
  for(size_t i=0;i<count;++i)if(rules[i].mapId==532&&rules[i].entry==15688)
   found=rules[i].priorityAdd==17248;
  check(found,"real Illhoof policy keeps chains priority");}
 for(int cls:{CLASS_WARLOCK,CLASS_SHAMAN}){
  Fixture f;pack(f,3);f.bot.cls=cls;uint32 const spell=cls==CLASS_WARLOCK?600:200;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted
   &&nativeTargets(spell)==std::vector<ObjectGuid>{20},
   "forced Illhoof focus uses ordinary three-target center for seed and chain lightning");
  check(f.bot.victim==&f.s&&f.bot.selected==30
   &&f.ai.context.GetValue<ObjectGuid>("current target")->Get()==30
   &&!count("star-check")&&!count("cc-select")&&!count("single-scan"),
   "ordinary AOE preserves assigned boss focus and control duties");
  f.next();pack(f,2);
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single
   &&!count("native",spell)&&f.bot.victim==&f.s,
   "same memory drops immediately from three targets to single at two");
  f.next();pack(f,3);
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted&&count("native",spell)==1,
   "three targets restart immediately without old nine/five hysteresis");
 }
 {Fixture f;pack(f,2);f.bot.cls=CLASS_WARLOCK;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single
   &&!count("native",600)&&!count("native",601),"fresh two-target seed pack stays single");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;f.s.entry=17261;nightbane::active=true;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted
   &&nativeTargets(600)==std::vector<ObjectGuid>{20}&&f.mem.aoeLayerChecked,
   "native Nightbane skeleton forced focus reaches the shared three-target AOE layer");
  check(f.bot.victim==&f.s&&!count("cc-select")&&!count("single-scan"),
   "Nightbane AOE keeps assigned skeleton focus and encounter control ownership");
  f.next();nightbane::active=false;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single&&!count("aoe-scan"),
   "matching skeleton entry without an active Nightbane cannot borrow the exception");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;f.a.nativeBySpell[600]=SPELL_FAILED_BAD_TARGETS;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted
   &&nativeTargets(600)==std::vector<ObjectGuid>({20,21})&&!count("native",601),
   "refused seed center tries next ordinary center without rain");
  check(!f.mem.failUntil.count(600),"first seed refusal cannot poison other centers");trace("second-center");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;
  f.a.nativeBySpell[600]=f.b.nativeBySpell[600]=f.s.nativeBySpell[600]=SPELL_FAILED_BAD_TARGETS;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single
   &&nativeTargets(600)==std::vector<ObjectGuid>({20,21,30})&&!count("emit")
   &&!count("native",601),"all refused seed centers return to assigned single focus without rain");
  trace("seed-refused");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;f.s.entry=17248;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single
   &&f.bot.victim==&f.s&&!count("aoe-scan")&&!count("native",600),
   "forced chains focus takes single before ordinary AOE scan");
  f.next();check(!TryThreatAllowedAoe(&f.ai,&f.mem)&&!count("native",600),
   "ordinary helper also protects chains when called directly");}
 for(auto mapEntry:{std::pair<uint32,uint32>{532,15691},{568,23578},{530,15688}}){
  Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;
  f.bot.map=f.a.map=f.b.map=f.s.map=mapEntry.first;f.s.entry=mapEntry.second;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single
   &&!count("aoe-scan")&&!count("native",600),"other boss or map cannot borrow Illhoof ordinary exception");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;f.ai.aoe=false;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Single&&!count("native",600),
   "ordinary AOE strategy gate still applies under boss focus");}
 {Fixture f;pack(f,2);f.bot.cls=CLASS_WARLOCK;f.mem.spec=Spec::Affliction;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted
   &&count("native",300)==1&&!count("native",600),"ordinary Affliction two-target corruption rule is preserved");}
 {Fixture f;pack(f,3);f.bot.cls=CLASS_WARLOCK;Snapshot s;BuildSnapshot(&f.ai,&f.mem,s);
  check(!TryEncounterAddAoe(&f.ai,&f.mem,s)&&!count("native")&&!count("special-area"),
   "Illhoof has no encounter-specific AOE dispatch");}
 {Fixture f;pack(f,1);f.s.entry=NPC_HATCHLING;janalai::active=true;encounterAoe=true;
  check(TryDamageLayers(&f.ai,&f.mem,true)==DamageLayerResult::Acted
   &&count("special-area")==1&&!count("aoe-scan"),
   "real Janalai dispatch reaches dedicated area helper with one hatchling");}
 std::cout<<checks<<" Illhoof ordinary-AOE production checks, "<<failures
  <<" failures; explicit snapshot/native facts, not live combat\n";
 return failures?1:0;
}
'''


def generate(module, source, policy):
    helpers = runpy.run_path(str(module / 'tests/CombatDecisionLayersTest.py'), run_name='fixture_import')
    block, fixture = helpers['block'], helpers['FIXTURE'].split('int main(){', 1)[0]
    manifest = []

    def take(text, path, marker):
        value = block(text, marker)
        manifest.append({'file': path, 'symbol': marker, 'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    def change(before, after):
        nonlocal fixture
        if fixture.count(before) != 1:
            raise ValueError('Fixture boundary changed: ' + before)
        fixture = fixture.replace(before, after, 1)

    fsm = 'playerbot/strategy/DpsFsm.cpp'
    change('// ACTUAL_DOT_PROFILES', take((module / 'playerbot/strategy/DpsProfiles.h').read_text(encoding='utf-8-sig'),
           'playerbot/strategy/DpsProfiles.h', '            inline DotProfile const* DotProfileOf('))
    change('int AoEPack(BotMem*){return 3;}', take(source, fsm, '    int   AoEPack(BotMem* m)'))
    change('struct BotMem {Spec', 'struct BotMem {ObjectGuid wlSeedTarget=0;Spec')
    change('bool aoeLayer=false,singleTargetOnly=false,moving=false,multiReady=false;',
           'bool casting=false,gcd=false,aoeLayer=false,singleTargetOnly=false,moving=false,multiReady=false;')
    change('std::map<uint32,SpellCastResult> nativeBySpell;',
           'std::map<uint32,SpellCastResult> nativeBySpell; bool GetSpellAuraHolder(uint32,ObjectGuid){return false;}')
    change('static void RecordSpellCast(ObjectGuid,uint32){}',
           'static void RecordSpellCast(ObjectGuid,uint32){}\n'
           ' bool CanCastSpell(uint32 id,Unit* target,int){SpellCastResult result;'
           'return CanCastSpell(id,target,0,false,nullptr,false,false,false,&result);}')
    change('namespace janalai {bool active=false;bool ActiveInstance(Player*){return active;}}',
           'constexpr uint32 NPC_HATCHLING=23598;\nnamespace janalai {bool active=false;'
           'void* ActiveInstance(Player*){return active?reinterpret_cast<void*>(1):nullptr;}'
           'bool IsHatcher(Unit*){return false;}'
           'struct Tanks{Player* main;Player* adds;};Tanks AssignTanks(Player* bot){return {bot,nullptr};}}'
           '\nbool JanalaiDamageReady(Player*,Unit*){return true;}'
           '\nbool JanalaiAoeReady(Player*){return true;}')
    change('bool TryEncounterAddAoe(PlayerbotAI*,BotMem*,Snapshot& s){event("encounter-aoe",s.target);return encounterAoe;}',
           'static bool TryEncounterAddAoe(PlayerbotAI*,BotMem*,Snapshot&);')
    change('bool CastWarlockPackSeed(PlayerbotAI*,BotMem*,Snapshot&){return false;}',
           take(source, fsm, '    bool CastWarlockPackSeed(')
           + '\nbool TryCastSelf(PlayerbotAI* ai,BotMem* m,Snapshot& s,char const* spell){return TryCast(ai,m,s,spell,s.bot);}'
           '\nstatic bool TryJanalaiSeed(PlayerbotAI*,BotMem*,Snapshot&){return false;}'
           '\nstatic bool TryAreaRotation(PlayerbotAI*,BotMem*,Snapshot&,Unit* target){event("special-area",target);return encounterAoe;}')
    casts = '\n'.join(take(source, fsm, marker) for marker in [
        '    bool CastChecked(', '    bool TryCast(', '    bool TryCastAt(', '    bool CastIdAt(',
        '    int AoeCount10(', '    int AoeCount30(', '    size_t GauntletAoeCount(',
        '    static bool MultiDotSpread(', '    bool WarlockMultiCorruption(', '    bool ShadowMultiDot('])
    layer_geometry_stub = ('float AoeRadiusForSpec(Player*,BotMem*,bool,float f){return f;}\n'
        'bool AoeUsesTargetCenter(PlayerbotAI*,Player*,BotMem*,bool){return false;}\n')

    layers = layer_geometry_stub + '\n'.join(take(source, fsm, marker) + (';' if 'enum class' in marker else '') for marker in [
        '    static bool TryEncounterAddAoe(', '    static bool TryRotationAoe(', '    static bool SpecHasMultiDot(', '    static bool TryMultiDotLayer(',
        '    static Unit* PrioritySingleTarget(',
        '    static int SlowCoverage(', '    static uint32 RankOneSpellId(',
        '    static bool TryUtilitySlow(',
        '    static bool TryThreatAllowedAoe(',
        '    static Unit* SelectSingleDamageTarget(', '    static bool SelectSingleDamageLayer(',
        '    static bool TickCrowdControl(', '    static bool TickControlLayer(PlayerbotAI* ai, BotMem* m)\n    {',
        '    enum class DamageLayerResult', '    static DamageLayerResult TryDamageLayers('])
    rank_path = 'playerbot/strategy/values/LeastHpTargetValue.h'
    ranking = take((module / rank_path).read_text(encoding='utf-8-sig'), rank_path,
                   '    class FindDpsThreatTargetStrategy') + ';'
    policy_path = 'playerbot/EncounterSpreadPolicy.h'
    rule = take(policy, policy_path, '    struct CombatRule') + ';'
    rules = take(policy, policy_path, '    inline CombatRule const* CombatRules(')
    fixture = fixture.replace('// ACTUAL_DAMAGE_FAILURES', 'struct DamageSpellFailures {};')
    fixture = fixture.replace('// ACTUAL_CASTS_AND_GUARDS',
        'void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}\n// ACTUAL_CASTS_AND_GUARDS')
    fixture = fixture.replace('// ACTUAL_LAYERS',
        'bool SkipImmuneDamageTarget(Player*, BotMem*, Unit*) { return false; }\n// ACTUAL_LAYERS')
    fixture = fixture.replace('// ACTUAL_RANKING', ranking).replace('// ACTUAL_CASTS_AND_GUARDS', casts).replace('// ACTUAL_LAYERS', layers)
    fixture += '\n#include <optional>\nnamespace spread {struct Point{float x,y,z;};\n' + rule + '\n' + rules + '\n}\n'
    return fixture + CASES, manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    parser.add_argument('--policy', type=Path, help='Combat policy override for negative controls')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    policy = (args.policy or module / 'playerbot/EncounterSpreadPolicy.h').read_text(encoding='utf-8-sig')
    generated, manifest = generate(module, source, policy)
    with tempfile.TemporaryDirectory(prefix='illhoof-ordinary-aoe-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'IllhoofAoeTest.cpp', output / 'IllhoofAoeTest'
        cpp.write_text(generated, encoding='utf-8')
        (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
        build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
            '-fsanitize=address,undefined', '-I' + str(module), str(cpp), '-o', str(binary)],
            capture_output=True, text=True, timeout=60)
        (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr, end='')
            return build.returncode
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
        print(result.stdout + result.stderr, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
