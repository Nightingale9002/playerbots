#!/usr/bin/env python3
"""Compile production chain-CC admission with explicit world/LOS/DBC doubles.

Run in local WSL. This executes the complete ChainCrowdControl.h and verbatim
admission prefixes. It does not execute native target selection, spell impacts,
the full server, or real gameplay.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path,
                        default=Path(__file__).resolve().parents[1])
    parser.add_argument('--header', type=Path, help='alternate helper for negative controls')
    parser.add_argument('--proc-source', type=Path, help='alternate native proc source for negative controls')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = args.source_root.resolve()
    core = root.parents[1] / 'game'
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='chain-cc-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def take(path, marker=None):
        value = path.read_text(encoding='utf-8-sig')
        if marker:
            value = block(value, marker)
        manifest.append({'file': str(path), 'symbol': marker or 'complete header',
                         'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    enums = []
    for path, name in [
        ('SpellEffectDefines.h', 'SpellEffects'),
        ('SpellAuraDefines.h', 'AuraType'),
        ('SpellTargetDefines.h', 'SpellTarget'),
        ('SpellDefines.h', 'SpellAttributesEx2'),
        ('SpellDefines.h', 'SpellAttributesEx5'),
        ('SpellDefines.h', 'SpellModOp'),
    ]:
        source = (core / 'Spells' / path).read_text(encoding='utf-8-sig')
        match = re.search(r'\benum\s+' + re.escape(name) + r'\s*\{', source)
        if not match:
            raise ValueError('Missing native enum: ' + name)
        enums.append(take(core / 'Spells' / path, match.group()) + ';')
    enums.append(take(core / 'Entities/Unit.h', 'enum SpellAuraProcResult') + ';')
    enums.append(take(core / 'Globals/SharedDefines.h', 'enum SpellDmgClass') + ';')
    enums.append(take(core / 'Globals/SharedDefines.h', 'enum Classes') + ';')

    helper = take(args.header or root / 'playerbot/ChainCrowdControl.h')
    helper = re.sub(r'^\s*#(?:include|pragma)[^\n]*\n', '', helper, flags=re.MULTILINE)
    burst = take(root / 'playerbot/BossBurstControl.h', '    inline bool AllowCast(')
    target = take(root / 'playerbot/TargetCastAdmission.h', '    inline bool Allows(Unit* caster,')
    guard = re.compile(r'if\s*\(!chaincc::Allows\(caster,\s*spell,\s*\w+\)\)\s*return false;')
    prefixes = {}
    for name, source in [('BURST', burst), ('TARGET', target)]:
        matches = list(guard.finditer(source))
        assert len(matches) == 1, name + ': exactly one chain-CC gate required'
        assert source.index('IsManualOpening(') < matches[0].start(), name + ': manual opener must precede chain-CC'
        assert 'return true;' in source[source.index('IsManualOpening('):matches[0].start()]
        prefix = source[:matches[0].end()] + '\n        return true;\n    }'
        # The prefix is production code; only the unrelated continuation is elided.
        prefixes['// ACTUAL_' + name + '_PREFIX'] = prefix
    assert 'IsReservedOpening(' in prefixes['// ACTUAL_TARGET_PREFIX']
    assert '#include "playerbot/ChainCrowdControl.h"' in (
        root / 'playerbot/TargetCastAdmission.h').read_text(encoding='utf-8-sig')

    # Preserve only each native case prefix through random secondary selection.
    # The rest of damage copying/charge processing is outside admission's scope.
    proc_path = args.proc_source or core / 'Spells/UnitAuraProcHandler.cpp'
    proc = proc_path.read_text(encoding='latin1')
    manifest.append({'file': str(proc_path), 'symbol': 'proc case prefixes',
                     'sha256': hashlib.sha256(proc_path.read_bytes()).hexdigest()})
    proc_prefixes = {}
    for name, start, ids in [('HASTE', 'case 13877:', [13877, 33735]),
                             ('DUMMY', 'case 12328:', [12328, 18765, 35429])]:
        begin = proc.index(start)
        end = proc.index('target = SelectRandomUnfriendlyTarget(pVictim);', begin)
        end += len('target = SelectRandomUnfriendlyTarget(pVictim);')
        prefix = proc[begin:end]
        for spell_id in ids:
            assert 'case ' + str(spell_id) + ':' in prefix
        proc_prefixes['// ACTUAL_' + name + '_PROC_PREFIX'] = prefix

    fixture = (root / 'tests/ChainCrowdControlTest.in.cpp').read_text(encoding='utf-8')
    replacements = {
        '// ACTUAL_NATIVE_ENUMS': '\n'.join(enums),
        '// ACTUAL_DAMAGE_CLASSIFIER': take(core / 'Spells/SpellMgr.h', 'inline bool IsSpellEffectDamage('),
        '// ACTUAL_NATIVE_CHAIN_RANGE': take(core / 'Spells/SpellMgr.h', 'inline void GetChainJumpRange(').replace(
            'GetChainJumpRange(', 'NativeGetChainJumpRange(', 1),
        '// ACTUAL_CHAIN_CC_HEADER': helper,
        '// ACTUAL_DISPEL_GATE': take(root / 'playerbot/TargetCastAdmission.h', '    inline bool AllowsDispelTarget('),
        **prefixes,
        **proc_prefixes,
    }
    for marker, body in replacements.items():
        assert fixture.count(marker) == 1, marker
        fixture = fixture.replace(marker, body)
    cpp, binary = output / 'actual.cpp', output / 'ChainCrowdControlTest'
    cpp.write_text(fixture, encoding='utf-8')
    (output / 'manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding='utf-8')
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
    print('wiring_checks=passed (manual ordering, reservation and helper include)')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
