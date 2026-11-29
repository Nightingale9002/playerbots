#!/usr/bin/env python3
"""Execute production Push positioning and explicit-opening completion with engine stubs.

This checks control flow against native melee/cast admission results; it does not
simulate a navmesh, spell database, real movement packets or a game encounter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--skip-negative-controls', action='store_true')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='push-melee-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {'actions': module / 'playerbot/strategy/actions/PullActions.cpp',
             'strategy': module / 'playerbot/strategy/generic/PullStrategy.cpp',
             'dps': module / 'playerbot/strategy/DpsFsm.cpp',
             'pump': module / 'playerbot/strategy/FsmPullActions.cpp'}
    source_bytes = {name: path.read_bytes() for name, path in paths.items()}
    sources = {name: data.decode('utf-8-sig').replace('\r\n', '\n') for name, data in source_bytes.items()}
    actions, strategy, dps = (sources[name] for name in ('actions', 'strategy', 'dps'))
    generated = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for marker, token in [
            ('float PullMaxDistance(', 'MAX_DISTANCE'),
            ('bool NeedsPullPosition(', 'NEEDS_POSITION'),
            ('bool ReachPullAction::isUseful(', 'REACH_USEFUL'),
            ('bool ReachPullAction::Execute(', 'REACH_EXECUTE')]:
        generated = generated.replace('// INSERT_' + token, extract(actions, marker))
    # Keep all production statements from entry through the complete explicit
    # opening branch. Autonomous boss/Automatic branches belong to other runners.
    execute = extract(actions, 'bool PullAction::Execute(')
    boundary = '\n    if (strategy && strategy->IsCloseBossPull())'
    execute = execute[:execute.index(boundary)] + '\n    return false;\n}'
    generated = generated.replace('// INSERT_EXPLICIT_EXECUTE', execute)
    generated = generated.replace('// INSERT_REFRESH', extract(strategy, 'bool PullStrategy::RefreshManualPullOpener()'))
    generated = generated.replace('// INSERT_MELEE_FALLBACK', extract(strategy, 'bool PullStrategy::UsesMeleeFallback('))
    generated = generated.replace('// INSERT_WAITING', extract(dps, '    bool WaitingForPreparation('))
    pump_source = sources['pump']
    pump_start = pump_source.index('std::string const pre=opening->GetOpeningMode()')
    pump = pump_source[pump_start:pump_source.index('    PullStartAction start(ai);', pump_start)]
    pump += '    std::string const action=preUseful?pre:"pull action";\n'
    generated = generated.replace('// INSERT_PUMP', pump)
    variants = [('fixed', generated, None)]
    if not args.skip_negative_controls:
        mutations = [
            ('spell_distance_for_push', 'return !bot->CanReachWithMeleeAttack(target);',
             'return bot->GetDistance(target) > 8.0f;', 'paladin in judgement range still approaches melee'),
            ('ranged_chase_gap', 'float const chaseGap = melee ? 0.0f :',
             'float const chaseGap = melee ? 8.0f :', 'push chase uses native zero gap and angle'),
            ('charge_ends_order', 'pull->RecordPlayerPullbackPath();\n            return true;\n        }\n    }\n    if (!melee',
             'pull->RecordPlayerPullbackPath(); pull->pending=false; ++pull->ends;\n            return true;\n        }\n    }\n    if (!melee',
             'charge success keeps the exact push pending'),
            ('minimum_melee_fallback_skipped', '&& maximum > 0.0f && minimum > 0.0f',
             '&& false && maximum > 0.0f && minimum > 0.0f',
             'inside ranged minimum uses native melee reach'),
            ('combat_chase_for_opening', 'motion.MoveChase(target, chaseGap, 0.0f, false, false, false);',
             'motion.MoveChase(target, chaseGap, 0.0f, false, false, true);',
             'pending opening uses noncombat chase before a native victim exists'),
            ('attack_failure_ignored', 'if (!attack.AttackOrdered(event.getOwner() ? event.getOwner() : GetMaster(), target))',
             'if (!attack.AttackOrdered(event.getOwner() ? event.getOwner() : GetMaster(), target) && false)',
             'failed melee attack does not start or end the push'),
            ('preparation_blocks_push', '&& (command->IsPlayerPushTarget(target) || command->UsesMeleeFallback(target)))',
             '&& false && (command->IsPlayerPushTarget(target) || command->UsesMeleeFallback(target)))', 'same pending push bypasses preparation wait'),
            ('preparation_blocks_melee_fallback', '&& (command->IsPlayerPushTarget(target) || command->UsesMeleeFallback(target)))',
             '&& command->IsPlayerPushTarget(target))', 'same pending melee fallback bypasses ranged preparation wait'),
            ('fallback_chase_keeps_ranged_gap', '&& !chase->IsCombat() && chase->GetOffset() == chaseGap && chase->GetAngle() == 0.0f;',
             '&& !chase->IsCombat();', 'minimum range updates running ranged chase to zero gap without cast point or retreat'),
            ('fallback_ends_return', 'if (!meleeFallback)\n            {\n                PullEndAction end(ai);',
             'if (true)\n            {\n                PullEndAction end(ai);', 'melee fallback starts ranged lifecycle without immediate push cleanup'),
            ('fsm_waits_for_preaction', 'std::string const pre=opening->GetOpeningMode() == PullStrategy::OpeningMode::Push',
             'std::string const pre=opening->GetOpeningMode() == PullStrategy::OpeningMode::Automatic',
             'push pump calls pull action without seal stance or form prerequisite'),
            ('instant_opener_stopped', 'if (bot->IsMoving() && needsStop)',
             'if (bot->IsMoving() && (needsStop || true))',
             'ranged primary instant casts while retaining current movement'),
            ('cast_time_opener_keeps_moving', 'if (bot->IsMoving() && needsStop)',
             'if (bot->IsMoving() && needsStop && false)',
             'ranged primary cast time and channel stop before casting'),
            ('proc_opener_uses_base_cast_time', 'needsStop = GetSpellCastTime(spellInfo, bot, &probe) > 0 || IsChanneledSpell(spellInfo);',
             'needsStop = GetSpellCastTime(spellInfo, bot, &probe) > 0 || GetSpellCastTime(spellInfo, bot) > 0 || IsChanneledSpell(spellInfo);',
             'ranged primary effective proc instant does not stop or consume proc during probe'),
        ]
        for name, before, after, expected in mutations:
            if generated.count(before) != 1:
                raise RuntimeError('Expected exactly one negative-control anchor: ' + name)
            variants.append((name, generated.replace(before, after, 1), expected))
    report = {
        'scope': 'Verbatim UsesMeleeFallback, NeedsPullPosition, Reach isUseful/Execute, RefreshManualPullOpener, WaitingForPreparation; '
                 'verbatim explicit-opening PullAction entry/branch and FSM prerequisite selection statements.',
        'limitations': 'Native melee reach, cast admission, AttackOrdered, navigation and movement execution are explicit interfaces. '
                       'No game, spell-database, navmesh or full FSM tick execution.',
        'sources': {name: {'path': str(paths[name]), 'sha256': hashlib.sha256(data).hexdigest()}
                    for name, data in source_bytes.items()},
        'variants': []}
    for name, code, expected in variants:
        directory = out / name
        directory.mkdir(parents=True, exist_ok=True)
        cpp = directory / 'generated.cpp'
        cpp.write_text(code, encoding='utf-8')
        binary = directory / 'test'
        build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                                '-O1', '-g', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                                str(cpp), '-o', str(binary)], capture_output=True, text=True, timeout=60)
        (directory / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr)
            return build.returncode
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
        output = ran.stdout + ran.stderr
        (directory / 'results.txt').write_text(output, encoding='utf-8')
        detected = ran.returncode != 0 and expected and 'FAIL ' + expected in output
        accepted = detected if expected else ran.returncode == 0
        report['variants'].append({'name': name, 'returncode': ran.returncode,
                                   'expected_failure': expected, 'accepted': bool(accepted), 'output': output})
        print(name + ': ' + ('PASS' if accepted else 'FAIL') + '\n' + output, end='')
        if not accepted:
            (out / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
            return 1
    report['sources_unchanged_during_test'] = all(path.read_bytes() == source_bytes[name] for name, path in paths.items())
    report['passed'] = all(variant['accepted'] for variant in report['variants']) and report['sources_unchanged_during_test']
    (out / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print('passed=' + str(report['passed']) + ' output=' + str(out))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
