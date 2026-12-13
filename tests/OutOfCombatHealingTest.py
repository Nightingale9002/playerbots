#!/usr/bin/env python3
"""Execute real healing dispatch/recovery functions with explicit executor/world seams.

No server, native spell execution, navigation or full PrepareDecision is simulated.
The complete CanCastSpell and PrepareDecision bodies are integration checks only.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


MODULE = Path(__file__).resolve().parents[1]


def extract(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def integration_checks(ai_source):
    cast = extract(ai_source, 'bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target,')
    prepare = extract(ai_source, 'bool PlayerbotAI::PrepareDecision(')
    return {
        'native_cast_admission_has_no_global_noncombat_recovery_ban': 'IsNonCombatRecovery' not in cast,
        'encounter_healing_pause_remains': 'healingpause::Active(this)' in cast,
        'native_boss_healing_admission_remains': 'bosshealing::Allows(' in cast,
        'recovery_remains_in_prepare_decision': 'dpsfsm::TickNonCombatRecovery(this)' in prepare,
    }


def run_fixture(source, out):
    signatures = (
        '    bool PartyInCombat(Player* bot, bool includeVictim)\n',
        '    static bool HealAnyPatientHurt(PlayerbotAI* ai, BotMem* m, Player* bot)\n',
        '    bool IsNonCombatRecovery(PlayerbotAI* ai)\n',
        '    static bool ManaNeedsRecovery(Player* bot, BotMem* m)\n',
        '    bool NeedsNonCombatRecovery(PlayerbotAI* ai)\n',
        '    static bool HealNeedsDispatch(PlayerbotAI* ai, BotMem* m, Player* bot)\n',
        '    static bool DispatchHealFsm(PlayerbotAI* ai, BotMem* m, Player* bot)\n',
        '    bool TickNonCombatRecovery(PlayerbotAI* ai)\n',
    )
    production = '\n\n'.join(extract(source, signature) for signature in signatures)
    out.mkdir(parents=True, exist_ok=True)
    cpp = out / 'OutOfCombatHealingTest.generated.cpp'
    cpp.write_text(Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8').replace('@PRODUCTION@', production), encoding='utf-8')
    binary = out / 'OutOfCombatHealingTest'
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g1',
               '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)]
    built = subprocess.run(command, capture_output=True, text=True, timeout=60)
    (out / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    result = {'compiled': built.returncode == 0, 'compiler': command,
              'production_sha256': hashlib.sha256(production.encode()).hexdigest()}
    if built.returncode:
        result.update(returncode=built.returncode, output=built.stdout + built.stderr)
        return result
    ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (out / 'result.log').write_text(ran.stdout + ran.stderr, encoding='utf-8')
    result.update(returncode=ran.returncode, output=ran.stdout + ran.stderr)
    return result


def mutations(source):
    for name, marker in (
        ('old_heal_need_combat_gate', '    static bool HealNeedsDispatch(PlayerbotAI* ai, BotMem* m, Player* bot)\n'),
        ('old_heal_dispatch_combat_gate', '    static bool DispatchHealFsm(PlayerbotAI* ai, BotMem* m, Player* bot)\n'),
    ):
        body = extract(source, marker)
        old = 'if (!ai || !m || !bot)'
        assert old in body, f'Current guard missing in {name}'
        yield name, source.replace(body, body.replace(old, 'if (!ai || !m || !bot || !PartyInCombat(bot, false))', 1), 1)
    body = extract(source, '    bool TickNonCombatRecovery(')
    handoff = extract(body, '        if (PlayerbotAI::IsHeal(bot) && HealAnyPatientHurt(ai, m, bot))')
    changed = body.replace(handoff, '', 1)
    yield 'removed_recovery_healing_handoff', source.replace(body, changed, 1)
    changed = body.replace(handoff, 'if (PlayerbotAI::IsHeal(bot) && HealAnyPatientHurt(ai, m, bot)) return false;', 1)
    yield 'old_unconditional_yield_starves_recovery', source.replace(body, changed, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=MODULE / 'playerbot/strategy/DpsFsm.cpp')
    parser.add_argument('--ai-source', type=Path, default=MODULE / 'playerbot/PlayerbotAI.cpp')
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-controls', action='store_true')
    args = parser.parse_args()
    source = args.source.read_text(encoding='utf-8-sig')
    ai_source = args.ai_source.read_text(encoding='utf-8-sig')
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='out-of-combat-healing-'))
    output.mkdir(parents=True, exist_ok=True)
    report = {'source': str(args.source), 'source_sha256': hashlib.sha256(source.encode()).hexdigest(),
              'ai_source': str(args.ai_source), 'ai_source_sha256': hashlib.sha256(ai_source.encode()).hexdigest(),
              'static_checks': integration_checks(ai_source), 'negative_controls': {},
              'limits': ['Real production recovery, patient-needs and dispatch bodies execute.',
                         'HealCore executor result, native world/range/LOS, spell readiness, actions and mana state are explicit seams.',
                         'CanCastSpell and PrepareDecision integration checks are static; no native spells or server simulation.']}
    report['baseline'] = run_fixture(source, output / 'baseline')
    if args.negative_controls and report['baseline']['returncode'] == 0:
        for name, changed in mutations(source):
            result = run_fixture(changed, output / name)
            result['rejected'] = result['compiled'] and result['returncode'] != 0
            report['negative_controls'][name] = result
        # Inject the old predicate only inside the complete method inspected above.
        cast = extract(ai_source, 'bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target,')
        old = 'if (healingpause::RestoresHealth(spellInfo) && (healingpause::Active(this)'
        assert cast.count(old) == 1, 'Native health-restoration guard missing or ambiguous'
        changed_cast = cast.replace(old, 'if (healingpause::RestoresHealth(spellInfo) && ((dpsfsm::IsNonCombatRecovery(this)\n'
                                         '            && Spell::CalculatePowerCost(spellInfo, bot) > 0)\n'
                                         '        || healingpause::Active(this)', 1)
        banned = ai_source.replace(cast, changed_cast, 1)
        report['negative_controls']['old_global_cast_ban_static'] = {
            'rejected': not integration_checks(banned)['native_cast_admission_has_no_global_noncombat_recovery_ban'],
            'scope': 'Static integration mutation only; no claim of executing CanCastSpell.'}
    report['sources_unchanged'] = (source == args.source.read_text(encoding='utf-8-sig')
                                   and ai_source == args.ai_source.read_text(encoding='utf-8-sig'))
    passed = (report['baseline']['returncode'] == 0 and all(report['static_checks'].values())
              and report['sources_unchanged'] and all(item['rejected'] for item in report['negative_controls'].values()))
    report['passed'] = passed
    (output / 'results.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'passed': passed, 'baseline': report['baseline']['output'].strip(),
                      'static_checks': report['static_checks'],
                      'negative_controls': {name: item['rejected'] for name,item in report['negative_controls'].items()},
                      'report': str(output / 'results.json')}, indent=2))
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
