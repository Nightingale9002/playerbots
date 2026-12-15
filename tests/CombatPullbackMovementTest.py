#!/usr/bin/env python3
"""Execute production combat-pullback functions with movement and navmesh test doubles."""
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
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--compiler', default='g++')
    parser.add_argument('--assignment-negative-control', action='store_true',
                        help='Treat duplicate production assignments as fresh, to verify route restart detection.')
    parser.add_argument('--baseline', help='Read production functions from this Git revision (negative control).')
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='combat-pullback-'))
    output.mkdir(parents=True, exist_ok=True)

    source_bytes = {}

    def read(name):
        if args.baseline:
            return subprocess.check_output(['git', '-C', str(root), 'show', args.baseline + ':' + name]).decode('utf-8')
        if name not in source_bytes:
            source_bytes[name] = (root / name).read_bytes()
        return source_bytes[name].decode('utf-8-sig')

    position = read('playerbot/strategy/actions/PositionAction.cpp')
    safety = read('playerbot/PullbackSafety.cpp')
    pull_actions = read('playerbot/strategy/actions/PullActions.cpp')
    split = read('playerbot/strategy/TankSplit.h')
    movement = read('playerbot/TankCarryMovement.h')
    outer = read('playerbot/PlayerbotAI.cpp')
    for name in ['playerbot/TankCarryPolicy.h', 'playerbot/TankPullOrders.h', 'playerbot/strategy/Event.h']:
        read(name)
    import re
    blocks = {
        '// INSERT_TANKSPLIT_CONSTANT': re.search(r'constexpr float kMinimumThreatLead = [^;]+;', split).group(0),
        '// INSERT_TANKSPLIT': '\n'.join(extract(split, 'inline ' + name) for name in ['float ThreatLead(', 'bool HasSecuredMob(']),
        '// INSERT_PULL_OWNER': '\n'.join(extract(split, 'inline ' + name) for name in ['Player* PullOwner(', 'bool AllowsPullAttack(']),
        '// INSERT_CARRY_THREAT': '\n'.join(extract(movement, 'inline '+name) for name in ['Unit* ThreatEnemy(', 'bool ThreatSecured(', 'bool BasicThreatSecured(']),
        '// INSERT_PATH_ALLOWED': extract(safety, 'bool PlayerPullbackPathAllowed('),
        '// INSERT_MOVE_FACING': extract(safety, 'bool MoveFacingEnemy('),
        '// INSERT_COMMAND': extract(position, '    if (param == "pullback" ||'),
        '// INSERT_SYNC_ASSIGNED': extract(position, 'void ai::SyncAssignedPullback('),
        '// INSERT_TICK': extract(position, 'bool ai::TickPlayerPullback('),
        '// INSERT_EARLY_GATE': extract(position, 'bool ai::TickCombatPlayerPullback(') if 'bool ai::TickCombatPlayerPullback(' in position else 'bool ai::TickCombatPlayerPullback(PlayerbotAI*) { return false; }',
    }
    generated = Path(__file__).with_name('CombatPullbackMovement.in.cpp').read_text(encoding='utf-8')
    for marker, block in blocks.items():
        assert generated.count(marker) == 1, marker
        generated = generated.replace(marker, block)
    if not args.baseline:
        request = extract(pull_actions, 'bool PullRequestAction::Execute(')
        sync = request.index('SyncAssignedPullback(ai)')
        assert request.rindex('strategy->RequestPull(target);', 0, sync) < sync
        assert sync < request.index('PullAction opening(ai);')
        entry = extract(outer, 'void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)')
        dispatch = entry.index('dpsfsm::Update(this, elapsed, minimal);')
        assert entry.index('HandleCommands();') < dispatch
        update = extract(outer, 'void ai::dpsfsm::Update(PlayerbotAI* ai, uint32 elapsed, bool minimal)')
        gate = update.index('ai::TickCombatPlayerPullback(ai)')
        assert update.index('BeginFrame(ai);') < gate
        for marker in ['ai::meleeescape::Tick(', 'dpsfsm::CheckHealCast(', 'dpsfsm::TickSurvival(', 'UpdateAIReaction(', 'CanUpdateAIInternal()']:
            assert gate < update.index(marker), marker
        return_owner = extract(update, 'if (ai::TickCombatPlayerPullback(ai))')
        assert return_owner.index('dpsfsm::TickTankMovingInstants(ai)') < return_owner.index('ai->ResetAIInternalUpdateDelay();')
        assert re.search(r'\breturn\s*;', return_owner)
    cpp = output / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    # Keep assignment and Event production headers intact; only their world/AI
    # dependencies are supplied by the fixture definitions above each include.
    stubs = output / 'stubs'
    for name in ['playerbot/CombatMovementState.h', 'playerbot/strategy/generic/PullStrategy.h',
                 'Globals/ObjectAccessor.h', 'Groups/Group.h', 'Entities/ObjectGuid.h',
                 'Server/WorldPacket.h']:
        path = stubs / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('#pragma once\n', encoding='utf-8')
    if args.assignment_negative_control:
        header = read('playerbot/TankPullOrders.h')
        old = 'return {ObjectAccessor::FindPlayer(claim.owner), false,'
        assert header.count(old) == 1
        (stubs / 'playerbot/TankPullOrders.h').write_text(
            header.replace(old, 'return {ObjectAccessor::FindPlayer(claim.owner), true,'), encoding='utf-8')
    command = [args.compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers', '-O0',
               '-I', str(stubs), '-I', str(root)]
    command += [str(cpp), '-o', str(output / 'test')]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    report = {
        'sources': {name: {'sha256': hashlib.sha256(data).hexdigest()}
                    for name, data in source_bytes.items()},
        'sources_unchanged_during_test': all((root / name).read_bytes() == data for name, data in source_bytes.items()),
        'returncode': result.returncode,
        'assignment_negative_control': args.assignment_negative_control,
        'failed_checks': [line[5:] for line in result.stdout.splitlines() if line.startswith('FAIL ')],
        'superseded_fixture_assumption': '2026-11-28: repeated human commands have new Event identities; only copies of one delivery are duplicates.',
    }
    (output / 'REGRESSION.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if not report['sources_unchanged_during_test']:
        print('sources_unchanged_during_test=False')
        return 1
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
