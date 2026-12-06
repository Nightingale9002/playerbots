#!/usr/bin/env python3
"""Run production pull pump/start/end/handoff with explicit world and spell interfaces."""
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
    actions = (root / 'playerbot/strategy/actions/PullActions.cpp').read_text(encoding='utf-8-sig')
    strategy = (root / 'playerbot/strategy/generic/PullStrategy.cpp').read_text(encoding='utf-8-sig')
    pump = (root / 'playerbot/strategy/FsmPullActions.cpp').read_text(encoding='utf-8-sig')
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    definitions = [extract(actions, 'bool ExecutePullLeaf('),
                   extract(strategy, 'void PullStrategy::OnPullStarted('),
                   extract(actions, 'bool PullStartAction::Execute('),
                   extract(actions, 'bool PullEndAction::Execute('),
                   extract(pump, 'bool ai::dpsfsm::TickPull(')]
    gruul = (root / 'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    definitions.append('namespace ai::gruul {\n' + extract(gruul, 'void FinishOpening(') + '\n}')
    tick = extract(gruul, 'bool Tick(PlayerbotAI* ai)')
    assert tick.index('if(!boss->IsInCombat())return false;') < tick.index('FinishOpening(ai,boss);') < tick.index('RefreshTankRoles(bot,*s);')
    # The raid-opening countdown is an external clock; this fixture covers the pull pump.
    definitions = [d.replace('RaidOpeningCountdownHeld(bot, countdown->GetTarget())', 'false')
                   for d in definitions]
    assert all('DoSpecificAction' not in definition for definition in definitions)
    assert 'IsEngineCastLocked' not in actions and 'IsEngineCastLocked' not in strategy
    fixture = fixture.replace('// PRODUCTION_FUNCTIONS', '\n\n'.join(definitions))
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='fsm-pull-'))
    output.mkdir(parents=True, exist_ok=True)
    cpp, binary = output / 'actual.cpp', output / 'FsmPullActionsTest'
    cpp.write_text(fixture, encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-variable', '-Wno-unused-parameter', '-O1', '-g',
                            '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp),
                            '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60)
    (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
    if built.returncode:
        print(built.stdout, end='')
        return built.returncode
    result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=20)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    print('output=' + str(output))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
