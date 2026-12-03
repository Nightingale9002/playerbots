#!/usr/bin/env python3
"""Execute the production Gruul route gate with controlled native path results."""
import argparse,hashlib,json,subprocess,tempfile
from pathlib import Path
from TankPullOrdersTest import extract
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
    root=Path(__file__).resolve().parents[1];source=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    functions='\n'.join(extract(source,m) for m in ['bool Inside(','bool Safe(','bool Route('])
    code=Path(__file__).with_suffix('.in.cpp').read_text().replace('// INSERT_PRODUCTION',functions)
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-route-'));out.mkdir(parents=True,exist_ok=True)
    cases={'production':code,'negative_native':code.replace(' || !finder.IsPathExecutable()',''),
        'negative_hazard':code.replace('if(!Safe(path,state.hazards,bot->GetCombatReach()))','if(false)'),
        'negative_full_route':code.replace('if(!shortStep && !finder.IsPathComplete())','if(!finder.IsPathComplete())'),
        'negative_repair_rejection':code.replace('++pathCount;++state.paths;',
            'if(repair)--state.repairsLeft;++pathCount;++state.paths;')}
    results={}
    for name,content in cases.items():
        cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(content)
        build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(root),str(cpp),'-o',str(binary)],capture_output=True,text=True)
        if build.returncode:raise RuntimeError(build.stderr)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':(run.stdout+run.stderr).strip()}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'scope':'Actual Inside/Safe/Route; native pathfinder, height and time are doubles, not live mmaps.','results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
if __name__=='__main__':main()
