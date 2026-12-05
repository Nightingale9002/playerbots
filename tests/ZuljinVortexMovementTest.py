#!/usr/bin/env python3
"""Exercise native spline prediction, knockback admission and Zuljin return policy.

Uses unchanged MoveSpline.cpp/spline.cpp and extracted production functions.
Actors, navmesh answers and AI side effects are controlled fixtures, not a game.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from KaelthasPhoenixPolicyTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control', action='store_true', help='Restore unverified knockback admission.')
    parser.add_argument('--negative-return', action='store_true', help='Reject every route beginning inside a wind.')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[4]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='zuljin-vortex-movement-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {
        'tactics': root / 'src/modules/PlayerBots/playerbot/ZuljinTactics.h',
        'ai': root / 'src/modules/PlayerBots/playerbot/PlayerbotAI.cpp',
        'hazards': root / 'src/modules/PlayerBots/playerbot/strategy/values/HazardsValue.cpp',
        'motion': root / 'src/game/MotionGenerators/MotionMaster.cpp',
        'init': root / 'src/game/Movement/MoveSplineInit.cpp',
        'init_h': root / 'src/game/Movement/MoveSplineInit.h',
    }
    sources = {key: path.read_text(encoding='utf-8-sig') for key, path in paths.items()}
    replacements = {name: block(sources['tactics'], '    inline bool ' + name + '(')
                    for name in ('VortexPathNear', 'EagleReturnSafe', 'CastWindow')}
    if args.negative_return:
        replacements['EagleReturnSafe'] = replacements['EagleReturnSafe'].replace(
            'if (outside[k] || !pathsafety::NonIntrudingSegment2D',
            'if (true || !pathsafety::NonIntrudingSegment2D')
    replacements['MOVE_BY_PATH'] = '\n'.join(block(sources['init_h'], signature) for signature in (
        '    inline void MoveSplineInit::MovebyPath(const PointsArray& controls, int32 path_offset)',
        '    inline void MoveSplineInit::MovebyPath(const PointsArray& controls, PathOrigin origin,'))
    replacements['GROUND_ADMISSION'] = block(sources['init'],
        '        if (!pathEmpty && args.pathOrigin == PathOrigin::Unverified &&')
    replacements['KNOCKBACK'] = block(sources['motion'], 'bool MotionMaster::MoveBotKnockback(')
    if args.negative_control:
        replacements['KNOCKBACK'] = replacements['KNOCKBACK'].replace(
            'init.MovebyPath(trajectory, Movement::PathOrigin::Knockback, true);', 'init.MovebyPath(trajectory);')
    for key, signature, after in (
        ('CAN_MOVE', 'bool PlayerbotAI::CanMove()', '    // do not allow if not vehicle driver'),
        ('STOP', 'void PlayerbotAI::StopMoving()', '    if (sPlayerbotAIConfig.simMode')):
        function = block(sources['ai'], signature)
        prefix = function[:function.index(after)]
        replacements[key] = prefix + ('    return true;\n}' if key == 'CAN_MOVE' else '    ++stops;\n}')
    # The selected if has no braces; take that actual statement instead.
    at = sources['hazards'].index('        if (source->GetEntry() == 24136 && value.spell == 43120)')
    replacements['DODGE_ROLE'] = sources['hazards'][at:sources['hazards'].index(';', at) + 1]
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for marker, code in replacements.items():
        template = template.replace('@' + marker + '@', code)
    api, tests = template.split('// END_API', 1)
    api = '#include "playerbot/EscapePathSafety.h"\n' + api
    (out / 'observations.h').write_text(api, encoding='utf-8')
    (out / 'fixture.cpp').write_text('#include "observations.h"\n' + tests, encoding='utf-8')
    (out / 'Common.h').write_text('''#pragma once
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
using int32=int32_t; using uint32=uint32_t; using uint8=uint8_t;
using uint64=uint64_t; using uint16=uint16_t;
#define MANGOS_ASSERT assert
#define M_PI_F 3.14159265358979323846f
''', encoding='utf-8')
    for name, content in {
        'Entities/Unit.h': '#include "observations.h"\n',
        'Log/Log.h': '''#pragma once
struct TestLog { template<class... T> void outError(T const&...) {} };
inline TestLog sLog;
''',
    }.items():
        path = out / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding='utf-8')
    command = ['g++-10', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
               '-Wno-unused-parameter', '-Wno-unknown-pragmas', '-Wno-deprecated-copy', '-Wno-cast-function-type',
               '-Wno-error=maybe-uninitialized',
               '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
               '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-fno-pie', '-no-pie',
               '-I' + str(out), '-I' + str(root / 'src/modules/PlayerBots'),
               '-I' + str(root / 'src/game'), '-I' + str(root / 'dep/g3dlite'),
               str(out / 'fixture.cpp'), str(root / 'src/game/Movement/MoveSpline.cpp'),
               str(root / 'src/game/Movement/spline.cpp'), '/root/nb-build/dep/g3dlite/libg3dlite.a',
               '-lz', '-pthread', '-o', str(out / 'fixture')]
    with (out / 'compile.log').open('w') as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:abort_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
    with (out / 'run.log').open('w') as log:
        result = subprocess.run([str(out / 'fixture')], stdout=log, stderr=subprocess.STDOUT, env=env)
    manifest = {'scope': __doc__, 'negative_control': args.negative_control, 'command': command,
                'sources': {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths.values()},
                'extracted': {key: hashlib.sha256(value.encode()).hexdigest() for key, value in replacements.items()},
                'exit_code': result.returncode}
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print((out / 'run.log').read_text(), end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
