#!/usr/bin/env python3
"""Exercise production ready-check dispatch, snapshot lifecycle and role planners.

World, chat transport, SQL lookup and combat detection are explicit doubles.
This is an offline test, not navigation or a live Boss fight.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start)
    depth, end = 1, pos + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compile-only', action='store_true')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='encounter-ready-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def take(path, marker):
        text = block(path.read_text(encoding='utf-8-sig'), marker)
        manifest.append(dict(file=str(path), symbol=marker,
                             sha256=hashlib.sha256(text.encode()).hexdigest()))
        return text

    runtime = root / 'playerbot/EncounterGroupRuntime.cpp'
    helpers = ['Key Scope(', 'bool Eligible(', 'bool Human(',
               'spread::GroupMember DescribeGroupMember(', 'ReadyMember DescribeReadyMember(',
               'std::vector<ReadyMember> ReadyRoster(', 'void RaidSay(',
               'std::string MemberName(', 'std::string ActorName(',
               'void PublishReady(', 'void RefreshReady(', 'void EnsureCombatReady(']
    public = ['void OnReadyCheck(', 'bool ReadyPlan(', 'bool ReadyRole(',
              'bool ReadyPullAllowed(', 'bool ReadyForCheck(']
    state = take(runtime, 'struct ReadyState') + ';'
    ready = '\n'.join(take(runtime, marker) for marker in helpers + public)
    template = (root / 'tests/EncounterReadyPlanTest.in.cpp').read_text(encoding='utf-8')
    pieces = {
        'STATE': state,
        'READY': ready,
        'EQUIPMENT': take(root / 'playerbot/BotSpecialization.cpp', 'static uint8 FixedEquipmentTab('),
        'ROLE': take(root / 'playerbot/PartyPositionCoordinator.h', '    inline uint8 RoleOf('),
        'NATIVE': take(root.parents[1] / 'game/Groups/GroupHandler.cpp',
                       'void WorldSession::HandleRaidReadyCheckOpcode('),
    }
    for name, value in pieces.items():
        template = template.replace('@' + name + '@', value)
    for name in ('EncounterReadyPlan.h', 'EncounterGroupPlan.h', 'EncounterGroups.h'):
        path = root / 'playerbot' / name
        manifest.append(dict(file=str(path), sha256=hashlib.sha256(path.read_bytes().replace(b'\r\n', b'\n')).hexdigest()))
    source = output / 'fixture.cpp'
    source.write_text(template, encoding='utf-8')
    (output / 'sources.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    binary = output / 'test'
    subprocess.run(['g++', '-std=c++17', '-DENABLE_PLAYERBOTS', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                    '-I', str(root), '-I', str(root / 'tests'), str(source), '-o', str(binary)], check=True)
    print('Compiled production fixture:', binary, flush=True)
    if not args.compile_only:
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
