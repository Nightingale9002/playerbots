#!/usr/bin/env python3
"""Exercise existing JumpTo/JumpAction and recovery admission with explicit world/navigation doubles."""
import argparse,json,subprocess,tempfile
from pathlib import Path
from TankPullOrdersTest import extract
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output-dir',type=Path);args=p.parse_args()
root=Path(__file__).resolve().parents[1];out=args.output_dir or Path(tempfile.mkdtemp(prefix='recovery-jump-'));out.mkdir(parents=True,exist_ok=True)
src=(root/'playerbot/strategy/actions/MovementActions.cpp').read_text(encoding='utf-8-sig')
code=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
for i,m in enumerate(['bool JumpAction::JumpTowards(', 'bool JumpAction::JumpToPoint(', 'bool JumpTo(Player* bot, float x,', 'bool TryRecoveryJump(']):code=code.replace('@NATIVE_'+str(i)+'@',extract(src,m))
gruul=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
code=code.replace('@RECOVER_NAVIGATION@',extract(gruul,'bool RecoverNavigation('))
cases={'production':code,'negative_ignore_hazard':code.replace('if (admits && !admits(preSetLanding ? dest : jumpLanding,path)) return false;',''),
 'negative_clear_after_jump':code.replace('if(jumped)\n            {','if(jumped)\n            { member.navigationFailed=false;'),
 'negative_ignore_native':code.replace('if(finder.calculate(', 'if(true || finder.calculate(')}

result={}
for name,body in cases.items():
 cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(body,encoding='utf8')
 r=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
 (out/(name+'.compile.log')).write_text(r.stdout+r.stderr)
 if r.returncode:raise RuntimeError(r.stderr)
 r=subprocess.run([str(binary)],capture_output=True,text=True);result[name]={'rc':r.returncode,'output':r.stdout+r.stderr}
 assert (r.returncode==0)==(name=='production'),result
receipt={'passed':True,'scope':'Actual JumpTo/JumpTowards and Gruul RecoverNavigation; world, jump landing and native path results doubled. Real map replay is separate.','cases':result}
(out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
