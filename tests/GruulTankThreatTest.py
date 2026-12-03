#!/usr/bin/env python3
"""Run production Gruul threat/attack gates with explicit world/threat doubles.

Does not simulate native threat generation, MD charges, navigation or a fight.
Native attack/swing integration is checked from source, not executed here.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from MaulgarCombatPolicyTest import block


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-threat-'))
    out.mkdir(parents=True,exist_ok=True)
    manifest=[]
    def take(path,marker):
        body=block((root/path).read_text(encoding='utf-8-sig'),marker)
        manifest.append(dict(file=path,symbol=marker,sha256=hashlib.sha256(body.encode()).hexdigest()))
        return body
    source='playerbot/GruulStrategy.cpp'
    pieces={name:take(source,marker) for name,marker in {
        'ELIGIBLE':'bool Eligible(', 'SCOPE':'Key Scope(', 'RESOLVE':'Player* Resolve(',
        'FIND':'State* Find(', 'MAIN':'Player* Main(', 'OFF':'Player* Off(', 'THREAT':'bool ThreatHold('
    }.items()}
    for name,marker in {'CONTROLLER':'inline Player* Controller(', 'ATTACK':'inline bool AllowsAttack('}.items():
        pieces[name]=take('playerbot/TargetCastAdmission.h',marker)
    native=(root.parents[1]/'game/Entities/Unit.cpp').read_text(encoding='utf-8-sig')
    for marker in ('bool Unit::UpdateMeleeAttackingState(', 'bool Unit::Attack('):
        assert '!BotAttackGateProvider()(this, victim)' in block(native,marker), marker
    assert 'Unit::BotAttackGateProvider() = &ai::targetadmission::AllowsAttack;' in (root/'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    generated=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for name,body in pieces.items():
        generated=generated.replace('@'+name+'@',body)
    candidates={
        'production':generated,
        'negative_auto_attack_bypass':generated.replace('if(bot && gruul::ThreatHold(bot,target,gruulHold) && gruulHold)return false;', ''),
        'negative_md_exemption':generated.replace('if(actor==main && main)return true;', 'if(actor!=bot || (actor==main && main))return true;'),
        'negative_off_tank_owns_boss':generated.replace('hold=target->GetVictim()!=main || mt<=self*1.08f+200;', 'hold=mt<=self*1.08f+200;'),
    }
    results={}
    for name,code in candidates.items():
        cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(code,encoding='utf-8')
        build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
        (out/(name+'.compile.log')).write_text(build.stdout+build.stderr,encoding='utf-8')
        if build.returncode:raise RuntimeError(build.stderr[-6000:])
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]=dict(returncode=run.returncode,output=(run.stdout+run.stderr).strip())
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt=dict(passed=True,sources=manifest,native_wiring_source_checks=True,results=results)
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(passed=True,results=results)))


if __name__=='__main__':main()
