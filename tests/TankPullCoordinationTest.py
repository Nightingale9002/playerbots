#!/usr/bin/env python3
"""Run production pull dispatch, coordination, reach predicates and taunts with interface stubs."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    if marker.startswith('struct '):
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--skip-negative-controls', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-pull-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {
        'split': root / 'playerbot/strategy/TankSplit.h',
        'dps': root / 'playerbot/strategy/DpsFsm.cpp',
        'actions': root / 'playerbot/strategy/actions/PullActions.cpp',
        'policy': root / 'playerbot/TankPullPolicy.h',
    }
    source_bytes = {name: path.read_bytes() for name, path in paths.items()}
    split, dps, actions = (source_bytes[name].decode('utf-8-sig') for name in ('split', 'dps', 'actions'))
    fixture = Path(__file__).with_name('TankPullCoordination.in.cpp').read_text(encoding='utf-8')
    plans = '\n\n'.join(extract(split, name) for name in [
        'struct PullPlan', 'inline std::mutex& PullPlanMutex(', 'inline std::map<uint32, PullPlan>& PullPlans(',
        'inline PullPlan GetPullPlan(', 'inline void SetPullPlan(', 'inline Player* PullOwner(',
        'struct Verdict', 'inline Verdict Decide(', 'inline bool AllowsPullAttack('])
    generated = fixture.replace('// INSERT_PLAN', plans)
    generated = generated.replace('// INSERT_MAINTAIN', extract(dps, 'static void MaintainCoordinatedPull('))
    generated = generated.replace('// INSERT_TAUNT', extract(dps, 'static bool TryHandoffTaunt('))
    command = '\n\n'.join(extract(actions, name) for name in [
        'bool CanCoordinatePull(', 'unsigned PullHeldCount(', 'bool StartCoordinatedPull('])
    generated = generated.replace('// INSERT_COMMAND', 'constexpr float kPullRangeShorten = 2.0f;\n' +
        '\n\n'.join(extract(actions, name) for name in [
            'float PullMaxDistance(', 'bool PullFallsBackToAttack(', 'bool NeedsPullPosition(']) + '\n' + command)
    generated = generated.replace('// INSERT_REQUEST', extract(actions, 'bool PullRequestAction::Execute('))
    generated = generated.replace('// INSERT_REACH_USEFUL', extract(actions, 'bool ReachPullAction::isUseful('))
    generated = generated.replace('// INSERT_START', extract(actions, 'bool PullStartAction::Execute('))

    variants = [('fixed', generated, None)]
    if not args.skip_negative_controls:
        mutations = [
            ('wait_for_handoff', 'PlayerbotAI* pullerAI = puller->GetPlayerbotAI();',
             'if (plan.handoff) return true;\n        PlayerbotAI* pullerAI = puller->GetPlayerbotAI();',
             'both loaded issue ranged request and holder push before any transfer'),
            ('replace_ranged_with_push',
             'opening->AllowManualPull(target, requester, PullStrategy::OpeningMode::Ranged);',
             'opening->AllowManualPull(target, requester, PullStrategy::OpeningMode::Push);',
             'assigned fetcher has one pending ranged opening'),
            ('pickup_pending_opening', '&& !(pending && pending->HasPendingPlayerOpening())',
             '&& !(pending && false)', 'pending ranged start bypasses combat pickup'),
            ('broadcast_clears_pending', 'Unit* target = GetTarget(event);',
             'if (manual) PullStrategy::Get(ai)->ClearManualPull();\n    Unit* target = GetTarget(event);',
             'real broadcast preserves fetcher pending command in either order'),
            ('fetcher_keeps_old_attack', 'puller->AttackStop();',
             '(void)puller;', 'assigned fetcher stops old automatic attack once while holder is untouched'),
        ]
        for name, before, after, expected in mutations:
            if generated.count(before) != 1:
                raise RuntimeError('Negative control requires one production anchor: ' + name)
            variants.append((name, generated.replace(before, after, 1), expected))

    env = os.environ.copy()
    env['ASAN_OPTIONS'] = 'detect_leaks=1:abort_on_error=1'
    env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
    report = {
        'scope': 'Extracted production functions with controlled Player/AI/spell/movement interfaces; no server or game simulation.',
        'limitations': ['Spell execution, actual movement and healer selection are stubs.',
                        'HasPendingPlayerOpening is represented by the fixture interface.',
                        'No full server build, database run or in-game verification.'],
        'compiler': subprocess.check_output(['g++', '--version'], text=True).splitlines()[0],
        'sources': {name: {'path': str(paths[name]), 'sha256': hashlib.sha256(data).hexdigest()}
                    for name, data in source_bytes.items()},
        'runs': {},
    }
    for name, source, expected in variants:
        cpp = out / (name + '.cpp')
        executable = out / (name + '.bin')
        cpp.write_text(source, encoding='utf-8')
        compile_command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                           '-Wno-missing-field-initializers', '-pthread', '-g', '-O1',
                           '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-fno-pie', '-no-pie',
                           '-I', str(root), str(cpp), '-o', str(executable)]
        build = subprocess.run(compile_command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        (out / (name + '.compile.log')).write_text(build.stdout, encoding='utf-8')
        if build.returncode:
            print(build.stdout)
            return build.returncode
        result = subprocess.run([str(executable)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, timeout=20)
        (out / (name + '.results.txt')).write_text(result.stdout, encoding='utf-8')
        failed = [line[5:] for line in result.stdout.splitlines() if line.startswith('FAIL ')]
        sanitizer_error = any(term in result.stdout for term in ('AddressSanitizer', 'runtime error:', 'UndefinedBehaviorSanitizer'))
        passed = (result.returncode == 0 and not failed if name == 'fixed'
                  else result.returncode == 1 and expected in failed) and not sanitizer_error
        report['runs'][name] = {'passed': passed, 'returncode': result.returncode,
                                'summary': result.stdout.splitlines()[-1] if result.stdout else '',
                                'failed_checks': failed, 'sanitizer_error': sanitizer_error,
                                'compile_command': compile_command}
        print(name + ': ' + report['runs'][name]['summary'])
        if name == 'fixed' and not passed:
            print(result.stdout, end='')
            break
    report['sources_unchanged_during_test'] = all(path.read_bytes() == source_bytes[name] for name, path in paths.items())
    report['passed'] = all(run['passed'] for run in report['runs'].values()) and report['sources_unchanged_during_test']
    (out / 'REGRESSION.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('passed=' + str(report['passed']) + ' output=' + str(out))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
