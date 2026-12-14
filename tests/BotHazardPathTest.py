#!/usr/bin/env python3
"""Exercise shared production obstacle planning and point-route continuation.

Map navigation, units and native spline execution are controlled doubles.
Query counts check that accepted movement does not plan again on every tick.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract


def production(root):
    source = (root / 'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig')
    functions = '\n'.join(extract(source, marker) for marker in [
        'bool HazardPathCache::Unchanged(', 'void HazardPathCache::Remember(',
        'bool RouteHazardBlocks(', 'bool OutsideHazards(', 'bool NativeHazardLeg(', 'Movement::PointsArray LocalHazardWaypoints(', 'Movement::PointsArray HazardWaypoints(',
        'bool HazardChecksRoute(', 'bool IsGroundObstacle(', 'static bool ClearsGroundObstacle(',
        'bool HazardRouteSafe(', 'bool HazardPathSafe(', 'bool UsesGroundObstacles(', 'static bool FindGroundRouteImpl(', 'bool FindGroundRoute(',
        'bool RouteAroundHazards(', 'HazardEscape EscapeFromHazardsImpl(',
        'bool PlanGroundRoute('])
    overloads = 'HazardEscape EscapeFromHazards('
    start = source.index(overloads)
    functions += '\n' + extract(source, overloads) + '\n' + extract(source[source.index(overloads, start + 1):], overloads)
    movement = (root / 'playerbot/EncounterPositioning.h').read_text(encoding='utf-8-sig')
    point = extract(movement, 'inline bool UnstuckStep(') + '\n' + extract(movement, 'inline bool MoveToPoint(')
    header = (root / 'playerbot/BotHazardPath.h').read_text()
    budget = (root / 'playerbot/BotHazardEscape.h').read_text()
    start = header.index('namespace ai::botmove')
    return header[start:] + budget[budget.index('namespace ai::botmove'):], functions, point


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir', type=Path)
    ap.add_argument('--production-only', action='store_true')
    args = ap.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='bot-hazard-path-'))
    out.mkdir(parents=True, exist_ok=True)
    header, functions, point = production(root)
    template = Path(__file__).with_suffix('.in.cpp').read_text()
    unstuck, point = point.split('\ninline bool MoveToPoint(', 1)
    unstuck = unstuck.replace('{\n', '{\n            ++unstuck;\n', 1)
    code = template.replace('@HEADER@', header).replace('@ROUTING@', functions).replace('@UNSTUCK@', unstuck).replace('@POINT@', 'inline bool MoveToPoint(' + point)
    code = '#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+code
    cases = {
        'production': code,
        'negative_local_budget': code.replace('queries<search.maxQueries','true'),
        'negative_route_kind': code.replace('if(!HazardChecksRoute(zone))continue;', 'if(true)continue;'),
        'negative_los_crossing': code.replace('if(crossCharred && zone.kind==', 'if(false && crossCharred && zone.kind=='),
        'negative_tank_side': code.replace('if(preferred(a)!=preferred(b))return preferred(a);', ''),
        'negative_origin': code.replace('if(!OutsideHazards(bot,hazards,path.front()))return OutsideHazards(bot,hazards,path.back());', '').replace('if(!OutsideHazards(bot,hazards,path.front()))return true;', ''),
        'negative_escape_resume': code.replace('if(!admits && cached.Unchanged(bot,hazards))return settled(HazardEscape::Moving);', ''),
        'negative_unlimited_raid_probe': code.replace('if (unsigned(request - waiting.begin()) < Limit - served.size())', 'if(true)'),
        'negative_discard_safe_prefix': code.replace('*complete=finder.IsPathComplete();', '*complete=true;').replace('*complete = finder.IsPathComplete();', '*complete = true;'),
        'negative_unchecked_jump_landing': code.replace('return HazardPathSafe(bot,hazards,jump) && (!admits || admits(jump));', 'return true;'),
        'negative_replan_checked_spline': code.replace('if(HazardRouteValidationScope::OnlyFor(bot))return false;', ''),
        'negative_point_resume': code.replace('bool const continueRequest = ', 'bool const continueRequest = false && '),
        'negative_unchanged_work': code.replace('bool const unchanged = continueRequest && saved.pointHazards.Unchanged(bot, hazards);', 'bool const unchanged = false;'),
        'negative_invalid_route_stop': code.replace('botmove::Stop(bot);', ''),
    }
    results = {}
    for name, body in cases.items():
        if args.production_only and name != 'production':
            continue
        assert name == 'production' or body != code
        cpp, binary = out / (name + '.cpp'), out / name
        cpp.write_text(body)
        build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                                '-fno-omit-frame-pointer', '-no-pie', str(cpp), '-o', str(binary)], capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stderr)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = {'returncode': run.returncode, 'output': (run.stdout + run.stderr).strip()}
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = {'passed': True, 'production_sha256': hashlib.sha256((header + functions + point).encode()).hexdigest(),
               'scope': __doc__, 'results': results}
    (out / 'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
