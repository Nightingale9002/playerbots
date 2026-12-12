#!/usr/bin/env python3
"""Count production fixed-gear refresh work with inventory/gem transaction doubles."""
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
    source = (root / 'playerbot/BotSpecialization.cpp').read_text(encoding='utf-8-sig')
    start = source.index('    using FixedGearRefreshStamp =')
    stop = source.index('\n}\n\nbool UpdateFixedBotGear(', start)
    production = extract(source, 'uint32 FixedGearCacheKey(') + '\n' + source[start:stop] + '\n' + extract(source, 'bool UpdateFixedBotGear(')
    template = Path(__file__).with_suffix('.in.cpp').read_text()
    code = template.replace('@PRODUCTION@', production)
    cases = {
        'production': code,
        'negative_repeat_gems': code.replace('if(previous!=fixedGearRefresh.end() && previous->second==stamp)', 'if(false)'),
        'negative_gem_change': code.replace('stamp[offset+2+i]=gem;', 'stamp[offset+2+i]=0;'),
        'negative_phase_change': code.replace('stamp[1]=loadout;', 'stamp[1]=0;'),
        'negative_gem_plan_change': code.replace('stamp[3]^=gemRevision;', 'stamp[3]^=0;'),
    }
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='fixed-gear-refresh-'))
    out.mkdir(parents=True, exist_ok=True)
    results = {}
    for name, content in cases.items():
        assert name == 'production' or content != code
        cpp, binary = out / (name + '.cpp'), out / name
        cpp.write_text(content)
        build = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                                '-fno-omit-frame-pointer', '-no-pie', str(cpp), '-o', str(binary)], capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stderr)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = {'returncode': run.returncode, 'output': (run.stdout + run.stderr).strip()}
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = {'passed': True, 'production_sha256': hashlib.sha256(production.encode()).hexdigest(),
               'scope': __doc__, 'results': results}
    (out / 'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
