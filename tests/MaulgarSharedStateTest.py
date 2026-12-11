#!/usr/bin/env python3
"""Compile or run one combined Maulgar state/policy regression, without a server.

The real shared registry runs across 14 workers and two translation units. The
existing production policy fixture supplies explicit world doubles; neither
suite simulates navigation, spell hits, threat transfer, or a boss encounter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--compile-only', action='store_true')
    mode.add_argument('--run-only', action='store_true')
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    binary = output / 'maulgar-shared-state-test'
    manifest = output / 'manifest.json'
    if not args.run_only:
        subprocess.run([sys.executable, str(root / 'tests/MaulgarCombatPolicyTest.py'),
                        '--compile-only', '--output-dir', str(output / 'policy')], check=True)
        source = root / 'tests/MaulgarSharedStateTest.cpp'
        peer = output / 'peer.cpp'
        peer.write_text('#define MAULGAR_STATE_PEER\n#include "' + source.as_posix() + '"\n', encoding='utf-8')
        common = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                  '-fsanitize=address,undefined', '-fno-pie', '-pthread', '-I', str(root)]
        inputs = [(source, 'state.o', []), (peer, 'peer.o', []),
                  (output / 'policy/fixture.cpp', 'policy.o',
                   ['-Dmain=MaulgarPolicyMain', '-Wno-unused-parameter', '-Wno-missing-field-initializers'])]
        for path, name, flags in inputs:
            subprocess.run(common + flags + ['-c', str(path), '-o', str(output / name)], check=True)
        subprocess.run(['g++', '-fsanitize=address,undefined', '-no-pie', '-pthread',
                        *[str(output / name) for _, name, _ in inputs], '-o', str(binary)], check=True)
        files = [root / 'playerbot/EncounterStateStore.h', root / 'playerbot/encounters/maulgar/state_store.h',
                 root / 'playerbot/encounters/maulgar/maulgar.h', root / 'playerbot/encounters/maulgar/maulgar.cpp', source]
        manifest.write_text(json.dumps(dict(binary_sha256=hashlib.sha256(binary.read_bytes()).hexdigest(),
                                           sources={str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in files}), indent=2), encoding='utf-8')
        print('Combined regression compiled:', binary, flush=True)
    if not args.compile_only:
        expected = json.loads(manifest.read_text(encoding='utf-8'))
        assert hashlib.sha256(binary.read_bytes()).hexdigest() == expected['binary_sha256']
        with (output / 'test_once.json').open('x', encoding='utf-8') as guard:
            json.dump(dict(started=time.time(),authorized_runs=1,binary_sha256=expected['binary_sha256']), guard)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
