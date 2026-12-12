#!/usr/bin/env python3
"""Compile complete production FSM Update, BeginFrame and Tick with explicit executor doubles."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def extract_function(text, marker):
    start = text.index(marker)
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
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='fsm-dispatch-'))
    output.mkdir(parents=True, exist_ok=True)
    ai_file = root / 'playerbot/PlayerbotAI.cpp'
    dps_file = root / 'playerbot/strategy/DpsFsm.cpp'
    motion_text = (root.parents[1] / 'game/MotionGenerators/MotionMaster.h').read_text(encoding='utf-8-sig')
    movement_scope = extract_function(motion_text, '        class MovementScope') + ';'
    ai_text = ai_file.read_text(encoding='utf-8-sig')
    dps_text = dps_file.read_text(encoding='utf-8-sig')
    update = extract_function(ai_text, 'void ai::dpsfsm::Update(')
    begin = extract_function(dps_text, '    void BeginFrame(PlayerbotAI* ai)')
    tick = extract_function(dps_text, '    bool Tick(PlayerbotAI* ai)')
    boss = '\n'.join(extract_function(dps_text, signature) for signature in (
        '    static bool TickPriorityControls(PlayerbotAI* ai',
        '    static ai::encounterposition::Result MechanicPosition(PlayerbotAI* ai',
        '    static bool TickPriorityProtection(PlayerbotAI* ai',
        '    bool TickBossStrategy(PlayerbotAI* ai)'))
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    cpp = output / 'FsmDispatchTest.generated.cpp'
    cpp.write_text(template.replace('@BEGIN_FRAME@', begin)
                   .replace('@UPDATE@', update).replace('@TICK@', tick).replace('@BOSS@', boss).replace('@MOVEMENT_SCOPE@', movement_scope), encoding='utf-8')
    binary = output / 'FsmDispatchTest'
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
               '-O0', '-g', '-fno-omit-frame-pointer', '-no-pie']
    if args.sanitizers:
        command += ['-fsanitize=' + args.sanitizers]
    command += [str(cpp), '-o', str(binary)]
    compile_result = subprocess.run(command, text=True, capture_output=True, timeout=60)
    (output / 'compile.log').write_text(compile_result.stdout + compile_result.stderr, encoding='utf-8')
    scope = {
        'sources': {str(ai_file): hashlib.sha256(ai_text.encode()).hexdigest(),
                    str(dps_file): hashlib.sha256(dps_text.encode()).hexdigest()},
        'compiled_production': ['complete ai::dpsfsm::Update', 'complete BeginFrame', 'complete Tick', 'complete TickBossStrategy/priority protection/mechanic cache', 'complete native MotionMaster::MovementScope'],
        'doubles': ['World/Player/AI interfaces', 'all executor bodies',
                    'CheckChannelCast returns a controlled cancellation/replacement result; complete Update must observe it before cast waits',
                    'UseBossManaPotion declines; its selector/native admission have a separate BossManaPotionTest fixture',
                    'TickInner outcome supplied as handled, or false for a simulated GCD; native Tick wrapper and ownership are real',
                    'DoNextAction records requested engine; engine bodies are not executed'],
        'limits': ['No full server build, native spells, navmesh or game encounter simulation',
                   'PLAYERBOT_ELUNA conditional is not enabled',
                   'UpdateAI lifecycle and PrepareDecision implementation are outside this fixture'],
        'compiler': command,
    }
    (output / 'scope.json').write_text(json.dumps(scope, indent=2) + '\n', encoding='utf-8')
    if compile_result.returncode:
        print(compile_result.stdout + compile_result.stderr)
        return compile_result.returncode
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
