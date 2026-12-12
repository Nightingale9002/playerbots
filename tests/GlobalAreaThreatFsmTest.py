#!/usr/bin/env python3
"""Execute verbatim FSM area budgets, channel rechecks and Blizzard replacement.

World scans, role/mechanic flags and individual per-monster budget answers are
explicit fixtures; this tests the production aggregation/routing, not game AI.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, signature):
    begin = source.index(signature)
    brace = source.index('{', begin)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    parser.add_argument('--negative-controls', action='store_true')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    spell_header = (module.parents[1] / 'game/Spells/Spell.h').read_text(encoding='utf-8-sig')
    state_start = spell_header.index('enum SpellState\n')
    state_end = spell_header.index('};', state_start) + 2
    fixture = fixture.replace('// ACTUAL_SPELL_STATE', spell_header[state_start:state_end])
    definitions = {
        '// ACTUAL_AREA': '    bool FsmAreaCanAffect(',
        '// ACTUAL_SEED': '    bool WarlockSeedThreatSafe(',
        '// ACTUAL_COORDINATE': '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, float x, float y, float z)',
        '// ACTUAL_ADMITTED': '    static bool AdmittedAreaCast(',
        '// ACTUAL_SUSPEND': '    static bool SuspendUnitOffense(',
        '// ACTUAL_GAUNTLET_SLOW': '    static bool TryGauntletAreaSlow(',
        '// ACTUAL_READY': '    bool Ready(Player* bot, uint32 id)',
        '// ACTUAL_MAGE_AREA': '    bool MageAreaSafe(',
        '// ACTUAL_CAST_ID': '    bool CastIdAt(',
        '// ACTUAL_BLIZZARD_UPGRADE': '    static bool UpgradeBlizzardChannel(',
        '// ACTUAL_CHANNEL_REEVAL': '    static bool TickChannelReeval(',
        '// ACTUAL_CHANNEL_OBSERVER': '    bool CheckChannelCast(',
    }
    for marker, signature in definitions.items():
        fixture = fixture.replace(marker, extract(source, signature))
    admission = (module / 'playerbot/TargetCastAdmission.h').read_text(encoding='utf-8-sig')
    begin = admission.index('        if (AttackAction::IsDamageArea(spell) && AttackAction::IsEliteThreatTarget(target)')
    end = admission.index('\n    }', begin)
    tail = admission[begin:end]
    shortcut = tail.index('        if (star || ')
    budget = tail.index('        // The cast entry admitted', shortcut)
    tail = tail[:shortcut] + tail[budget:]
    fixture = fixture.replace('// ACTUAL_PER_HIT_TAIL', tail)
    with tempfile.TemporaryDirectory(prefix='global-area-threat-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        def run(name, code):
            cpp, binary = output / (name + '.cpp'), output / name
            cpp.write_text(code, encoding='utf-8')
            built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(module),
                                str(cpp), '-o', str(binary)], text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            (output / (name + '.compile.log')).write_text(built.stdout, encoding='utf-8')
            if built.returncode:
                raise RuntimeError(built.stdout)
            result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=20)
            (output / (name + '.results.txt')).write_text(result.stdout, encoding='utf-8')
            return result

        baseline = run('actual', fixture)
        print(baseline.stdout, end='')
        report = {'source_sha256': hashlib.sha256(source.encode()).hexdigest(),
                  'compiled_production': list(definitions.values()) + ['native enum SpellState'],
                  'limits': ['World/individual threat answers and native cast probe/emission are explicit doubles; no server or dungeon test.'],
                  'baseline': baseline.returncode, 'negative_controls': {}}
        if not baseline.returncode and args.negative_controls:
            mutations = {
                'casting_state_only': (
                    '(ch->getState() != SPELL_STATE_CASTING && ch->getState() != SPELL_STATE_CHANNELING)',
                    'ch->getState() != SPELL_STATE_CASTING'),
                'shadow_observer_only': (
                    '(m->spec == Spec::Shadow || bot->getClass() == CLASS_MAGE)',
                    '(m->spec == Spec::Shadow)'),
                'no_blizzard_upgrade': (
                    'return UpgradeBlizzardChannel(ai, m, bot, ch);',
                    'return false && UpgradeBlizzardChannel(ai, m, bot, ch);'),
            }
            for name, (old, new) in mutations.items():
                if fixture.count(old) != 1:
                    raise RuntimeError('Cannot construct negative control: ' + name)
                negative = run(name, fixture.replace(old, new))
                rejected = negative.returncode != 0 and 'FAIL ' in negative.stdout
                report['negative_controls'][name] = rejected
                if not rejected:
                    raise RuntimeError('Behavior checks missed negative control: ' + name)
                print('PASS negative control: ' + name)
        (output / 'REGRESSION.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        return baseline.returncode


if __name__ == '__main__':
    raise SystemExit(main())
