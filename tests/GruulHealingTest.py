#!/usr/bin/env python3
"""Run actual Gruul health goals, stationary heal dispatch and scatter tail.

Game objects and the heal executor are doubles; movement arbitration is native.
This does not simulate native healing, range/LOS, GCD or a dungeon fight.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--output-dir', type=Path)
    args = ap.parse_args()
    root = Path(__file__).resolve().parents[1]
    strategy = (root/'playerbot/GruulStrategy.cpp').read_text(encoding='utf-8-sig')
    fsm = (root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    goals = '\n'.join(extract(strategy, m) for m in ('bool PreparingShatter(', 'float HealthGoal('))
    dispatch = extract(fsm, 'bool TickStationaryEncounterHealing(')
    tail = strategy[strategy.rindex('        if(s->scatter)'):strategy.rindex('        return SupportThreat')]
    code = Path(__file__).with_suffix('.in.cpp').read_text().replace('// INSERT_GOALS', goals)
    code = code.replace('// INSERT_DISPATCH', dispatch).replace('// INSERT_TAIL', tail)
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-healing-'))
    out.mkdir(parents=True, exist_ok=True)
    cases = {
        'production': code,
        'negative_no_normal_heals': code.replace('(void)DispatchHealFsm(ai,m,bot);', ''),
        'negative_movement_owner': code.replace('MovementOwner::Ordinary);', 'MovementOwner::BossMechanic);'),
        'negative_moving_heal': code.replace(' || bot->IsMoving()', ''),
        'negative_no_scatter_heals': code.replace('!dpsfsm::TickStationaryEncounterHealing(ai)', 'true'),
        'negative_no_preheal': code.replace('PreparingShatter(healer)?100.0f:90.0f', '90.0f'),
        'negative_no_off_topup': code.replace('if(patient==Off(healer,*s,Main(healer,*s)))return 100.0f;', ''),
    }
    results = {}
    for name, content in cases.items():
        if name != 'production':
            assert content != code, name
        cpp, binary = out/(name+'.cpp'), out/name
        cpp.write_text(content)
        build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
            '-fno-omit-frame-pointer', '-no-pie', '-I'+str(root), '-I'+str(root.parents[1]),
            str(cpp), '-o', str(binary)], capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stderr)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = dict(returncode=run.returncode, output=(run.stdout+run.stderr).strip())
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = dict(passed=True, scope=__doc__, strategy_sha256=hashlib.sha256(strategy.encode()).hexdigest(),
        fsm_sha256=hashlib.sha256(fsm.encode()).hexdigest(), results=results)
    (out/'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
