#!/usr/bin/env python3
"""Run the production common spread allocator with native services replaced by doubles."""
import argparse, hashlib, json, subprocess, tempfile
from pathlib import Path
from TankPullOrdersTest import extract

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir',type=Path)
    args=ap.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
    body=extract(source,'inline bool ApplyTacticalSpread(')
    template=Path(__file__).with_suffix('.in.cpp').read_text()
    code=template.replace('// INSERT_PRODUCTION',body)
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='tactical-spread-'))
    out.mkdir(parents=True,exist_ok=True)
    cases={
        'production':code,
        'negative_cohesion':code.replace('rule.subgroupRange > 0.0f','false'),
        'negative_nearest':code.replace('add(cx,cy,cz);','add(cx+8.1f,cy,cz);'),
        'negative_native_path':code.replace('if (!path.calculate(x,y,z) || (path.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))','if ((path.calculate(x,y,z), false))'),
    }
    results={}
    for name,content in cases.items():
        cpp=out/(name+'.cpp'); binary=out/name
        cpp.write_text(content)
        run=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(root),str(cpp),'-o',str(binary)],capture_output=True,text=True)
        if run.returncode: raise RuntimeError(run.stderr)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':(run.stdout+run.stderr).strip()}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),
        'scope':'Actual ApplyTacticalSpread and native lattice geometry. Terrain, pathfinder, LOS, range and hazards are deterministic doubles; not live mmaps.', 'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2))
    print(json.dumps(receipt))
if __name__=='__main__':main()
