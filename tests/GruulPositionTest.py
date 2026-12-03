#!/usr/bin/env python3
"""Exercise production Gruul carry, planned endpoints and movement ownership."""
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
        'bool BindCenter(', 'bool AcquiringMain(', 'void DriveMain(', 'bool NormalSeparated(', 'bool NormalArrived(',
        'float NormalRadius(', 'Point NormalPoint(', 'bool Inside(', 'bool NormalEndpoint(',
        'bool NormalPositionAllowed(', 'bool NormalPositionActive(', 'bool OwnsPosition('))
    drive_normal=extract(source,'void DriveNormal(')
    gate=extract(drive_normal,'if(!NormalPositionAllowed(bot,s))')
    assert ''.join(gate.split())=='if(!NormalPositionAllowed(bot,s)){release();return;}'
    assert drive_normal.index('if(!BuildNormalLayout(bot,boss,s,now))return;')<drive_normal.index('Goal& goal=')
    assert '!NormalSeparated(p,point,s,false)' in extract(source,'bool NormalEndpoint(')
    assert 'bool const arrived=NormalArrived(bot,member,s);' in drive_normal
    assert 'member.normalArrived=arrived;return;' in drive_normal
    assert 'm.normalArrived && NormalArrived(p,m,s)' in extract(source,'void AuditState(')
    template=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
    terrain=(root/'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
    code=template.replace('// INSERT_TERRAIN',extract(terrain,'inline bool TerrainOK(')).replace('// INSERT_PRODUCTION',bodies)
    primary_plan=extract(source,'for(auto const& other:s.members)if(other.role.member.guid==primary->GetGUIDLow() && !other.role.human)')
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-position-'))
    out.mkdir(parents=True,exist_ok=True)
    cases={
        'production':code,
        'negative_premature_carry':code.replace('if(bot!=Main(bot,s) || AcquiringMain(bot,boss,s))','if(false)'),
        'negative_melee_reacquire':code.replace(' && !carry.spline',''),
        'negative_threat_range_lock':code.replace('&& !carry.spline);', '&& !carry.spline && !carry.needsThreat);'),
        'negative_fixed_owner':code.replace(' && (s->scatter || NormalPositionActive(bot,*s))',''),
        'negative_carry_blocks_movement':code.replace('if(!NormalPositionAllowed(bot,s))return false;', 'if(!NormalPositionAllowed(bot,s) || bot->GetMap()->boss->IsMoving() || scatter::Distance(Position(bot->GetMap()->boss),s.center)>0.5f)return false;'),
        'negative_missing_spacing':code.replace('return formation::Separated(point,references,formation::MinimumSpacing\n                +(actualPositions?0.0f:2*formation::ArrivalTolerance));', 'return true;'),
        'negative_no_arrival_slack':code.replace('2*formation::ArrivalTolerance','0.0f'),
        'negative_arrival_uses_reserved_positions':code.replace('references.push_back(actualPositions ||','references.push_back(false ||'),
        'negative_stale_arrival':code.replace('&& NormalSeparated(bot,Position(bot),s,true);',';'),
        'negative_low_carry_priority':code.replace('MovementOwner::BossMechanic,member.carryAt','MovementOwner::Mechanic,member.carryAt'),
        'negative_missing_ground_projection':code.replace('if(partypos::TerrainOK(boss->GetMap(),center.z,center.x,center.y,center.z))return true;', 'return true;'),
        'negative_keep_stale_binding':code.replace('if(previous)previous->invalid=true;', ''),
        'negative_ignore_vertical_distance':code.replace('std::sqrt(x*x+y*y+z*z)', 'std::sqrt(x*x+y*y)'),
        'negative_live_boss_range':code.replace('float const distance=scatter::Distance(point,s.center);', 'float const distance=scatter::Distance(point,Position(boss));'),
        'negative_live_boss_los':code.replace('s.center.x,s.center.y,s.center.z+1.5f,false))return false;', 'boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ()+1.5f,false))return false;'),
        'negative_unplanned_references':code.replace('other.normalPlanned?other.normalPlanPoint:Position(p)', 'Position(p)'),
        'negative_live_primary_radius':code.replace(primary_plan,''),
    }
    results={}
    for name,body in cases.items():
        if name!='production':assert body!=code,name
        cpp=out/(name+'.cpp');binary=out/name
        cpp.write_text(body,encoding='utf8')
        command=['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',
            '-I'+str(root),'-I'+str(root.parents[1]),str(cpp),'-o',str(binary)]
        build=subprocess.run(command,capture_output=True,text=True)
        (out/(name+'.compile.log')).write_text(build.stdout+build.stderr,encoding='utf8')
        if build.returncode:raise RuntimeError(build.stderr)
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]={'returncode':run.returncode,'output':run.stdout+run.stderr}
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt={'passed':True,'source_sha256':hashlib.sha256(source.encode()).hexdigest(),
        'scope':'Actual BindCenter, TerrainOK, AcquiringMain, DriveMain, NormalSeparated, NormalArrived, NormalRadius, NormalPoint, Inside, NormalEndpoint, NormalPositionAllowed, NormalPositionActive, OwnsPosition bodies; endpoint/arrival/audit/shared movement-gate source checks; native MovementOwnership, horizontal 8-yard separation and 3D carry distance. Map height/LOS returns, native role ranges, NormalCovered, boss driver/executors, common hazard cache and game objects are doubles; not a live map or encounter validation.',
        'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2),encoding='utf8')
    print(json.dumps(receipt))

if __name__=='__main__':main()
