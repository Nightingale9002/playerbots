#!/usr/bin/env python3
"""Compile real AOE routing, point selection and unit/ground admission in WSL.

Spell area/target classification and native cast results are explicit facts.
IgnoreUtilityMaskTest separately exercises both full native admission gates.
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

CASES = r'''
int main(){
 spellIds["blizzard"]=701;spellIds["arcane explosion"]=700;
 for(auto const& e:spellIds)spellBook[e.second]={e.second};
 spellBook[200].area=true;spellBook[200].requireTarget=true;
 for(uint32 id:{201U,700U,701U}){spellBook[id].area=true;spellBook[id].requireTarget=false;}
 {Fixture f;f.bot.distance=5;f.a.ignore=128;f.b.ignore=32;f.s.ignore=64;
  auto counts=MeasureSnapshotCounts(&f.bot,&f.a,world,true);
  check(counts.pack10==3&&counts.pack30==3&&counts.eng10==3&&counts.eng30==3,
   "AOE ignore leaves ordinary pack and engaged diagnostics unchanged");
  check(counts.aoe10==2&&counts.aoe30==2,"real snapshot scan excludes only AOE-masked creature from both radii");
  f.s.engaged=false;counts=MeasureSnapshotCounts(&f.bot,&f.a,world,true);
  check(counts.aoe10==1&&counts.aoe30==1,"engaged-only requirement and AOE-ignore count apply independently");
  counts=MeasureSnapshotCounts(&f.bot,&f.a,world,false);
  check(counts.aoe10==2&&counts.aoe30==2,"disabling engaged requirement still excludes AOE-masked targets");
  f.a.ignore=f.b.ignore=f.s.ignore=128;counts=MeasureSnapshotCounts(&f.bot,&f.a,world,false);
  check(!counts.aoe10&&!counts.aoe30&&counts.pack30==3,"all masked snapshot retains pack size with zero strategy count");
  akilzon::enemies={&f.a,&f.b,&f.s};
  check(GauntletAoeCount(&f.bot)==0,"gauntlet strategy excludes masked creatures");
  f.b.ignore=32;f.s.ignore=64;
  check(GauntletAoeCount(&f.bot)==2,"gauntlet quantity excludes AOE bit without conflating other ignore flags");}
 {Fixture f;f.a.ignore=128;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(200)==std::vector<ObjectGuid>{20},
   "ordinary unit AOE may cast at masked first center when measured strategy count qualifies");
  check(f.bot.victim==&f.s&&!f.mem.failUntil.count(200),"masked center keeps victim and ordinary cast admission");}
 {Fixture f;f.a.ignore=f.b.ignore=f.s.ignore=128;
  f.a.areaCount=f.b.areaCount=f.s.areaCount=0;
  check(f.run()==DamageLayerResult::Single&&!count("native",200)&&f.bot.victim==&f.s,
   "zero measured strategy targets leaves the ordinary single-target layer available");}
 {Fixture f;f.bot.cls=CLASS_MAGE;f.a.ignore=128;
  check(f.run()==DamageLayerResult::Acted&&nativeTargets(701)==std::vector<ObjectGuid>{20},
   "ordinary ground AOE may explicitly choose masked first center");}
 {Fixture f;f.bot.cls=CLASS_MAGE;f.a.ignore=f.b.ignore=f.s.ignore=128;
  f.a.areaCount=f.b.areaCount=f.s.areaCount=0;
  check(f.run()==DamageLayerResult::Single&&!count("native",701),"zero measured ground AOE strategy count leaves single-target layer available");}
 {Fixture f;f.bot.cls=CLASS_MAGE;f.s.ignore=128;
  f.a.distance=f.b.distance=f.s.distance=5;
  check(f.run()==DamageLayerResult::Acted&&count("native",700)==1,
   "masked planning victim does not suppress ordinary self-centered arcane explosion");}
 for(int helper=0;helper<2;++helper){Fixture f;f.a.ignore=128;Snapshot s;BuildSnapshot(&f.ai,&f.mem,s,&f.a);s.aoeLayer=true;
  auto explicitCenter=[&](){return helper?CastIdAt(&f.ai,&f.mem,s,201,20,0,0,&f.a)
    :TryCastAt(&f.ai,&f.mem,s,"ground",20,0,0,&f.a);};
  auto fixedPoint=[&](){return helper?CastIdAt(&f.ai,&f.mem,s,201,20,0,0)
    :TryCastAt(&f.ai,&f.mem,s,"ground",20,0,0);};
  check(explicitCenter()&&count("native",201)==1&&!f.mem.failUntil.count(201),"explicit masked ground center reaches native admission");
  f.next();
  check(fixedPoint()&&count("native",201)==1,"independent fixed ground point still casts with masked collateral nearby");}
 {Fixture f;f.a.ignore=128;SpellEntry ground{701};ground.area=true;ground.requireTarget=false;ground.Targets=TARGET_FLAG_DEST_LOCATION;
  check(CanStartDamageArea(&f.bot,&ground,&f.a)&&proofX==std::vector<float>{f.a.x},"destination fallback may choose masked unit coordinates");
  proofX.clear();
  AiSetValue<WorldLocation>(&f.ai.context,"aoe position",WorldLocation(1,90,91,92,0));
  check(CanStartDamageArea(&f.bot,&ground,&f.a)&&proofX==std::vector<float>{90},"valid independent aoe position bypasses masked placeholder");
  proofX.clear();AiSetValue<WorldLocation>(&f.ai.context,"aoe position",WorldLocation());ground.Targets=0;
  check(CanStartDamageArea(&f.bot,&ground,&f.a)&&proofX==std::vector<float>{f.bot.x},"self or source area origin is not replaced by masked victim");
  proofX.clear();check(CanStartDamageArea(&f.bot,&ground,nullptr)&&proofX==std::vector<float>{f.bot.x},"missing unit placeholder keeps caster-centered origin");}
 {Fixture f;f.a.x=10;f.b.x=12;f.s.x=13;f.a.ignore=f.s.ignore=128;
  AiSetValue<std::list<ObjectGuid>>(&f.ai.context,"possible attack targets",{20,21,30});
  AoeCountValue countValue{&f.bot};AoePositionValue pointValue{&f.bot};
  check(AoeCountValue::FindMaxDensity(&f.bot,100,true).size()==1&&countValue.Calculate()==1,
   "ground-position density and strategy count both exclude masked neighbors");
  auto point=pointValue.Calculate();check(point.valid&&point.coord_x==12,
   "masked neighbors do not shift the counted cluster bounds");
  f.b.ignore=128;
  check(AoeCountValue::FindMaxDensity(&f.bot,100,true).empty()&&!pointValue.Calculate().valid,
   "zero counted neighbors provide no strategic ground cluster");
  check(countValue.Calculate()==0&&AoeCountValue::FindMaxDensity(&f.bot).empty(),
   "all masked units contribute zero strategy targets for self or source AOE");
  f.a.ignore=32;f.b.ignore=64;f.s.ignore=128|32|64;
  check(countValue.Calculate()==2,"only AOE bit removes a creature from the count, including combined masks");
  f.a.ignore=f.b.ignore=f.s.ignore=0;
  check(countValue.Calculate()==3,"unmasked strategy count retains original behavior");}
 {Fixture f;f.a.x=1;f.b.x=-5;f.s.x=7;f.a.ignore=128;
  AiSetValue<std::list<ObjectGuid>>(&f.ai.context,"possible attack targets",{20,21,30});
  auto group=AoeCountValue::FindMaxDensity(&f.bot,2);
  check(group==std::list<ObjectGuid>({21,30}),"only masked candidate center in range still connects two counted neighbors without counting itself");
  AoePositionValue pointValue{&f.bot};auto point=pointValue.Calculate();
  check(point.valid&&point.coord_x==1,"ground point may be exactly the masked creature position");}
 {Fixture f;f.a.x=10;f.b.x=12;f.s.x=14;
  std::vector<Unit> masked(5);std::list<ObjectGuid> units={20,21,30};
  for(size_t i=0;i<masked.size();++i){auto& u=masked[i];u.guid=80+i;u.x=80;u.ignore=128;
   worldMap.units[u.guid]=&u;units.push_back(u.guid);}
  AiSetValue<std::list<ObjectGuid>>(&f.ai.context,"possible attack targets",units);
  AoeCountValue countValue{&f.bot};AoePositionValue pointValue{&f.bot};auto point=pointValue.Calculate();
  check(countValue.Calculate()==3&&AoeCountValue::FindMaxDensity(&f.bot,100,true).size()==3,
   "larger remote masked pack cannot outrank the counted three-target cluster");
  check(point.valid&&point.coord_x==12,"remote masked pack cannot steal ground position from the counted cluster");}
 std::cout<<checks<<" ignore AOE routing/ground/density production checks, "<<failures
  <<" failures; explicit native facts, not live combat\n";return failures?1:0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    parser.add_argument('--aoe-source', type=Path, help='AoeValues.cpp override for negative controls')
    parser.add_argument('--admission-source', type=Path, help='TargetCastAdmission.h override for negative controls')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    helpers = runpy.run_path(str(root / 'tests/CombatDecisionLayersTest.py'), run_name='fixture_import')
    block, fixture = helpers['block'], helpers['FIXTURE'].split('int main(){', 1)[0]
    source = (args.source or root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    aoe = (args.aoe_source or root / 'playerbot/strategy/values/AoeValues.cpp').read_text(encoding='utf-8-sig')
    manifest = []

    def take(text, path, marker):
        value = block(text, marker)
        manifest.append({'file': path, 'symbol': marker, 'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    def read_take(path, marker):
        return take((root / path).read_text(encoding='utf-8-sig'), path, marker)

    def change(before, after):
        nonlocal fixture
        if fixture.count(before) != 1:
            raise ValueError('Shared fixture boundary changed: ' + before)
        fixture = fixture.replace(before, after, 1)

    change('bool channel=false;', 'bool channel=false,area=false,requireTarget=true,positive=false;\n'
           ' uint32 Targets=0,EffectChainTarget[3]{},EffectImplicitTargetA[3]{};')
    change('bool IsPositiveSpell(SpellEntry const*,Player*,Unit*){return false;}',
           'bool IsPositiveSpell(SpellEntry const* s,Player*,Unit*){return s->positive;}')
    change('enum class TickResult {Decline,Acted,Hold};', 'enum class TickResult {Decline,Acted,Hold};\n'
           'struct WorldLocation {bool valid=false;float coord_x=0,coord_y=0,coord_z=0;WorldLocation()=default;'
           'WorldLocation(uint32,float x,float y,float z,float):valid(true),coord_x(x),coord_y(y),coord_z(z){}};')
    change('virtual ~Unit()=default;', 'bool friendly=false;bool IsFriend(Unit* u){return u==this||u->friendly;}virtual ~Unit()=default;')
    change('struct Player:Unit {', 'struct Player:Unit {PlayerbotAI* attachedAi=nullptr;PlayerbotAI* GetPlayerbotAI(){return attachedAi;}'
           'void UpdateAllowedPositionZ(float,float,float&){}')
    change('PlayerbotAI(Player* b):bot(b){}', 'PlayerbotAI(Player* b):bot(b){bot->attachedAi=this;}')
    change('return ai::targetpolicy::IgnoreMode(u->ignore);',
           'return u?ai::targetpolicy::IgnoreMode(u->ignore):ai::targetpolicy::IgnoreMode::None;')
    change('T Get(){return value;}', 'T Get(){return value;}operator T()const{return value;}')
    change('struct Facade {', 'struct Facade {float GetDistance2d(Unit* a,Unit* b){return std::abs(a->x-b->x);}'
           'bool IsDistanceLessOrEqualThan(float a,float b){return a<=b;}')
    change('struct Config {float contactDistance=5;}', 'struct Config {float contactDistance=5,aoeRadius=5;}')
    change('namespace bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*){return true;}}',
           'namespace bossburst {bool AllowCast(Player*,SpellEntry const*,void*,Unit*);}')
    change('namespace curator {Unit* FocusTarget(Player* bot){return bot->GetVictim();}bool BurnPhase(Player*,Unit*){return burnPhase;}}',
           'namespace ai::curator {Unit* FocusTarget(Player* bot){return bot->GetVictim();}bool BurnPhase(Player*,Unit*){return burnPhase;}}')
    change('struct AttackAction {static bool WaitingForTankThreat',
           'struct AttackAction {static bool IsDamageArea(SpellEntry const* spell){return spell->area;}'
           'static bool WaitingForTankThreat')
    change('#include "playerbot/TargetRulePolicy.h"', '#include "playerbot/TargetRulePolicy.h"\n'
           'using namespace ai;\n')
    enums = '\n'.join(read_take('../../game/Spells/SpellTargetDefines.h', marker) + ';'
                      for marker in ['enum SpellTarget\n', 'enum SpellCastTargetFlags'])
    change('struct Unit;struct Player;', enums + '\nconstexpr int CONTACT_DISTANCE=0;\nstruct Unit;struct Player;')
    fsm = 'playerbot/strategy/DpsFsm.cpp'
    change('// ACTUAL_DOT_PROFILES', read_take('playerbot/strategy/DpsProfiles.h',
           '            inline DotProfile const* DotProfileOf('))
    casts = '\n'.join(take(source, fsm, marker) for marker in [
        '    bool CastChecked(', '    bool TryCast(', '    bool TryCastAt(', '    bool CastIdAt(',
        '    int AoeCount10(', '    int AoeCount30(', '    size_t GauntletAoeCount(',
        '    static bool MultiDotSpread(', '    bool WarlockMultiCorruption(', '    bool ShadowMultiDot('])
    primary = take((args.admission_source or root / 'playerbot/TargetCastAdmission.h').read_text(encoding='utf-8-sig'),
                   'playerbot/TargetCastAdmission.h', '    inline bool AllowsAoePrimary(')
    admission = 'bool IsSpellRequireTarget(SpellEntry const* s){return s->requireTarget;}\n'
    admission += 'namespace ai::targetadmission {bool IsManualOpening(Player*,Unit*,SpellEntry const*,Unit*){return false;}\n' + primary + '\n}\n'
    admission += 'namespace ai::bossburst {bool AllowCast(Player* b,SpellEntry const* s,void*,Unit* t){return targetadmission::AllowsAoePrimary(b,s,t);}}\n'
    layer_geometry_stub = ('float AoeRadiusForSpec(Player*,BotMem*,bool,float f){return f;}\n'
        'bool AoeUsesTargetCenter(PlayerbotAI*,Player*,BotMem*,bool){return false;}\n')

    layers = layer_geometry_stub + '\n'.join(take(source, fsm, marker) + (';' if 'enum class' in marker else '') for marker in [
        '    static bool TryRotationAoe(', '    static bool SpecHasMultiDot(', '    static bool TryMultiDotLayer(',
        '    static Unit* PrioritySingleTarget(',
        '    static int SlowCoverage(', '    static uint32 RankOneSpellId(',
        '    static bool TryUtilitySlow(',
        '    static bool TryThreatAllowedAoe(',
        '    static Unit* SelectSingleDamageTarget(', '    static bool SelectSingleDamageLayer(',
        '    static bool TickCrowdControl(', '    static bool TickControlLayer(PlayerbotAI* ai, BotMem* m)\n    {',
        '    enum class DamageLayerResult', '    static DamageLayerResult TryDamageLayers('])
    ranking = read_take('playerbot/strategy/values/LeastHpTargetValue.h', '    class FindDpsThreatTargetStrategy') + ';'
    fixture = fixture.replace('// ACTUAL_DAMAGE_FAILURES', 'struct DamageSpellFailures {};')
    fixture = fixture.replace('// ACTUAL_CASTS_AND_GUARDS',
        'void RecordDamageSpellFailure(Snapshot&, Unit*, SpellEntry const*, SpellCastResult) {}\n// ACTUAL_CASTS_AND_GUARDS')
    fixture = fixture.replace('// ACTUAL_LAYERS',
        'bool SkipImmuneDamageTarget(Player*, BotMem*, Unit*) { return false; }\n// ACTUAL_LAYERS')
    fixture = fixture.replace('// ACTUAL_RANKING', ranking).replace('// ACTUAL_CASTS_AND_GUARDS', admission + casts).replace('// ACTUAL_LAYERS', layers)
    extra = r'''
bool DungeonFrostNovaAllowed(Player*,SpellEntry const*){return true;}
struct WaitForAttackStrategy {static bool ShouldWait(PlayerbotAI*,SpellEntry const*,Unit*,bool){return false;}};
bool EmergencyNovaPressure(Player*,SpellEntry const*){return false;}
BotMem* Mem(uint32){static BotMem m;return &m;}
bool WarlockSeedThreatSafe(PlayerbotAI*,BotMem*,Snapshot&){return true;}
std::vector<float> proofX;
bool FsmAreaCanAffect(Player*,SpellEntry const*,float x,float,float,bool=true,Unit*=nullptr,bool=false){proofX.push_back(x);return true;}
struct AoeCountValue {Player* bot;static std::list<ObjectGuid> FindMaxDensity(Player*,float=100,bool=false);uint8 Calculate();};
struct AoePositionValue {Player* bot;WorldLocation Calculate();};
'''.replace('Unit*=nullptr', 'Unit* = nullptr')
    extra += take(source, fsm, '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, Unit* target)')
    for marker in ['std::list<ObjectGuid> AoeCountValue::FindMaxDensity(',
                   'WorldLocation AoePositionValue::Calculate(', 'uint8 AoeCountValue::Calculate(']:
        extra += '\n' + take(aoe, 'playerbot/strategy/values/AoeValues.cpp', marker)
    snapshot = block(source, '    void BuildSnapshot(')
    snapshot_loop = take(snapshot, fsm, '            for (Unit* u : nearUnits)')
    extra += r'''
bool IsEngagedHostile(Unit* unit){return unit->engaged;}
struct StrategyCounts {int pack10,pack30,eng10,eng30,aoe10,aoe30;};
StrategyCounts MeasureSnapshotCounts(Player* bot,Unit* center30,std::vector<Unit*> const& nearUnits,bool engagedOnly){
 Unit* const center10=bot;float const radius10=10,radius30=30;
 int pack10=0,pack30=0,eng10=0,eng30=0,aoe10=0,aoe30=0;
''' + snapshot_loop + r'''
 return {pack10,pack30,eng10,eng30,aoe10,aoe30};
}
'''
    with tempfile.TemporaryDirectory(prefix='ignore-aoe-admission-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'ignore_aoe_admission.cpp', output / 'ignore_aoe_admission'
        cpp.write_text(fixture + extra + CASES, encoding='utf-8')
        (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
        build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
            '-fsanitize=address,undefined', '-I' + str(root), str(cpp), '-o', str(binary)],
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
