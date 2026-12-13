#!/usr/bin/env python3
"""Execute the production Gruul route gate with controlled native path results."""
import argparse,hashlib,json,subprocess,tempfile
from pathlib import Path
from TankPullOrdersTest import extract
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--output-dir',type=Path);args=ap.parse_args()
    root=Path(__file__).resolve().parents[1];source=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    shared=(root/'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig')
    shared_route='\n'.join(extract(shared, marker) for marker in (
        'bool OutsideHazards(', 'bool HazardChecksRoute(', 'bool IsGroundObstacle(',
        'static bool ClearsGroundObstacle(', 'bool HazardRouteSafe(', 'bool HazardPathSafe(',
        'bool UsesGroundObstacles(', 'static bool FindGroundRouteImpl(', 'bool FindGroundRoute('))
    shared_route=shared_route.replace('bool allowExit)', 'bool allowExit=true)')
    functions='namespace nightbane {bool MayCrossCharredEarth(Player*){return false;}bool RouteAllowed(Player*,Movement::PointsArray const&){return true;}}\nnamespace botmove {\nusing Point=G3D::Vector3;\n'+'''
bool RouteHazardBlocks(Player* p,hazard::Hazard const& h,float x,float y,float z){return hazard::HazardBlocks(p,h,x,y,z);}
'''+shared_route+'''
template<class Query>bool RouteAroundHazards(Player* bot,std::vector<hazard::Hazard> const& hazards,
    Movement::PointsArray& path,bool,Query const&){return HazardPathSafe(bot,hazards,path,false);}
}\n'''+ '\n'.join(extract(source,m) for m in ['bool Safe(','bool AssignedTank(','bool TankMeleePath(','bool Route('])
    code=Path(__file__).with_suffix('.in.cpp').read_text().replace('// INSERT_PRODUCTION',functions)
    code='#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+code
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-route-'));out.mkdir(parents=True,exist_ok=True)
    cases={'production':code,'negative_native':code.replace(' || !finder.IsPathExecutable()',''),
        'negative_hazard':code.replace(': !botmove::RouteAroundHazards(bot,state.hazards,path,false,query)', ': false'),
        'negative_full_route':code.replace('if(!shortStep && !complete)','if(!complete)'),
        'negative_native_obstacles':code.replace('bool const nativeObstacles=botmove::UsesGroundObstacles(bot,state.hazards)',
            'bool const nativeObstacles=false && botmove::UsesGroundObstacles(bot,state.hazards)'),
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
    receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),'scope':'Actual shared endpoint admission and Gruul Route; hazard predicate, native pathfinder, height and time are doubles. Shared movement continuation is covered by BotHazardPathTest.','results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2));print(json.dumps(receipt))
if __name__=='__main__':main()
