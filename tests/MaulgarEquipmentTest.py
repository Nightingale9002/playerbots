#!/usr/bin/env python3
"""Run the production equipment-role selector against locked encounter duties."""
import argparse
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path
from TankPullOrdersTest import extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = (root / 'playerbot/BotSpecialization.cpp').read_text(encoding='utf-8-sig')
    selector = extract(source, 'static uint8 FixedEquipmentTab(')
    template = Path(__file__).with_suffix('.in.cpp').read_text()
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='maulgar-equipment-'))
    out.mkdir(parents=True, exist_ok=True)
    cases = {
        'production': selector,
        'negative_owner': selector.replace('owner->second == bot->GetGUIDLow()', 'owner->second != bot->GetGUIDLow()'),
        'negative_locked_plan': selector.replace('ai::encountergroup::ReadyPlan(bot,ready)', 'false'),
        'negative_dead_krosh': selector.replace('if (!kroshAlive) return spec.talentTab;', ''),
    }
    results = {}
    for name, function in cases.items():
        cpp, binary = out / (name + '.cpp'), out / name
        cpp.write_text(template.replace('// INSERT_PRODUCTION', function))
        subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                        '-fno-omit-frame-pointer', '-no-pie', str(cpp), '-o', str(binary)], check=True)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        results[name] = {'returncode': run.returncode, 'output': (run.stdout + run.stderr).strip()}
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = {'passed': True, 'selector_sha256': hashlib.sha256(selector.encode()).hexdigest(),
               'scope': 'Actual FixedEquipmentTab; ready duties and map actors are doubles; no inventory or live combat test.',
               'results': results}
    (out / 'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
