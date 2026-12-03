#!/usr/bin/env python3
"""Exercise production Gruul aggro/carry admission and native movement ownership."""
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
    source=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    bodies='\n'.join(extract(source,marker) for marker in (
        'bool BindCenter(', 'bool AcquiringMain(', 'void DriveMain(', 'bool NormalPositionActive(', 'bool OwnsPosition('))
    template=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
    terrain=(root/'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
    code=template.replace('// INSERT_TERRAIN',extract(terrain,'inline bool TerrainOK(')).replace('// INSERT_PRODUCTION',bodies)
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-position-'))
    out.mkdir(parents=True,exist_ok=True)
    cases={
        'production':code,
        'negative_premature_carry':code.replace('if(bot!=Main(bot,s) || AcquiringMain(bot,boss,s))','if(false)'),
        'negative_melee_reacquire':code.replace(' && !carry.spline',''),
        'negative_threat_range_lock':code.replace('&& !carry.spline);', '&& !carry.spline && !carry.needsThreat);'),
        'negative_fixed_owner':code.replace(' && (s->scatter || NormalPositionActive(bot,*s,boss))',''),
        'negative_low_carry_priority':code.replace('MovementOwner::BossMechanic,member.carryAt','MovementOwner::Mechanic,member.carryAt'),
        'negative_missing_ground_projection':code.replace('if(partypos::TerrainOK(boss->GetMap(),center.z,center.x,center.y,center.z))return true;', 'return true;'),
        'negative_keep_stale_binding':code.replace('if(previous)previous->invalid=true;', ''),
        'negative_ignore_vertical_distance':code.replace('std::sqrt(x*x+y*y+z*z)', 'std::sqrt(x*x+y*y)'),
    }
    results={}
    for name,body in cases.items():
        cpp=out/(name+'.cpp');binary=out/name
        cpp.write_text(body,encoding='utf8')
        command=['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',
            '-I'+str(root),'-I'+str(root.parents[1]),str(cpp),'-o',str(binary)]
        subprocess.run(command,check=True,capture_output=True)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':run.stdout+run.stderr}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),
        'scope':'Actual BindCenter, TerrainOK, AcquiringMain, DriveMain, NormalPositionActive, OwnsPosition bodies; native MovementOwnership and 3D gate. Map height return, boss driver/executors, live hazard cache and game objects are doubles; not a live map or encounter validation.',
        'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2),encoding='utf8')
    print(json.dumps(receipt))

if __name__=='__main__':main()
