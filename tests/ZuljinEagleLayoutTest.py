#!/usr/bin/env python3
"""Run the production Eagle seat planner with explicit terrain/path fixtures."""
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
parser.add_argument('--negative-spread', action='store_true')
args = parser.parse_args()
out = args.output_dir or Path(tempfile.mkdtemp(prefix='zuljin-layout-'))
out.mkdir(parents=True, exist_ok=True)
source = (Path(__file__).resolve().parents[1] / 'playerbot/EncounterPositioning.h').read_text()
planner = block(source, '            inline bool ZuljinEagleSlot(')
if args.negative_control:
    planner = planner.replace('if (aSpread && a.radius != b.radius) return a.radius > b.radius;', '')
if args.negative_spread:
    planner = planner.replace('if (separation < spread) continue;', '')
template = Path(__file__).with_suffix('.in.cpp').read_text()
fixture = template.replace('@PLANNER@', planner)
(out / 'fixture.cpp').write_text(fixture)
subprocess.run(['g++', '-std=c++17', '-O0', str(out / 'fixture.cpp'), '-o', str(out / 'fixture')], check=True)
result = subprocess.run([str(out / 'fixture')], text=True, capture_output=True)
(out / 'result.json').write_text(json.dumps({'exit_code': result.returncode, 'stdout': result.stdout,
    'stderr': result.stderr, 'negative_control': args.negative_control,
    'limits': 'Production assignment; terrain, spell ranges and navmesh completion are fixtures, not live map validation.'}, indent=2))
print(result.stdout, result.stderr)
raise SystemExit(result.returncode)
