#!/usr/bin/env python3
"""Exercise production strategy mutations and reciprocal queries with thin engine doubles."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def extract(source, signature):
    begin = source.index(signature)
    brace = source.index('{', begin)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = (root / 'playerbot/strategy/Engine.cpp').read_text(encoding='utf-8-sig')
    header = (root / 'playerbot/strategy/Engine.h').read_text(encoding='utf-8-sig')
    strategy = (root / 'playerbot/strategy/Strategy.h').read_text(encoding='utf-8-sig')
    sections = {
        '@ENUM@': extract(strategy, 'enum StrategyType') + ';',
        '@ATOMIC@': re.search(r'std::atomic<int> strategyTypes\{0\};', header).group(),
        '@FUNCTIONS@': '\n\n'.join(extract(source, signature) for signature in (
            'void Engine::addStrategy(', 'bool Engine::removeStrategy(',
            'void Engine::removeAllStrategies(', 'void Engine::UpdateStrategyTypes(',
            'bool Engine::ContainsStrategy(')),
    }
    fixture = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for marker, body in sections.items():
        fixture = fixture.replace(marker, body)
    output = args.output_dir
    output.mkdir(parents=True, exist_ok=True)
    cpp, binary = output / 'actual.cpp', output / 'EngineStrategyTypesTest'
    cpp.write_text(fixture, encoding='utf-8')
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-pthread',
               '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)]
    built = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60)
    (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
    if built.returncode:
        print(built.stdout, end='')
        return built.returncode
    try:
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=30)
        status, log = result.returncode, result.stdout
    except subprocess.TimeoutExpired as error:
        status = 124
        partial = error.stdout or b''
        log = (partial.decode() if isinstance(partial, bytes) else partial)
        log += '\nFAIL: strategy query stalled (30 second watchdog)\n'
    (output / 'results.txt').write_text(log, encoding='utf-8')
    (output / 'evidence.json').write_text(json.dumps({
        'exit_code': status,
        'scope': 'Production enum, atomic member, add/remove/clear/publication/query bodies; '
                 'AI context, callbacks and Init are explicit doubles. No game runtime exercised.',
        'sections_sha256': {key: hashlib.sha256(body.encode()).hexdigest()
                            for key, body in sections.items()},
    }, indent=2) + '\n', encoding='utf-8')
    print(log, end='')
    return status


if __name__ == '__main__':
    raise SystemExit(main())
