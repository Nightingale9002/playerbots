#!/usr/bin/env python3
"""Exercise the production boss driver against native movement ownership.

Game objects, navigation and spline execution are explicit doubles. The driver,
scope, movement admission and the short-step lifecycle are production code.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from TankPullOrdersTest import extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    core = root.parents[1]
    files = {
        'DRIVER': (root/'playerbot/EncounterPositioning.h', 'inline bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, Unit* boss'),
        'STEP': (root/'playerbot/EncounterPositioning.h', 'inline std::vector<ai::pullback::Point> BossCarryStep('),
        'AWAY': (root/'playerbot/EncounterPositioning.h', 'inline bool BossCarryStepMovesAway('),
        'NATIVE_RESTART': (core/'game/MotionGenerators/TargetedMovementGenerator.cpp', 'bool ChaseMovementGenerator::RequiresNewPosition('),
        'NATIVE_DISTANCE': (core/'game/MotionGenerators/TargetedMovementGenerator.h', 'float GetTargetDistance('),
        'SCOPE': (core/'game/MotionGenerators/MotionMaster.h', 'class MovementScope'),
        'CHANGE': (core/'game/MotionGenerators/MotionMaster.cpp', 'bool MotionMaster::CanChangeMovement('),
        'RESERVE': (core/'game/MotionGenerators/MotionMaster.cpp', 'bool MotionMaster::ReserveBotMovement('),
    }
    code = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf8')
    hashes = {}
    for name, (path, marker) in files.items():
        body = extract(path.read_text(encoding='utf-8-sig'), marker)
        hashes[name] = hashlib.sha256(body.encode()).hexdigest()
        code = code.replace('@'+name+'@', body + (';' if name == 'SCOPE' else ''))
    cases = {
        'production': code,
        'negative_missing_scope': code.replace('MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);', ''),
        'negative_forced_beat': code.replace('nullptr, requireThreatLead, true', 'nullptr, requireThreatLead, false'),
        'negative_no_steering': code.replace('if (steerHazards && floorBlocked)', 'if (false)'),
        'negative_ignore_admission': code.replace('if (!admitted) { trace(failure);hold();return false; }', ''),
    }
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-carry-driver-'))
    out.mkdir(parents=True, exist_ok=True)
    results = {}
    for name, source in cases.items():
        cpp = out/(name+'.cpp'); binary = out/name
        cpp.write_text(source, encoding='utf8')
        build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
            '-fno-pie', '-no-pie', '-I'+str(root), '-I'+str(core), str(cpp), '-o', str(binary)],
            capture_output=True, text=True)
        (out/(name+'.compile.log')).write_text(build.stdout+build.stderr, encoding='utf8')
        if build.returncode: raise RuntimeError(build.stderr[-4000:])
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = dict(returncode=run.returncode, output=run.stdout+run.stderr)
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = dict(passed=True, sources=hashes, results=results,
        scope='Production boss driver, MotionMaster scope/admission, MovementOwnership and TankCarryPolicy. Navigation, objects and execution are explicit doubles; not native navmesh or fight validation.')
    (out/'REGRESSION.json').write_text(json.dumps(receipt, indent=2), encoding='utf8')
    print(json.dumps(receipt))


if __name__ == '__main__': main()
