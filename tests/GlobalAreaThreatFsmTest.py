#!/usr/bin/env python3
"""Execute verbatim FSM area/Seed footprint budgets and threat-only suspension.

World scans, role/mechanic flags and individual per-monster budget answers are
explicit fixtures; this tests the production aggregation/routing, not game AI.
"""
import argparse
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
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source = (args.source or module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    definitions = {
        '// ACTUAL_AREA': '    bool FsmAreaCanAffect(',
        '// ACTUAL_SEED': '    bool WarlockSeedThreatSafe(',
        '// ACTUAL_COORDINATE': '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, float x, float y, float z)',
        '// ACTUAL_ADMITTED': '    static bool AdmittedAreaCast(',
        '// ACTUAL_SUSPEND': '    static bool SuspendUnitOffense(',
        '// ACTUAL_GAUNTLET_SLOW': '    static bool TryGauntletAreaSlow(',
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
        cpp, binary = output / 'actual.cpp', output / 'GlobalAreaThreatFsmTest'
        cpp.write_text(fixture, encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(module),
                                str(cpp), '-o', str(binary)], text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        run = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=20)
        (output / 'results.txt').write_text(run.stdout, encoding='utf-8')
        print(run.stdout, end='')
        return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
