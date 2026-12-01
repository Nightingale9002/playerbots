#!/usr/bin/env python3
"""Run the complete production tank maintenance path against explicit native doubles.

Run with WSL python3/g++; queue admission is not swing execution or game threat.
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
    parser.add_argument('--fixed-only', action='store_true',
                        help='Compile and run only the unchanged production extraction once.')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-heroic-strike-'))
    output.mkdir(parents=True, exist_ok=True)
    source_path = module / 'playerbot/strategy/DpsFsm.cpp'
    raw = source_path.read_bytes()
    source = raw.decode('utf-8-sig').replace('\r\n', '\n')
    markers = ['    bool NoGcd(', '    bool Ready(', '    bool CastChecked(',
               '    bool TryCast(', '    bool CastFirst(', '    int SpellCost(',
               '    bool TrySwing(', '    bool CastSelfCentered(', '    static bool TankMaintain(']
    functions = {marker: block(source, marker) for marker in markers}
    production = '\n\n'.join(functions.values())
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// INSERT_PRODUCTION', production)
    assert generated != fixture and '// INSERT_PRODUCTION' not in generated
    # Each control changes a production decision, still compiles the complete
    # methods and runs the identical behavioral assertions through native gates.
    no_heroic = 'if ((aoe && queueSwing("cleave")) || queueSwing("heroic strike"))'
    no_reserve = 'rage >= reserve + SpellCost(ai, m, name)'
    early_cleave = '            else if (CastFirst(ai, m, s, { "shield slam" }))'
    controls = [
        ('without_heroic', no_heroic, 'if (aoe && queueSwing("cleave"))',
         'single target queues heroic during native GCD'),
        ('early_cleave', early_cleave,
         '            else if (aoe && rage >= SpellCost(ai, m, "cleave")\n'
         '                && TrySwing(ai, m, s, "cleave"))\n'
         '                acted = true;\n' + early_cleave,
         'core action wins before queued swing'),
        ('without_reserve', no_reserve, 'rage >= SpellCost(ai, m, name)',
         'stored rage below metadata reserve boundary does not queue'),
    ]
    variants = [('fixed', generated, None)]
    for name, before, after, failure in ([] if args.fixed_only else controls):
        assert production.count(before) == 1, (name, production.count(before))
        variants.append((name, generated.replace(before, after, 1), failure))
    report = {
        'scope': 'Complete production TankMaintain for WarriorProt and Bear, plus eight casting/cost/queue helpers, verbatim extraction.',
        'source': {'path': str(source_path), 'sha256': hashlib.sha256(raw).hexdigest()},
        'functions': {name: hashlib.sha256(code.encode()).hexdigest() for name, code in functions.items()},
        'limitations': [
            'Synthetic spell metadata and explicit world/learned-rank/aura/radius interfaces; no database or map is loaded.',
            'Native GCD, cooldown, stored-rage power, proc, queue, preflight and emission are deterministic doubles; core Spell is not linked.',
            'Bear spell IDs, costs and cooldown metadata are synthetic fixture inputs, not DBC verification; Faerie Fire upkeep is an explicit aura/world double calling the extracted TryCast.',
            'Successful queued admission never spends swing rage, executes a swing, creates damage/threat, or measures game TPS.',
            'Complete TankMaintain is exercised for WarriorProt and Bear; no complete TickTankFsm/server/game encounter execution or game-observed cooldown timing.',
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
            print('PASS negative control ' + name + ': compiled and behavioral regression detected')
        else:
            print(log, end='')
            assert run.returncode == 0, log
    (output / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print('PASS complete TankMaintain, native admission doubles, ASan/UBSan, '
          + ('fixed extraction only' if args.fixed_only else 'three compiling negative controls'))


if __name__ == '__main__':
    main()
