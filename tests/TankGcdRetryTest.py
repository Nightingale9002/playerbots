#!/usr/bin/env python3
"""Exercise complete production CastChecked with deterministic native interfaces.

Run in WSL. This is a casting admission/retiming regression, not game combat.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth, mode = 1, ''
    while depth:
        char, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if char == '\\':
                pos += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-gcd-retry-'))
    output.mkdir(parents=True, exist_ok=True)
    source_path = module / 'playerbot/strategy/DpsFsm.cpp'
    raw = source_path.read_bytes()
    source = raw.decode('utf-8-sig').replace('\r\n', '\n')
    markers = ['    bool Ready(', '    bool CastChecked(', '    bool TryCast(']
    production = '\n\n'.join(block(source, marker) for marker in markers)
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// INSERT_PRODUCTION', production)
    assert generated != fixture and '// INSERT_PRODUCTION' not in generated
    # Each control removes one admission/cache decision from the complete body.
    controls = [
        ('old_gcd_preflight', 's.bot->HasGCD(info) || ', '',
         'active GCD skips native preflight'),
        ('old_cooldown_bypass', 'if (!Ready(s.bot, id))', 'if (!id || !s.bot->HasSpell(id))',
         'real spell cooldown blocks before transient handling'),
        ('old_strategy_retry', 'if (!ai::targetadmission::Allows(s.bot, info, tgt, EFFECT_MASK_ALL, true)) return false;', '',
         'strategy rejection skips preflight and native emission'),
        ('old_revenge_cache', ' || waitingRevenge', '',
         'revenge retries immediately when native reactive state appears'),
    ]
    variants = [('fixed', generated, None)]
    for name, before, after, failure in controls:
        assert production.count(before) == 1, (name, production.count(before))
        variants.append((name, generated.replace(before, after, 1), failure))
    report = {
        'scope': 'Complete production Ready, CastChecked, TryCast; deterministic time, strategy and native interface doubles.',
        'source': {'path': str(source_path), 'sha256': hashlib.sha256(raw).hexdigest()},
        'functions': {marker: hashlib.sha256(block(source, marker).encode()).hexdigest() for marker in markers},
        'limitations': [
            'Synthetic spell metadata and native GCD/power/proc/cooldown/emission interfaces; core Spell implementation is not linked.',
            'Successful admission is not damage, threat gain, a hit, aura application or an executed queued swing.',
            'No complete TickTankFsm, server, database, or game encounter execution.',
        ],
        'compiler': subprocess.check_output(['g++', '--version'], text=True).splitlines()[0],
        'runs': {},
    }
    for name, contents, expected_failure in variants:
        cpp, binary = output / (name + '.cpp'), output / name
        cpp.write_text(contents, encoding='utf-8')
        command = ['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
                   '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(cpp), '-o', str(binary)]
        build = subprocess.run(command, capture_output=True, text=True, timeout=60)
        (output / (name + '_compile.log')).write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr)
            raise SystemExit('Compilation failed: ' + name)
        run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        log = run.stdout + run.stderr
        (output / (name + '_result.log')).write_text(log, encoding='utf-8')
        assert 'AddressSanitizer' not in log and 'runtime error:' not in log, log
        report['runs'][name] = {'compile_exit': build.returncode, 'exit': run.returncode, 'output': log}
        if expected_failure:
            assert run.returncode != 0 and 'FAIL ' + expected_failure in log, (name, log)
            print('PASS negative control ' + name + ': compiled and detected original delay')
        else:
            print(log, end='')
            assert run.returncode == 0, log
    (output / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print('PASS complete production helper, ASan/UBSan, four compiling negative controls')


if __name__ == '__main__':
    main()
