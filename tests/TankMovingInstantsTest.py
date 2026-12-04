#!/usr/bin/env python3
"""Execute production tank moving maintenance and native cast boundaries.

Run with WSL python3 -B. The fixture uses synthetic spell metadata and explicit
world/native casting/movement doubles; it is not a full server or game replay.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    begin = source.index(marker)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--skip-negative-controls', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-moving-instants-'))
    out.mkdir(parents=True, exist_ok=True)
    source_path = root / 'playerbot/strategy/DpsFsm.cpp'
    source_bytes = source_path.read_bytes()
    source = source_bytes.decode('utf-8-sig').replace('\r\n', '\n')
    outer_path = root / 'playerbot/PlayerbotAI.cpp'
    outer_bytes = outer_path.read_bytes()
    outer_source = outer_bytes.decode('utf-8-sig').replace('\r\n', '\n')
    header_path = root / 'playerbot/strategy/DpsFsm.h'
    header_bytes = header_path.read_bytes()
    assert 'bool TickTankMovingInstants(PlayerbotAI* ai);' in header_bytes.decode('utf-8-sig')
    generated = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    functions = {
        'MOVING_GATE': 'static bool TankMovingSpellAllowed(',
        'FSM_CAST': 'SpellCastResult FsmCast(',
        'CAST_CHECKED': 'bool CastChecked(',
        'TRY_CAST': 'bool TryCast(',
        'TRY_SELF': 'bool TryCastSelf(',
        'CAST_FIRST': 'bool CastFirst(',
        'SWING': 'bool TrySwing(',
        'SELF_CENTERED': 'bool CastSelfCentered(',
        'PAL_KEEP_BUFF': 'bool PalKeepBuff(',
        'PAL_MAINTAIN': 'bool PalMaintain(',
        'TANK_MAINTAIN': 'static bool TankMaintain(',
        'MOVING_INSTANTS': 'static bool TickTankMovingInstants(',
        'PUBLIC_MOVING': '    bool TickTankMovingInstants(PlayerbotAI* ai)',
    }
    for token, marker in functions.items():
        generated = generated.replace('// INSERT_' + token, extract(source, marker))
    moving = extract(source, functions['MOVING_INSTANTS'])
    assert all(name not in moving for name in ('TickTankFsm(', 'TankChargeOpener(', 'TankApproach(', 'TankFocusTarget('))
    early = extract(source, 'if (playerPullMovement && TickPlayerPullback(ai))')
    late = extract(source, 'if (!spreadAssigned && PlayerbotAI::IsTank(bot) && !partypos::TankWallAssigned(bot)')
    combat_return = extract(source, 'if (ai::combatmovement::StateOf(bot).manualPullbackUntil && kaelthas::MovingForCast(bot))')
    survival_pullback = extract(source, 'if (!partypos::TankWallAssigned(bot) && !partypos::TacticalSpreadAssigned(bot)')
    sidestep = extract(source, 'if (!ai::combatmovement::StateOf(bot).combatPushTarget && TickTankSidestep(m, bot))')
    helper_call = '(void)TickTankMovingInstants(ai, m, bot);'
    assert helper_call in early and helper_call in late
    action_begin = source.index('bool const acted=ai->DoSpecificAction(action,event,true);')
    action_line = source[action_begin:source.index('\n', action_begin)]
    log = extract(source[action_begin:], 'if (!m->bossPullPumpLogAt ||')
    tail_begin = source.index(helper_call, action_begin)
    assert source[action_begin + len(action_line):tail_begin].strip() == log
    pump_tail = source[tail_begin:source.index('return true;', tail_begin) + len('return true;')]
    generated = generated.replace('// INSERT_EARLY_WINDOW', early)
    generated = generated.replace('// INSERT_LATE_WINDOW', late)
    generated = generated.replace('// INSERT_COMBAT_RETURN_WINDOW', combat_return)
    generated = generated.replace('// INSERT_SURVIVAL_PULLBACK_WINDOW', survival_pullback)
    generated = generated.replace('// INSERT_SIDESTEP_WINDOW', sidestep)
    generated = generated.replace('// INSERT_PUMP_ACTION', action_line)
    generated = generated.replace('// INSERT_PUMP_TAIL', pump_tail)
    outer_movement = extract(outer_source, 'if (ai::TickCombatPlayerPullback(this))')
    generated = generated.replace('// INSERT_OUTER_MOVEMENT_WINDOW', outer_movement)
    if '// INSERT_' in generated:
        raise RuntimeError('Unresolved production insertion marker')
    variants = [('fixed', generated, None)]
    report = {
        'scope': 'Complete production TankMovingSpellAllowed, FsmCast, CastChecked, '
                 'TryCast/TryCastSelf/CastFirst/TrySwing/CastSelfCentered, PalMaintain, '
                 'TankMaintain and TickTankMovingInstants plus public wrapper; complete outer UpdateAI return, early/late/combat return, survival pullback and sidestep blocks; opening-pump action/tail statements.',
        'limitations': [
            'Synthetic spell metadata is deliberately varied for instant, effective cast time and channel admission.',
            'Spell constructor and proc modifier are doubles: the test proves the production gate requests a nonconsuming effective-time probe; it does not execute core Spell construction.',
            'Native casting and skill budget are explicit success/failure doubles; no real spell effects, range, LOS or cooldown database.',
            'BuildSnapshot, hostile scan, tank classification, aura data and survival are explicit interfaces.',
            'Movement continuity compares a persistent spline identity and full mock path; no pathfinding or movement packets.',
            'Outer TickCombatPlayerPullback is an explicit route interface double; its real command/route body is exercised separately by CombatPullbackMovementTest.',
            'Opening pump logging is excluded; all statements between the primary action and helper are checked to be that exact log block.',
            'No complete FSM/server tick execution or game encounter test.'
        ],
        'source': {'path': str(source_path), 'sha256': hashlib.sha256(source_bytes).hexdigest()},
        'additional_sources': {str(outer_path): hashlib.sha256(outer_bytes).hexdigest(),
                               str(header_path): hashlib.sha256(header_bytes).hexdigest()},
        'compiler': subprocess.check_output(['g++', '--version'], text=True).splitlines()[0],
        'runs': {},
    }
    if not args.skip_negative_controls:
        mutations = [
            ('castchecked_guard_removed', 'if (!info || !TankMovingSpellAllowed(s.bot, info)',
             'if (!info || false', 'cast time and channel reject before facing clear stop and native cast'),
            ('native_gate_removed', 'if (!TankMovingSpellAllowed(bot, spell)) return traceResult(SPELL_FAILED_MOVING, "moving");',
             'if (false) return traceResult(SPELL_FAILED_MOVING, "moving");', 'direct native bypass also rejects cast time and channel'),
            ('maintenance_skipped', 'bool const acted = TankMaintain(ai, m, s, kind, adds, nullptr, false);',
             'bool const acted = false && TankMaintain(ai, m, s, kind, adds, nullptr, false);',
             'moving warrior bear and paladin execute native instant rotation'),
            ('fresh_target_admitted', '&& enemy->IsInCombat() && PossibleAttackTargetsValue::AllowsDamageTarget(enemy, bot);',
             '&& PossibleAttackTargetsValue::AllowsDamageTarget(enemy, bot);',
             'fresh pending target is excluded while old engaged enemy is used'),
            ('moving_focus_allowed', 'TankMaintain(ai, m, s, kind, adds, nullptr, false)',
             'TankMaintain(ai, m, s, kind, adds, s.target, false)',
             'rotation instant preserves command spline victim and pending target'),
            ('survival_priority_removed', 'if (withSurvival && TickSurvivalInstants(ai, m, bot)) return true;',
             'if (false && withSurvival && TickSurvivalInstants(ai, m, bot)) return true;',
             'survival instant takes priority over ordinary moving maintenance'),
            ('native_failure_claimed_success', 'if (r2 != SPELL_CAST_OK)', 'if (r2 != SPELL_CAST_OK && false)',
             'native execution rejection stays failure without spending skill tick'),
            ('early_return_starves_instants', early, early.replace(helper_call, '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('late_return_starves_instants', late, late.replace(helper_call, '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('pump_starves_instants', pump_tail, pump_tail.replace(helper_call, '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('combat_return_starves_instants', combat_return, combat_return.replace(helper_call, '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('survival_pullback_starves_instants', survival_pullback,
             survival_pullback.replace('(void)TickTankMovingInstants(ai, m, bot, false);', '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('sidestep_starves_instants', sidestep,
             sidestep.replace('(void)TickTankMovingInstants(ai, m, bot, false);', '(void)0;'),
             'production opening and both return windows execute moving instant before returning'),
            ('proc_uses_base_cast_time', 'return GetSpellCastTime(spell, bot, &probe) == 0;',
             'return GetSpellCastTime(spell, bot, &probe) == 0 && GetSpellCastTime(spell, bot) == 0;',
             'effective instant probe observes proc without consuming it or issuing skill'),
            ('proc_instant_stopped_after_gate', 'if (!m->tankMovingInstants && castEntry',
             'if (castEntry', 'proc effective instant casts without stopping despite nonzero base cast time'),
            ('proc_native_threat_omitted', 'Mem(bot->GetGUIDLow())->tankMovingInstants || GetSpellCastTime(spell, bot) == 0',
             'GetSpellCastTime(spell, bot) == 0',
             'successful proc instant records actual threat after proc consumption'),
            ('proc_self_threat_omitted', 'm->tankMovingInstants || GetSpellCastTime(entry, s.bot) == 0',
             'GetSpellCastTime(entry, s.bot) == 0',
             'self cast proc instant records threat only after native success'),
            ('outer_early_return_starves_instants', '(void)dpsfsm::TickTankMovingInstants(this);', '(void)0;',
             'outer combat return launches route then executes instant before ordinary FSM'),
            ('first_moving_tick_never_detects_spec', 'm->spec = DetectSpec(ai);',
             '(void)DetectSpec(ai);',
             'outer first moving tick detects unknown spec while existing spec remains unchanged'),
        ]
        for name, before, after, expected in mutations:
            if generated.count(before) != 1:
                raise RuntimeError('Negative control requires one production anchor: ' + name)
            variants.append((name, generated.replace(before, after, 1), expected))
    for name, code, expected in variants:
        directory = out / name
        directory.mkdir(parents=True, exist_ok=True)
        cpp = directory / 'generated.cpp'
        binary = directory / 'test.bin'
        cpp.write_text(code, encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                   '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                   '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)]
        built = subprocess.run(command, capture_output=True, text=True, timeout=90)
        (directory / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
        if built.returncode:
            print(built.stdout + built.stderr, end='')
            return built.returncode
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
        output = ran.stdout + ran.stderr
        (directory / 'results.txt').write_text(output, encoding='utf-8')
        failed = [line[5:] for line in output.splitlines() if line.startswith('FAIL ')]
        sanitizer = any(term in output for term in ('AddressSanitizer', 'runtime error:', 'UndefinedBehaviorSanitizer'))
        passed = ((ran.returncode == 1 and expected in failed) if expected
                  else (ran.returncode == 0 and not failed)) and not sanitizer
        report['runs'][name] = {'passed': passed, 'returncode': ran.returncode,
                                'failed_checks': failed, 'sanitizer_error': sanitizer,
                                'summary': output.splitlines()[-1] if output else '', 'compile_command': command}
        print(name + ': ' + report['runs'][name]['summary'])
        if not passed:
            print(output, end='')
            break
    report['source_unchanged_during_test'] = (source_path.read_bytes() == source_bytes
        and outer_path.read_bytes() == outer_bytes and header_path.read_bytes() == header_bytes)
    report['passed'] = all(run['passed'] for run in report['runs'].values()) and report['source_unchanged_during_test']
    (out / 'REGRESSION.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('passed=' + str(report['passed']) + ' output=' + str(out))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
