#!/usr/bin/env python3
"""Run actual Gruul pre-combat guards and native MD support with controlled interfaces."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    path=root/'playerbot/GruulStrategy.cpp'
    source=path.read_text(encoding='utf-8-sig')
    tick=extract(source,'bool Tick(PlayerbotAI* ai)')
    start=tick.index('if(!boss || !boss->IsAlive())')
    end=tick.index('if(boss->IsInCombat() && !s->started)')
    guard=tick[start:end]
    assert tick.index('if(!boss->IsInCombat())return false;')<tick.index('Solve(')<tick.index('botmove::Reserve(')
    # The scatter branch returns before the normal MD support path. Ordinary
    # positioning now also returns through SupportThreat before that branch.
    assert 'if(s->scatter)\n        {\n            dpsfsm::SuspendOffense(bot);' in tick
    template=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    dps=(root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    generic=extract(dps,'static bool TryOpeningMisdirection(')
    generic_guard=generic[generic.index('if(gruul::OwnsMisdirection'):generic.index('if(maulgarmovement::Preparing')].replace('gruul::','')
    generated=template.replace('// INSERT_CAST',extract(source,'bool Cast(')).replace(
        '// INSERT_SUPPORT',extract(source,'bool SupportThreat(')).replace(
        '// INSERT_OWNS',extract(source,'bool OwnsPosition(')).replace(
        '// INSERT_MD_OWNER',extract(source,'bool OwnsMisdirection(')).replace(
        '// INSERT_GENERIC_GUARD',generic_guard).replace('// INSERT_GUARD',guard)
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-opening-'))
    out.mkdir(parents=True,exist_ok=True)
    results={}
    candidates={
        'production':generated,
        'negative_precombat_movement':generated.replace('if(!boss->IsInCombat())return false;',''),
        'negative_reset_during_native_encounter':generated.replace(' && !EncounterInProgress(bot)', ''),
        'negative_precombat_md':generated.replace('!boss->IsInCombat() || duty==','duty=='),
        'negative_md_before_movement':generated.replace('bot->IsMoving() || bot->IsNonMeleeSpellCasted(false) || !bot->HasSpell(34477)','!bot->HasSpell(34477)'),
        'negative_md_before_range':generated.replace('if(!ai->CanCastSpell(shot,boss,EFFECT_MASK_ALL,true,nullptr,false,false,false,&result))return false;',''),
    }
    for name,code in candidates.items():
        cpp=out/(name+'.cpp');binary=out/name
        cpp.write_text(code,encoding='utf-8')
        subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(cpp),'-o',str(binary)],check=True,capture_output=True)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':(run.stdout+run.stderr).strip()}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(receipt))


if __name__=='__main__':main()
