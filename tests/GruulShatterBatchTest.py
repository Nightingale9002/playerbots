#!/usr/bin/env python3
"""Run the actual Solve joint-proposal/admission/publication block with native-route doubles."""
import argparse,hashlib,json,subprocess,tempfile
from pathlib import Path

def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
 root=Path(__file__).resolve().parents[1];source=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
 start=source.index('// Reuse the refinement planner');end=source.index('s.geometry+=plan.pairs;',start)+len('s.geometry+=plan.pairs;')
 body=source[start:end]
 # Count local candidate generations without changing their decisions.
 body=body.replace('std::array<Point,6> points{};','++s.localJobs;std::array<Point,6> points{};')
 code=Path(__file__).with_suffix('.in.cpp').read_text().replace('// INSERT_PRODUCTION',body)
 out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-shatter-batch-'));out.mkdir(parents=True,exist_ok=True)
 cases={'production':code,
  'negative_native':code.replace('if(!Route(players[i],goal,s,distance,next,true))',
      'if((Route(players[i],goal,s,distance,next,true),false))'),
  'negative_projection':code.replace('batchGoals[batchSize++]=goal;','batchGoals[batchSize++]=members[i]->proposalPoint;'),
  'negative_shared_budget':code.replace(' && pathCount<4;++offset)',';++offset)'),
  'negative_budget_work':code.replace('s.repairsLeft && s.paths-pathsBefore<4 && pathCount<4','s.repairsLeft'),
  'negative_repeated_joint':code.replace('fresh.Propose(!s.jointMade)','fresh.Propose(true)'),
  'negative_finite_cursor':code.replace('unsigned candidate=members[i]->scatterCandidate++;',
      'unsigned candidate=members[i]->scatterCandidate;')}
 results={}
 for name,content in cases.items():
  if name!='production':assert content!=code,name
  cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(content)
  build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(root),'-I'+str(root/'tests'),str(cpp),'-o',str(binary)],capture_output=True,text=True)
  if build.returncode:raise RuntimeError(build.stderr)
  run=subprocess.run([str(binary)],capture_output=True,text=True)
  results[name]={'returncode':run.returncode,'output':(run.stdout+run.stderr).strip()}
  assert (run.returncode==0)==(name=='production'),(name,results[name])
 receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'scope':'Actual Solve proposal, native admission, subset call, local fallback and publication. Route/players/skills are doubles; not live mmaps.','results':results}
 (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
if __name__=='__main__':main()
