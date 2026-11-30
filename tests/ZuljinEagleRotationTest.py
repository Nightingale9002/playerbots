#!/usr/bin/env python3
"""Exercise the real Hunter FSM and post-class Eagle damage dispatch.

Native casting, consumable readiness and ordinary class actions are explicit
fixture boundaries. This checks scheduling, not live resource or spell effects.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from KaelthasPhoenixPolicyTest import block

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--negative-control', action='store_true')
args = parser.parse_args()
out = args.output_dir or Path(tempfile.mkdtemp(prefix='zuljin-rotation-'))
out.mkdir(parents=True, exist_ok=True)
source = (Path(__file__).resolve().parents[1] / 'playerbot/strategy/DpsFsm.cpp').read_text()
assert 'EagleDamageSpells' not in block(source, '    static DamageLayerResult TryDamageLayers('), 'Eagle damage must not preempt the ordinary class rotation'
hunter = block(source, '    ai::dpsfsm::TickResult TickHunterFsm(')
# Diagnostic printing has no scheduling side effects and requires real native
# weapon timers. Everything before and after that log block stays verbatim.
diag = block(hunter, '        if (TP(m, "hunter_diag", 0.0) >= 1.0)')
hunter = hunter.replace(diag, '')
start = source.index('                ai::dpsfsm::TickResult fsmResult =')
end = source.index('                ManaLogTick(m, bot);', start)
dispatch = source[start:end]
if args.negative_control:
    dispatch = 'if (TryZuljinEagleDamage(ai,m,s)) return ai::dpsfsm::TickResult::Acted;\n' + dispatch
fixture = Path(__file__).with_suffix('.in.cpp').read_text()
for name, code in {
    'EVAL_HUNTER': block(source, '    State EvalHunter('),
    'HUNTER': hunter,
    'EAGLE_DAMAGE': block(source, '    static bool TryZuljinEagleDamage('),
    'DISPATCH': dispatch,
}.items():
    fixture = fixture.replace('@' + name + '@', code)
(out / 'fixture.cpp').write_text(fixture)
subprocess.run(['g++', '-std=c++17', '-O0', str(out / 'fixture.cpp'), '-o', str(out / 'fixture')], check=True)
result = subprocess.run([str(out / 'fixture')], text=True, capture_output=True)
(out / 'result.json').write_text(json.dumps({'exit_code': result.returncode, 'stdout': result.stdout,
    'stderr': result.stderr, 'negative_control': args.negative_control}, indent=2))
print(result.stdout, result.stderr)
raise SystemExit(result.returncode)
