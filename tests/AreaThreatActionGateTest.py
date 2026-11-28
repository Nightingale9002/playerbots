#!/usr/bin/env python3
"""Run production legacy action threat gates against explicit action/world fixtures."""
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
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    generic = root / 'playerbot/strategy/generic'
    combat = (generic / 'CombatStrategy.cpp').read_text(encoding='utf-8-sig')
    threat = (generic / 'ThreatStrategy.cpp').read_text(encoding='utf-8-sig')
    engine = (root / 'playerbot/strategy/FsmStrategyActions.cpp').read_text(encoding='utf-8-sig')
    fixture = (root / 'tests/AreaThreatActionGateTest.in.cpp').read_text(encoding='utf-8')
    sections = {
        '// ACTUAL_WAIT_HELPER': extract(combat, 'bool WaitForAttackStrategy::ShouldWait(PlayerbotAI* ai, SpellEntry const*'),
        '// ACTUAL_WAIT_PUBLIC': extract(combat, 'bool WaitForAttackStrategy::ShouldWait(PlayerbotAI* ai)'),
        '// ACTUAL_WAIT_TIME': extract(combat, 'uint8 WaitForAttackStrategy::GetWaitTime('),
        '// ACTUAL_WAIT_MULTIPLIER': extract(combat, 'float WaitForAttackMultiplier::GetValue('),
        '// ACTUAL_THREAT_MULTIPLIER': extract(threat, 'float ThreatMultiplier::GetValue('),
    }
    shared = extract(engine, 'bool ai::dpsfsm::detail::TickRegisteredActions(')
    start = shared.index('if ((!spell || !IsPositiveSpell(spell))')
    end = shared.index('return false;', start) + len('return false;')
    sections['// ACTUAL_ENGINE_GUARD'] = shared[start:end]
    for marker, body in sections.items():
        fixture = fixture.replace(marker, body)
    with tempfile.TemporaryDirectory(prefix='area-action-gates-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'actual.cpp', output / 'AreaThreatActionGateTest'
        cpp.write_text(fixture, encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                                str(cpp), '-o', str(binary)], text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=20)
        (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
