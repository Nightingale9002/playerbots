#!/usr/bin/env python3
"""Exercise production death learning, persistence, live frontal policy and hazard snapshots.

SQL, world/grid observations and spell-store interfaces are explicit doubles;
this is not a native server/encounter or navigation test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(text, marker):
    begin = text.index(marker)
    brace = text.index('{', begin)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='cleave-learning-'))
    out.mkdir(parents=True, exist_ok=True)
    learner = (module/'playerbot/CleaveLearning.cpp').read_text(encoding='utf-8-sig')
    hazards = (module/'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig')
    recorder = (core/'src/game/Combat/CombatLogRecorder.cpp').read_text(encoding='utf-8-sig')
    startup = (module/'playerbot/PlayerbotAIConfig.cpp').read_text(encoding='utf-8-sig')
    death = extract(recorder, '    void OnDeath(')
    assert death.index('ai::cleave::ObserveDeath(') < death.index('WriteLine(')
    assert 'ObserveDeath' not in extract(recorder, '    void OnDamage(')
    assert startup.index('ai::cleave::Load();') < startup.index('PlayerbotFactory::Init();')
    collection = extract(hazards, '    uint32 BuildHazards(')
    assert 'Cell::VisitAllObjects(bot, searcher, 40.0f)' in collection
    assert 'GetObjectsStore' not in collection
    code = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    parts = {
        '@LEARNER@': '\n'.join(line for line in learner.splitlines() if not line.startswith('#include')),
        '@FRONT@': extract(hazards, '    bool FrontConeHazard('),
        '@BLOCKS@': extract(hazards, '        bool FrontConeBlocks('),
        '@SNAPSHOT@': extract(hazards, 'std::list<HazardPosition> HazardsValue::Calculate()'),
    }
    for marker, part in parts.items():
        code = code.replace(marker, part)
    cpp, binary = out/'cleave.cpp', out/'cleave'
    cpp.write_text(code, encoding='utf-8')
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-variable', '-O1', '-g',
               '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie', '-pthread',
               str(cpp), '-o', str(binary)]
    compile_result = subprocess.run(command, capture_output=True, text=True, timeout=60)
    (out/'compile.log').write_text(compile_result.stdout+compile_result.stderr)
    if compile_result.returncode:
        print(compile_result.stdout+compile_result.stderr)
        return compile_result.returncode
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    (out/'result.log').write_text(run.stdout+run.stderr)
    receipt = dict(scope=__doc__, returncode=run.returncode, output=run.stdout+run.stderr,
                   production_sha256={key: hashlib.sha256(part.encode()).hexdigest() for key, part in parts.items()},
                   integration=['fatal hook precedes log filtering', 'nonfatal hook does not learn',
                                'startup loads observations', 'public bounded grid collection retained'])
    (out/'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(run.stdout+run.stderr, end='')
    return run.returncode


if __name__ == '__main__':
    raise SystemExit(main())
