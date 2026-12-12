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
    parser.add_argument('--case',action='append',help='Run only named cases after a fixture-only correction')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    source=(root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    bodies='\n'.join(extract(source[source.index(marker,source.index(marker)+1):] if marker=='Point NormalPoint(' else source,marker) for marker in (
        'bool BindCenter(', 'float HurtfulClearance(', 'std::vector<hazard::Hazard> NormalHazards(', 'bool AcquiringMain(', 'void DriveMain(', 'bool NormalArrived(', 'bool NormalSectorAllowed(',
        'bool NormalRangeAllowed(', 'float NormalRadius(', 'Point OuterPoint(', 'Point NormalPoint(', 'std::vector<Point> NormalCandidates(',
        'void ReassignNearestMeleeSlots(', 'bool NormalEndpoint(', 'std::vector<Point> NormalOccupiedSeats(',
        'bool BuildNormalLayout(', 'bool NormalPositionAllowed(', 'bool NormalPositionActive(', 'bool OwnsFormation(', 'bool OwnsPosition('))
    drive_normal=extract(source,'void DriveNormal(')
    gate=extract(drive_normal,'if(!NormalPositionAllowed(bot,s))')
    assert ''.join(gate.split())=='if(!NormalPositionAllowed(bot,s)){release();return;}'
    assert 'if(!BuildNormalLayout' not in drive_normal
    assert 'formation::Separated(point,occupied,formation::MinimumSpacing*0.5f)' in drive_normal
    assert 'if(NormalArrived(bot,member,s))' in drive_normal
    assert 'botmove::EscapeFromHazards(bot,zones,s.escapeBudget,admits)' in extract(source,'bool EscapeDanger(')
    assert source.index('if(EscapeDanger(ai,boss,*s,*member))') < source.index('if(RecoverNavigation(ai,boss,*s,*member,now))')
    assert drive_normal.count('RouteAroundHazards(bot,zones,path,false,native)')==1
    retry_route=extract(drive_normal,'if(member.normalRetryAt)')
    assert 'movementplanning::Frame::Allowed()' in retry_route
    assert 's.members[s.normalCursor].role.member.guid!=bot->GetGUIDLow()' in retry_route
    assert drive_normal.index('s.normalSearchBudget.Available(worldTick)') < drive_normal.index(retry_route) < drive_normal.index('s.normalSearchBudget.Record(worldTick)') < drive_normal.index('auto const candidates=NormalCandidates(')
    assert 'WorldTimer::tickTime()' in drive_normal
    assert drive_normal.index('member.normalActive=botmove::Reserve(bot,MovementOwner::Seat);') < drive_normal.index('s.normalSearchBudget.Available(worldTick)')
    assert 'm.normalRetryAt=0;' in extract(source,'if(!pending)')
    assert 'Safe(bot,path,zones)' in drive_normal
    assert 'm.normalArrived && NormalArrived(p,m,s)' in extract(source,'void AuditState(')
    template=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
    terrain=(root/'playerbot/PartyPositionCoordinator.h').read_text(encoding='utf-8-sig')
    compute=extract(terrain,'inline bool Compute(Player* leader)')
    assert compute.index('if (!danger || ai::gruul::OwnsFormation(leader, danger))') < compute.index('ApplyTacticalSpread(')
    assert 'Plans().erase(groupId);' in extract(compute,'if (!danger || ai::gruul::OwnsFormation(leader, danger))')
    code=template.replace('// INSERT_TERRAIN',extract(terrain,'inline bool TerrainOK(')).replace('// INSERT_PRODUCTION',bodies)
    primary_plan=extract(source,'for(auto const& other:s.members)if(other.role.member.guid==primary->GetGUIDLow() && !other.role.human)')
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-position-'))
    out.mkdir(parents=True,exist_ok=True)
    cases={
        'production':code,
        'negative_hurtful_boundary':code.replace('<=HurtfulClearance(p,boss)', '<=0'),
        'negative_moving_melee_leeway':code.replace('GetCombinedCombatReach(p,true,MELEE_LEEWAY)', 'GetCombinedCombatReach(p,true,0)'),
        'negative_no_ranged_route_circle':code.replace('zones.push_back(zone);', ''),
        'negative_stale_off_anchor':code.replace('boss->GetPositionX()+7,boss->GetPositionY(),boss->GetPositionZ()', 's.center.x+7,s.center.y,s.center.z'),
        'negative_allow_other_off_slots':code.replace('std::hypot(point.x-(sight.x+7),point.y-sight.y)>formation::ArrivalTolerance','false'),
        'negative_off_seat_excluded':code.replace('return bot!=main && !Controlled(bot)', 'return bot!=main && bot!=Off(bot,s,main) && !Controlled(bot)'),

        'negative_premature_carry':code.replace('if(bot!=main || AcquiringMain(bot,boss,s))','if(false)'),
        'negative_melee_reacquire':code.replace(' && !carry.spline',''),
        'negative_threat_range_lock':code.replace('&& !carry.spline);', '&& !carry.spline && !carry.needsThreat);'),
        'negative_fixed_owner':code.replace(' && (s->scatter || NormalPositionActive(bot,*s))',''),
        'negative_carry_blocks_movement':code.replace('if(!NormalPositionAllowed(bot,s))return false;', 'if(!NormalPositionAllowed(bot,s) || bot->GetMap()->boss->IsMoving() || scatter::Distance(Position(bot->GetMap()->boss),s.center)>0.5f)return false;'),
        'negative_wrong_sector':code.replace('formation::OwnBearing(angle,member.sector,member.seatRank,member.seatCount)', 'true'),
        'negative_shared_party_angle':code.replace('formation::OwnBearing(angle,member.sector,member.seatRank,member.seatCount)', 'formation::SectorAt(angle)==member.sector'),
        'negative_prefer_inner_range':code.replace('{1.0f,0.9f,0.8f,0.7f,0.55f,0.4f}', '{0.7f,0.4f,0.55f,0.8f,0.9f,1.0f}'),
        'negative_ignore_occupied_seat':code.replace('occupied.push_back(other.role.human?Position(p):other.normalGoal.point);', ''),
        'negative_stale_arrival':code.replace('scatter::Distance(Position(bot),member.normalGoal.point)<=formation::ArrivalTolerance','true'),
        'negative_low_carry_priority':code.replace('MovementOwner::BossMechanic,member.carryAt','MovementOwner::Mechanic,member.carryAt'),
        'negative_missing_ground_projection':code.replace('if(partypos::TerrainOK(boss->GetMap(),center.z,center.x,center.y,center.z))return true;', 'return true;'),
        'negative_keep_stale_binding':code.replace('if(previous)previous->invalid=true;', ''),
        'negative_ignore_vertical_distance':code.replace('std::sqrt(x*x+y*y+z*z)', 'std::sqrt(x*x+y*y)'),
        'negative_ignore_live_range':code.replace('if(distance+0.5f>=partypos::UsableCombatCenterRange(p,boss,partypos::RoleOf(p,boss)))return false;', ''),
        'negative_ignore_live_los':code.replace('sight.x,sight.y,sight.z+1.5f,false))return false;', 's.center.x,s.center.y,s.center.z+1.5f,false))return false;'),
        'negative_opening_waits_for_boss':code.replace('boss && (member.inner || s.initialPositioned || s.scatter)?Position(boss):s.center', 'boss?Position(boss):s.center'),
        'negative_live_primary_radius':code.replace(primary_plan,''),
        'negative_recompute_failed_layout':code.replace('if(roster==s.failedLayout && (!s.layoutGroundFailedAt || now-s.layoutGroundFailedAt<10000))', 'if(false)'),
        'negative_never_retry_terrain':code.replace(' && (!s.layoutGroundFailedAt || now-s.layoutGroundFailedAt<10000)', ''),
    }
    results={}
    for name,body in cases.items():
        if args.case and name not in args.case:continue;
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
        'scope':'Production role range, personal bearings, seat reservations, melee reassignment, layout cache, boss carry and movement ownership. Map height, LOS, actors and movement executors are doubles.',
        'results':results}
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2),encoding='utf8')
    print(json.dumps(receipt))

if __name__=='__main__':main()
