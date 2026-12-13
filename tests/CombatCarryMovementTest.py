#!/usr/bin/env python3
"""Execute production combat-carry functions against movement/threat test doubles."""
import argparse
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
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--compiler', default='g++')
    parser.add_argument('--baseline', help='Read production functions from this Git revision (negative control).')
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='combat-carry-'))
    output.mkdir(parents=True, exist_ok=True)

    def read(name):
        if args.baseline:
            return subprocess.check_output(['git', '-C', str(root), 'show', args.baseline + ':' + name]).decode('utf-8')
        return (root / name).read_text(encoding='utf-8-sig')

    dps = read('playerbot/strategy/DpsFsm.cpp')
    movement = read('playerbot/TankCarryMovement.h')
    pull = read('playerbot/strategy/generic/PullStrategy.cpp')
    actions = read('playerbot/strategy/actions/PullActions.cpp')
    functions = '\n\n'.join(extract(dps, name) for name in [
        'static bool TankMovingSpellAllowed(', 'SpellCastResult FsmCast(', 'uint32 TankThreatSequence(', 'void CancelCombatPush(',
        'bool StartCombatPush(', 'static Unit* CombatPushTarget(', 'bool TankChargeOpener(', 'static bool TickCombatPush('])
    moves = '\n\n'.join(extract(movement, 'inline ' + name) for name in [
        'bool Available(', 'Unit* ThreatEnemy(', 'std::vector<ThreatSample> CollectThreat(',
        'bool ThreatSecured(', 'bool BasicThreatSecured(', 'Progress Poll(', 'void Stop(', 'bool FinishEarlyForThreat(', 'bool Launch('])
    request = extract(actions, 'bool PullRequestAction::Execute(')
    assert 'StartCombatPush' not in request and 'combatCarry' not in request
    fixture = Path(__file__).with_name('CombatCarryMovement.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// INSERT_MOVEMENT', moves).replace('// INSERT_DPS', functions)
    gather = '    bool TickTankGather(PlayerbotAI* ai)'
    has_gather = gather in dps
    generated = generated.replace('// INSERT_GATHER', extract(dps, gather) if has_gather else '')
    executor=read('playerbot/BotMovementPrimitives.h')
    generated=generated.replace('// INSERT_BOT_EXECUTOR',extract(executor,'struct PathOptions')+';\n'+extract(executor,'inline bool ExecutePath('))
    generated = generated.replace('// INSERT_CLEAR', extract(pull, 'void PullStrategy::ClearManualPull('))
    generated = generated.replace('// INSERT_MOVE_FACING', extract(read('playerbot/PullbackSafety.cpp'), 'bool MoveFacingEnemy('))
    cpp = output / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    command = [args.compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-I', str(root)]
    if has_gather:
        command += ['-DHAS_TANK_GATHER']
    if 'bool urgent, bool needPrep, bool heldThreatStable)' in functions:
        command += ['-DOLD_CARRY']
    command += [str(cpp), '-o', str(output / 'test')]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
