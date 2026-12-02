#!/usr/bin/env python3
"""Exercise production travel cleanup with real core singleton exit callbacks.

Run in local WSL. The optional pre-fix ref is a negative control, not a substitute
for running the current source. Player/point storage collaborators are controlled;
this does not start a world server or validate complete server shutdown.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import resource
import signal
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


def lifecycle(cpp, header):
    clear = extract(cpp, 'void TravelMgr::Clear()')
    load = extract(cpp, 'void TravelMgr::LoadQuestTravelTable()')
    load = load[:load.index('    sLog.outString("Loading trainable spells.");')] + '}\n'
    destructor = extract(header, '~TravelMgr()')
    return clear, load, destructor


def no_core():
    # Only the expected-abort fixture subprocess; server/core settings stay intact.
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--baseline-ref', help='PlayerBots git ref before the teardown fix')
    args = parser.parse_args()
    module = args.source_root.resolve()
    core = module.parents[2]
    out = (args.output_dir or Path(tempfile.mkdtemp(prefix='travel-shutdown-'))).resolve()
    out.mkdir(parents=True, exist_ok=True)
    cpp = (module / 'playerbot/TravelMgr.cpp').read_text(encoding='utf-8-sig')
    header = (module / 'playerbot/TravelMgr.h').read_text(encoding='utf-8-sig')
    sources = {'current': lifecycle(cpp, header)}
    if args.baseline_ref:
        def old(path):
            return subprocess.check_output(
                ['git', '-C', str(module), 'show', args.baseline_ref + ':' + path], text=True)
        sources['baseline'] = lifecycle(old('playerbot/TravelMgr.cpp'), old('playerbot/TravelMgr.h'))
    template = Path(__file__).with_suffix('.cpp').read_text(encoding='utf-8')
    manifest = {'baseline_ref': args.baseline_ref, 'sources': {}, 'results': []}
    for version, (clear, load, destructor) in sources.items():
        manifest['sources'][version] = {
            name: hashlib.sha256(value.encode()).hexdigest()
            for name, value in [('Clear', clear), ('LoadPrefix', load), ('Destructor', destructor)]}
        generated = template.replace('// INSERT_PRODUCTION_DESTRUCTOR', destructor)
        generated = generated.replace('// INSERT_PRODUCTION_FUNCTIONS', clear + '\n' + load)
        source = out / (version + '.cpp')
        source.write_text(generated, encoding='utf-8')
        for branch in ('tbc', 'zero'):
            target = out / (version + '_' + branch)
            command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
                       '-fsanitize=undefined', '-fno-sanitize-recover=all',
                       '-I', str(core / 'src/framework'), '-I', str(core / 'src/shared'),
                       str(source), str(core / 'src/framework/Policies/ObjectLifeTime.cpp'),
                       '-o', str(target)]
            if branch == 'zero':
                command.append('-DMANGOSBOT_ZERO')
            build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            (out / (target.name + '_compile.log')).write_text(build.stdout, encoding='utf-8')
            if build.returncode:
                raise RuntimeError(target.name + ' compile failed:\n' + build.stdout)
            for mode in ('late-accessor', 'early-accessor', 'empty', 'runtime', 'repeat'):
                run = subprocess.run([str(target), mode], text=True, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, preexec_fn=no_core)
                (out / (target.name + '_' + mode + '.log')).write_text(run.stdout, encoding='utf-8')
                expected = -signal.SIGABRT if version == 'baseline' and mode != 'early-accessor' else 0
                ok = run.returncode == expected
                if expected:
                    ok = ok and 'Dead Reference' in run.stdout
                else:
                    ok = ok and 'PASS checks=' in run.stdout
                if version == 'current':
                    counts = re.search(r'accesses=(\d+) before_exit=(\d+)', run.stdout)
                    ok = ok and counts is not None and counts[1] == counts[2]
                manifest['results'].append({'version': version, 'branch': branch, 'scenario': mode,
                                            'exit': run.returncode, 'expected': expected, 'ok': ok})
                (out / 'result.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
                if not ok:
                    raise RuntimeError(target.name + '/' + mode + ' failed:\n' + run.stdout)
    results = manifest['results']
    print('PASS: %d current process exits; %d baseline scenarios (%d expected SIGABRT)' % (
        sum(r['version'] == 'current' for r in results),
        sum(r['version'] == 'baseline' for r in results),
        sum(r['expected'] == -signal.SIGABRT for r in results)))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
