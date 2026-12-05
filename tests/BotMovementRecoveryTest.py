#!/usr/bin/env python3
"""Exercise the real shared movement watchdog and pull handoff with world doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from CombatCarryMovementTest import extract

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir', type=Path)
a = p.parse_args()
root = Path(__file__).resolve().parents[1]
project = root.parents[2]
out = a.output_dir or Path(tempfile.mkdtemp(prefix='bot-movement-recovery-'))
out.mkdir(parents=True, exist_ok=True)
motion = (project/'src/game/MotionGenerators/MotionMaster.cpp').read_text(encoding='utf-8-sig')
header = (project/'src/game/MotionGenerators/MotionMaster.h').read_text(encoding='utf-8-sig')
dps = (root/'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
update = extract((root/'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig'), 'void PlayerbotAI::UpdateAI(')
assert update.index('BeginBotMovementUpdate();') < update.index('HandleCommands(')
assert 'TickTankStuck' not in dps
code = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
methods = '\n'.join(extract(motion, name) for name in [
    'void MotionMaster::ForgetBotMotion(', 'void MotionMaster::ResetBotMovement(',
    'void MotionMaster::BeginBotMovementUpdate(', 'void MotionMaster::RecoverStalledBotMovement(',
    'void MotionMaster::RefreshBotMotion(', 'bool MotionMaster::CanChangeMovement(',
    'bool MotionMaster::OwnsBotMovement(', 'void MotionMaster::StopOwnedBotMovement('])
code = code.replace('@SCOPE@', extract(header, 'class MovementScope')+';')
code = code.replace('@METHODS@', methods).replace('@PULL@', extract(dps, 'static bool PlayerPullMovement('))
cases = {
    'production': code,
    'negative_moving_flag': code.replace('|| m_owner->IsNonMeleeSpellCasted(', '|| m_owner->IsMoving() || m_owner->IsNonMeleeSpellCasted('),
    'negative_metadata_only': code.replace('    StopOwnedBotMovement(owner);\n    ResetBotMovement();', '    ResetBotMovement();'),
    'negative_cancel_pullback': code.replace('stale && !stale->IsPlayerPullback() && !state.manualPullbackUntil', 'stale'),
    'negative_healer_pickup': code.replace('&& PlayerbotAI::IsTank(static_cast<Player*>(victim))', ''),
}
results = {}
for name, body in cases.items():
    assert name == 'production' or body != code, name
    cpp, binary = out/(name+'.cpp'), out/name
    cpp.write_text(body, encoding='utf8')
    build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-Wno-unused-parameter', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
        '-I'+str(project/'src/game'), str(cpp), '-o', str(binary)], capture_output=True, text=True)
    (out/(name+'.compile.log')).write_text(build.stdout+build.stderr, encoding='utf8')
    if build.returncode: raise RuntimeError(build.stderr)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
    assert (run.returncode == 0) == (name == 'production'), (name, results[name])
receipt = dict(passed=True, results=results, scope='Verbatim MotionMaster recovery/ownership and PlayerPullMovement. Explicit world/spline doubles; no game test.')
(out/'REGRESSION.json').write_text(json.dumps(receipt, indent=2), encoding='utf8')
print(json.dumps(receipt))
