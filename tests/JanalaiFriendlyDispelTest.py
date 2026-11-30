#!/usr/bin/env python3
"""Exercise actual Jan'alai friendly-dispel policy and shared cast gate in WSL.

ActiveInstance, AllowsFriendlyDispel and the complete BossBurstControl AllowCast
are extracted verbatim. Cleanse and Blessing of Protection effects come from
the repository Spell.sql; world APIs and unrelated encounter gates are explicit
doubles. This is not a full-core build or a live spell-effect test.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from CombatDecisionLayersTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    manifest = []

    def take(path, marker):
        value = block(path.read_text(encoding='utf-8-sig'), marker)
        manifest.append({'file': str(path), 'symbol': marker.strip(),
                         'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    tactics = module / 'playerbot/JanalaiTactics.h'
    shared = '\n'.join(take(tactics, marker) for marker in (
        '    inline instance_zulaman* ActiveInstance(',
        '    inline bool AllowsFriendlyDispel(',
    ))
    gate = take(module / 'playerbot/BossBurstControl.h', '    inline bool AllowCast(')
    assert gate.index('!janalai::AllowsFriendlyDispel(') < gate.index('targetadmission::IsManualOpening(')
    # The same gate is registered in PlayerbotAI and reached by native spell
    # CheckCast, so direct FSM casts and ordinary action casts share admission.
    playerbot = (module / 'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    native = (core / 'src/game/Spells/Spell.cpp').read_text(encoding='utf-8-sig')
    assert 'Spell::BotCastGateProvider() = &ai::bossburst::AllowCast;' in playerbot
    assert '!BotCastGateProvider()(m_caster, m_spellInfo, m_CastItem, m_targets.getUnitTarget(), m_botItemId)' in native

    sql_path = core / 'sql/base/dbc/original_data/Spell.sql'
    sql = sql_path.read_text(encoding='utf-8-sig')
    columns = re.findall(r'^  `([^`]+)`', sql, re.M)
    facts = []
    for match in re.finditer(r'\((4987|10278),', sql):
        begin, cursor, quoted, escaped = match.start() + 1, match.end(), False, False
        while cursor < len(sql):
            char = sql[cursor]
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == "'":
                quoted = not quoted
            elif char == ')' and not quoted:
                break
            cursor += 1
        row = next(csv.reader([sql[begin:cursor]], delimiter=',', quotechar="'", escapechar='\\'))
        if len(row) == len(columns):
            record = dict(zip(columns, row))
            effects = [int(record['Effect' + str(i)]) for i in range(1, 4)]
            facts.append({'id': int(match[1]), 'effects': effects})
    assert {row['id'] for row in facts} == {4987, 10278}
    values = {row['id']: row['effects'] for row in facts}
    assert 38 in values[4987] and 38 not in values[10278]
    manifest.append({'file': str(sql_path), 'actual_spell_effects': facts})
    generated = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    generated = generated.replace('// REAL_JANALAI_POLICY', shared).replace('// REAL_CAST_GATE', gate)
    data = '\n'.join('    ' + ('cleanse' if row['id'] == 4987 else 'protection')
                     + '.Effect[' + str(i) + '] = ' + str(effect) + ';'
                     for row in facts for i, effect in enumerate(row['effects']))
    generated = generated.replace('// REPOSITORY_SPELL_EFFECTS', data)
    with tempfile.TemporaryDirectory(prefix='janalai-friendly-dispel-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiFriendlyDispelTest.cpp', output / 'JanalaiFriendlyDispelTest'
        cpp.write_text(generated, encoding='utf-8')
        (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
        build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
                                '-fsanitize=address,undefined', str(cpp), '-o', str(binary)],
                               capture_output=True, text=True, timeout=60)
        (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr, end='')
            return build.returncode
        run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        (output / 'result.log').write_text(run.stdout + run.stderr, encoding='utf-8')
        print(run.stdout + run.stderr, end='')
        return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
