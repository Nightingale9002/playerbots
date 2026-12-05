#!/usr/bin/env python3
"""Execute the production bomb grid controller with explicit world/navigation doubles."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--output-dir',type=Path)
a=p.parse_args()
root=Path(__file__).resolve().parents[1]
out=a.output_dir or Path(tempfile.mkdtemp(prefix='janalai-bomb-grid-'))
out.mkdir(parents=True,exist_ok=True)
header=(root/'playerbot/JanalaiBombGrid.h').read_text(encoding='utf-8-sig')
production='\n'.join(line for line in header.splitlines() if not line.startswith('#include') and line!='#pragma once')
code=Path(__file__).with_suffix('.in.cpp').read_text().replace('@PRODUCTION@',production)
cpp,binary=out/'fixture.cpp',out/'test'
cpp.write_text(code)
build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie',str(cpp),'-o',str(binary)],capture_output=True,text=True)
(out/'compile.log').write_text(build.stdout+build.stderr)
if build.returncode:raise RuntimeError(build.stderr)
run=subprocess.run([str(binary)],capture_output=True,text=True)
receipt=dict(passed=run.returncode==0,output=run.stdout+run.stderr,scope='Entire production bomb grid body; world, spells and native navigation explicitly doubled. Not a game/performance test.')
(out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2))
print(json.dumps(receipt))
raise SystemExit(run.returncode)
