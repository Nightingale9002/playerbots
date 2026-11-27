#!/usr/bin/env python3
"""Exercise the production tail-window function and core threat/modifier paths.

The fixture supplies explicit world/spell data. It is not a game encounter test.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, signature):
    begin = source.index(signature)
    brace = source.index('{', begin)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    attack = (module / 'playerbot/strategy/actions/AttackAction.cpp').read_text(encoding='utf-8-sig')
    manager = (core / 'src/game/Combat/ThreatManager.cpp').read_text(encoding='utf-8-sig')
    unit = (core / 'src/game/Entities/Unit.cpp').read_text(encoding='utf-8-sig')
    player = (core / 'src/game/Entities/Player.h').read_text(encoding='utf-8-sig')
    fixture = (module / 'tests/RemainingHealthThreatTest.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// ACTUAL_SPELL_MOD', extract(player, 'template <class T> void Player::ApplySpellMod('))
    generated = generated.replace('// ACTUAL_TOTAL_MODIFIER', extract(unit, 'float Unit::ApplyTotalThreatModifier('))
    generated = generated.replace('// ACTUAL_THREAT_CALC', extract(manager, 'float ThreatCalcHelper::CalcThreat('))
    generated = generated.replace('// ACTUAL_DAMAGE_THREAT', extract(attack, 'float AttackAction::DamageThreat('))
    generated = generated.replace('// ACTUAL_TAIL_WINDOW', extract(attack, 'bool AttackAction::CanFinishWithinTankThreat('))
    with tempfile.TemporaryDirectory(prefix='remaining-health-threat-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'actual.cpp', output / 'RemainingHealthThreatTest'
        cpp.write_text(generated, encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                                str(cpp), '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=60)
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
