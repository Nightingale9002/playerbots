#!/usr/bin/env python3
"""Run the production knockback return and native charge admission with doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir', type=Path)
a = p.parse_args()
root = Path(__file__).resolve().parents[1]
out = a.output_dir or Path(tempfile.mkdtemp(prefix='gruul-return-charge-'))
out.mkdir(parents=True, exist_ok=True)
source = (root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
tick = extract(source, 'bool Tick(PlayerbotAI* ai)')
native = extract(source, 'void NativeSpellLaunched(')
assert 'member.returnChargePending=std::find(s.duties.gruulTanks.begin()' in native
assert 'member.knockbackSeen=false;' in native
assert tick.index('member->knockbackSeen=true;') < tick.index('if(Controlled(bot))')
assert tick.index('if(member->skill)') < tick.index('if(Controlled(bot))')
assert tick.index('if(Controlled(bot))') < tick.index('if(BearReturnCharge(') < tick.index('generic-hazard-yield')
assert tick.index('if(BearReturnCharge(') < tick.index('DriveMain(ai,boss,*s,*member)')
code = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
code = '#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+code
for key, marker in [('CAST','bool Cast(PlayerbotAI* ai,'), ('GOAL','bool ChargeGoal('),
                    ('SKILL','bool SkillGoal('), ('RETURN','bool BearReturnCharge(')]:
    code = code.replace('@'+key+'@', extract(source, marker))
cases = {
    'production': code,
    'negative_require_threat': code.replace('Goal goal;\n#ifdef MANGOSBOT_TWO',
        'if(boss->victim==bot)return false;\n            Goal goal;\n#ifdef MANGOSBOT_TWO'),
    'negative_ignore_knockback': code.replace(' || !member.knockbackSeen', ''),
    'negative_cast_on_cooldown': code.replace(' || !p->IsSpellReady(id)', '').replace(' && bot->IsSpellReady(id)', ''),
    'negative_skip_policy': code.replace('&& ai->CanCastSpell(id,target,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result)', '')
        .replace('|| !ai->CanCastSpell(id,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result)', ''),
    'negative_abandon_native_failure': code.replace('if(!Cast(ai,goal.spell,boss))return false;',
        'member.returnChargePending=false;\n            if(!Cast(ai,goal.spell,boss))return false;'),
    'negative_ignore_route': code.replace('if(!Route(p,point,state,budget,candidate,false,seconds>=0))return false;', ''),
}
results = {}
for name, body in cases.items():
    if name != 'production': assert body != code, name
    cpp, binary = out/(name+'.cpp'), out/name
    cpp.write_text(body, encoding='utf8')
    build = subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',
        '-I'+str(root.parents[1]),str(cpp),'-o',str(binary)], capture_output=True,text=True)
    (out/(name+'.compile.log')).write_text(build.stdout+build.stderr,encoding='utf8')
    if build.returncode: raise RuntimeError(build.stderr)
    run = subprocess.run([str(binary)],capture_output=True,text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), (name,results[name])
receipt = dict(passed=True, results=results, scope='Production Cast/ChargeGoal/SkillGoal/BearReturnCharge plus phase and Tick wiring checks. World, spell admission, navigation and movement are explicit doubles; not a game test.')
(out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2),encoding='utf8')
print(json.dumps(receipt))
