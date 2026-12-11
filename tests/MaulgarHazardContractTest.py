#!/usr/bin/env python3
"""Join the production Maulgar hazard producer to the production shared aura gate."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from MaulgarCombatPolicyTest import block


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir',type=Path)
    args=ap.parse_args()
    root=Path(__file__).resolve().parents[1]
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='maulgar-hazard-contract-'))
    out.mkdir(parents=True,exist_ok=True)
    sources={
        'COMBAT_HAZARDS':block((root/'playerbot/encounters/maulgar/maulgar.cpp').read_text(encoding='utf-8-sig'),
                               'std::vector<Hazard> CombatHazards('),
        'DODGE_ROLES':block((root/'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig'),
                           '    uint8 EffectiveDodgeRoles('),
    }
    code=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for key,value in sources.items():code=code.replace('@'+key+'@',value)
    cases={'production':code,'negative_damage_as_aura':code.replace(
        'SpellHazard(boss,hazard::HazardKind::SelfAuraAoe,33238,',
        'SpellHazard(boss,hazard::HazardKind::SelfAuraAoe,33239,')}
    results={}
    for name,body in cases.items():
        assert name=='production' or body!=code
        cpp=out/(name+'.cpp');binary=out/name
        cpp.write_text(body,encoding='utf-8')
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                        '-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',
                        str(cpp),'-o',str(binary)],check=True)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':(run.stdout+run.stderr).strip()}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':{key:hashlib.sha256(value.encode()).hexdigest() for key,value in sources.items()},'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2),encoding='utf-8')
    print(json.dumps(receipt))


if __name__=='__main__':main()
