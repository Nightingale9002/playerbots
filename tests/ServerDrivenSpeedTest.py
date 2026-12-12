#!/usr/bin/env python3
"""Extract production speed routing and verify observer updates without a bot ACK."""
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
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[4])
    parser.add_argument('--output', type=Path)
    parser.add_argument('--compiler', default='g++-10')
    parser.add_argument('--negative-control', action='store_true',
                        help='Restore forced bot speed orders that never reach observers.')
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output or Path(tempfile.mkdtemp(prefix='server-driven-speed-'))
    output.mkdir(parents=True, exist_ok=True)
    sources = {}

    def read(path):
        data = (root / path).read_bytes()
        sources[path] = hashlib.sha256(data).hexdigest()
        return data.decode('utf-8').replace('\r\n', '\n')

    unit = read('src/game/Entities/Unit.cpp')
    header = read('src/game/Entities/Unit.h')
    definitions = '\n'.join(extract(unit, marker) for marker in (
        'struct SetSpeedRateHelper', 'float Unit::GetSpeed(UnitMoveType',
        'void Unit::SetSpeedRate('))
    # The helper declaration ends at its closing brace; keep the production body intact.
    helper = extract(unit, 'struct SetSpeedRateHelper')
    definitions = definitions.replace(helper, helper + ';', 1)
    if args.negative_control:
        guard = ' && !Movement::IsServerDrivenMover(*this)'
        assert definitions.count(guard) == 1, 'Production forced server-driven guard changed'
        definitions = definitions.replace(guard, '', 1)
    declarations = extract(read('src/game/Server/Opcodes.h'), 'enum Opcodes') + ';\n'
    declarations += extract(read('src/game/Entities/Object.h'), 'enum UnitMoveType') + ';\n'
    declarations += '#define MAX_MOVE_TYPE 8\n'
    declarations += extract(header, 'enum ControlledUnitMask') + ';\n'
    declarations += 'typedef const Opcodes SpeedOpcodePair[3];\n'
    declarations += extract(header, 'SpeedOpcodePair SetSpeed2Opc_table') + ';\n'
    declarations += extract(unit, 'float baseMoveSpeed[MAX_MOVE_TYPE]') + ';\n'
    classifier = extract(read('src/game/Movement/MovementCollision.h'),
                         '    inline bool IsServerDrivenMover(')
    fixture = Path(__file__).with_name('ServerDrivenSpeed.in.cpp')
    sources['fixture_template'] = hashlib.sha256(fixture.read_bytes()).hexdigest()
    generated = fixture.read_text(encoding='utf-8').replace('// INSERT_DECLARATIONS', declarations)
    generated = generated.replace('// INSERT_CLASSIFIER', classifier)
    generated = generated.replace('// INSERT_PRODUCTION', definitions)
    (output / 'generated.cpp').write_text(generated, encoding='utf-8')
    (output / 'Common.h').write_text('''#pragma once
#include "Platform/Define.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#define MANGOS_ASSERT assert
''', encoding='utf-8')
    command = [args.compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
               '-Wno-unknown-pragmas', '-Wno-cast-function-type', '-Wno-deprecated-copy',
               '-ffunction-sections', '-fdata-sections', '-O0', '-DENABLE_PLAYERBOTS',
               '-I', str(output), '-I', str(root / 'src/shared'),
               '-I', str(root / 'dep/g3dlite'), '-I', str(root / 'dep/include/utf8cpp'),
               str(output / 'generated.cpp'), '-Wl,--gc-sections', '-o', str(output / 'test')]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(build.stdout, encoding='utf-8')
    (output / 'inputs.json').write_text(json.dumps(dict(source_root=str(root),
        source_sha256=sources, negative_control=args.negative_control,
        compile_command=command, compile_rc=build.returncode), indent=2) + '\n', encoding='utf-8')
    if build.returncode:
        print(build.stdout[:5000])
        return build.returncode
    run = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(run.stdout, encoding='utf-8')
    print(run.stdout, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
