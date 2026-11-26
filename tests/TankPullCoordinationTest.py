#!/usr/bin/env python3
"""Run the real merge coordinator and taunt/release functions with controlled combat state."""
from pathlib import Path
import argparse
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    if marker.startswith('struct '):
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-pull-'))
    out.mkdir(parents=True, exist_ok=True)
    split = (root / 'playerbot/strategy/TankSplit.h').read_text(encoding='utf-8-sig')
    dps = (root / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    actions = (root / 'playerbot/strategy/actions/PullActions.cpp').read_text(encoding='utf-8-sig')
    fixture = Path(__file__).with_name('TankPullCoordination.in.cpp').read_text(encoding='utf-8')
    plans = '\n\n'.join(extract(split, name) for name in [
        'struct PullPlan', 'inline std::mutex& PullPlanMutex(', 'inline std::map<uint32, PullPlan>& PullPlans(',
        'inline PullPlan GetPullPlan(', 'inline void SetPullPlan(', 'inline Player* PullOwner(',
        'struct Verdict', 'inline Verdict Decide(', 'inline bool AllowsPullAttack('])
    generated = fixture.replace('// INSERT_PLAN', plans)
    generated = generated.replace('// INSERT_MAINTAIN', extract(dps, 'static void MaintainCoordinatedPull('))
    generated = generated.replace('// INSERT_TAUNT', extract(dps, 'static bool TryHandoffTaunt('))
    generated = generated.replace('// INSERT_COMMAND', '\n\n'.join(extract(actions, name) for name in [
        'bool CanCoordinatePull(', 'unsigned PullHeldCount(', 'bool StartCoordinatedPull(']))
    cpp = out / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    build = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pthread',
                            '-I', str(root), str(cpp), '-o', str(out / 'test')],
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
