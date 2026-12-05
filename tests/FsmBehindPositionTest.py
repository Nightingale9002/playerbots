#!/usr/bin/env python3
"""Exercise complete production GetBehind, NeedsBehind and position solvers with explicit geometry doubles."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def extract_function(text, marker):
    start = text.index(marker)
    # Default callback arguments contain {}; the body starts on its own line.
    cursor = start + re.search(r'\n[ \t]*\{', text[start:]).end()
    depth = 1
    while depth:
        depth += (text[cursor] == '{') - (text[cursor] == '}')
        cursor += 1
    return text[start:cursor]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--sanitizers', default='address,undefined')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='fsm-behind-'))
    output.mkdir(parents=True, exist_ok=True)
    dps_file = root / 'playerbot/strategy/DpsFsm.cpp'
    party_file = root / 'playerbot/PartyPositionCoordinator.h'
    dps = dps_file.read_text(encoding='utf-8-sig')
    party = party_file.read_text(encoding='utf-8-sig')
    parts = {
        '@GET_BEHIND@': extract_function(dps, '    bool GetBehind(PlayerbotAI* ai, BotMem* m, Snapshot& s)'),
        '@NEEDS_BEHIND@': extract_function(dps, '    bool NeedsBehind(Player* bot)'),
        '@IS_BEHIND@': extract_function(party, '    inline bool IsBehindTarget(Unit* target, float x, float y)'),
        '@NEAREST@': extract_function(party, '    inline bool FindNearestCombatPosition(Player* member, Unit* target, float minCenterRange,'),
        '@AROUND@': extract_function(party, '    inline bool FindCombatPositionAroundTarget(Player* member, Unit* target, float minCenterRange,\n        float maxCenterRange, float& x, float& y, float& z, bool admittedPullTarget, bool center3d,'),
    }
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    template = '#include "'+str(root/'playerbot/MovementPlanningTick.h')+'"\n'+template
    for marker, code in parts.items():
        template = template.replace(marker, code)
    cpp = output / 'FsmBehindPositionTest.generated.cpp'
    cpp.write_text(template, encoding='utf-8')
    binary = output / 'FsmBehindPositionTest'
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
               '-O0', '-g', '-fno-omit-frame-pointer', '-no-pie']
    if args.sanitizers:
        command += ['-fsanitize=' + args.sanitizers]
    command += [str(cpp), '-o', str(binary)]
    compiled = subprocess.run(command, text=True, capture_output=True, timeout=60)
    (output / 'compile.log').write_text(compiled.stdout + compiled.stderr, encoding='utf-8')
    scope = {
        'sources': {str(dps_file): hashlib.sha256(dps.encode()).hexdigest(),
                    str(party_file): hashlib.sha256(party.encode()).hexdigest()},
        'compiled_production': ['complete GetBehind', 'complete NeedsBehind', 'complete IsBehindTarget',
                                'complete FindNearestCombatPosition', 'complete FindCombatPositionAroundTarget'],
        'doubles': ['World/AI/MotionMaster/PathFinder interfaces',
                    'point/path hazard, terrain, LOS, idle hostile and walkability observations',
                    'movement priority denial is the explicit CanChangeMovement interface result'],
        'limits': ['No real navmesh, native movement controller or game encounter simulation',
                   'Candidate selection, facing geometry and gating are production code; geometry observations are controlled inputs'],
        'compiler': command,
    }
    (output / 'scope.json').write_text(json.dumps(scope, indent=2) + '\n', encoding='utf-8')
    if compiled.returncode:
        print(compiled.stdout + compiled.stderr, end='')
        return compiled.returncode
    try:
        run = subprocess.run([str(binary)], text=True, capture_output=True, timeout=30)
    except subprocess.TimeoutExpired as error:
        partial = error.stdout or b''
        if isinstance(partial, bytes):
            partial = partial.decode(errors='replace')
        (output / 'result.log').write_text(partial + 'TIMEOUT: test exceeded 30 seconds\n', encoding='utf-8')
        print('TIMEOUT: test exceeded 30 seconds; artifacts=' + str(output))
        return 124
    (output / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    print(run.stdout + run.stderr, end='')
    print('artifacts=' + str(output))
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
