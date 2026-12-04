#!/usr/bin/env python3
"""Compile the real movement header against the real native MovePoint declarations.

Game objects and spline launch are doubles. No navigation or game combat occurs.
Negative controls must detect parameter misrouting and loss of detour vertices.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
from MaulgarCombatPolicyTest import block


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir', type=Path)
    args = ap.parse_args()
    root = Path(__file__).resolve().parents[1]
    project = root.parents[2]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='bot-movement-contract-'))
    out.mkdir(parents=True, exist_ok=True)
    source = root / 'playerbot/BotMovementPrimitives.h'
    header = source.read_text(encoding='utf-8-sig')
    migrated=[
        ('playerbot/PullbackSafety.cpp','    bool MoveFacingEnemy('),
        ('playerbot/strategy/DpsFsm.cpp','    static bool TickTankSidestep('),
        ('playerbot/strategy/actions/KarazhanDungeonActions.cpp','bool ai::bigbadwolfkite::Tick(PlayerbotAI* ai)')]
    for name,marker in migrated:
        body=block((root/name).read_text(encoding='utf-8-sig'),marker)
        assert 'botmove::ExecutePath(' in body and 'Movement::MoveSplineInit ' not in body, name
    native_path = project / 'src/game/MotionGenerators/MotionMaster.h'
    native = native_path.read_text(encoding='utf-8-sig')
    declarations = re.findall(r'^[ \t]*void MovePoint\(uint32 id,[^\n]+;', native, re.M)
    assert len(declarations) == 2
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    maulgar = (root / 'playerbot/MaulgarMovement.h').read_text(encoding='utf-8-sig')
    staging = block(maulgar, '    inline bool LaunchStagingRoute(')
    template = template.replace('@MAULGAR_LAUNCH@', staging)
    for token, declaration in zip(('NATIVE_POSITION_DECL', 'NATIVE_XYZ_DECL'), declarations):
        template = template.replace('@' + token + '@', declaration.strip())
    stubs = out / 'stubs'
    for include in ['playerbot/playerbot.h', 'playerbot/PullbackSafety.h',
                    'MotionGenerators/MotionMaster.h', 'Movement/MoveSplineInit.h', 'Movement/MoveSpline.h', 'G3D/Vector3.h']:
        path = stubs / include
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('// Game dependency is explicitly doubled by fixture.cpp.\n')
    cases = {
        'production': header,
        'negative_parameters': header.replace('forced, speed, generatePath);', 'forced, generatePath);'),
        'negative_detour': header.replace('movement.MovebyPath(path, options.origin, options.complete);',
            'movement.MovebyPath({path.front(),path.back()}, options.origin, options.complete);'),
        'negative_continuity': re.sub(r'bool const continuing = .*?;', 'bool const continuing = false;', header, flags=re.S),
        'negative_run_mode': header.replace('movement.SetWalk(false);', 'movement.SetWalk(true);'),
        'negative_fixed_angle': header.replace('movement.SetFacing(*options.orientation);', 'movement.SetFacing(1.0f);'),
        'negative_run_speed': header.replace('options.backpedal ? MOVE_RUN_BACK : MOVE_RUN', 'MOVE_RUN_BACK'),
    }
    results = {}
    for name, body in cases.items():
        assert name == 'production' or body != header
        selected = out / (name + '.h')
        selected.write_text(body, encoding='utf-8')
        cpp = out / (name + '.cpp')
        cpp.write_text(template.replace('@PRODUCTION_HEADER@', '#include "' + selected.as_posix() + '"'), encoding='utf-8')
        binary = out / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', '-O1', '-g', '-fsanitize=address,undefined',
                        '-fno-pie', '-no-pie', '-I'+str(stubs), str(cpp), '-o', str(binary)], check=True)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = {'returncode': run.returncode, 'output': (run.stdout + run.stderr).strip()}
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = {'passed': True, 'migration_wiring_checks':len(migrated), 'header_sha256': hashlib.sha256(header.encode()).hexdigest(),
               'native_declarations_sha256': hashlib.sha256('\n'.join(declarations).encode()).hexdigest(),
               'results': results}
    (out / 'REGRESSION.json').write_text(json.dumps(receipt, indent=2), encoding='utf-8')
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
