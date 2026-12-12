#!/usr/bin/env python3
"""Run production gem validation/application with inventory and stat-effect doubles."""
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
    source = (root / 'playerbot/PlayerbotFactory.cpp').read_text(encoding='utf-8-sig')
    core = root.parents[1] / 'game/Entities/GemConditions.h'
    condition = extract(core.read_text(), 'inline bool GemColorsMeetCondition(')
    helpers = extract(source, 'void AddGemColors(') + '\n' + extract(source, 'std::optional<GemPlan> FixedGemPlan(')
    fill = extract(source, 'uint32 PlayerbotFactory::FillGems(')
    start = fill.index('    uint32 insertedGems = 0;')
    stop = fill.index('    };\n    if (fixedPlan)', start)
    application = fill[start:stop] + '}\n'
    template = Path(__file__).with_suffix('.in.cpp').read_text()
    code = template.replace('@CONDITION@', condition).replace('@HELPERS@', helpers).replace('@APPLY@', application)
    cases = {
        'production': code,
        'negative_stale_items': code.replace('if (uint32(loadout->items[slot]) != (item ? item->GetEntry() : 0))', 'if (false)'),
        'negative_meta_condition': code.replace('if (!GemColorsMeetCondition(*condition, counts.data()))', 'if (false)'),
        'negative_nonempty_gems': code.replace('if (item->GetEnchantmentId(enchantSlot) == bestEnchant)', 'if (item->GetEnchantmentId(enchantSlot))'),
        'negative_bonus_repair': code.replace('if (item->GetEnchantmentId(BONUS_ENCHANTMENT_SLOT) != bonus)', 'if (false)'),
    }
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='fixed-gem-plan-'))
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
        results[name] = dict(returncode=run.returncode, output=(run.stdout + run.stderr).strip())
        assert (run.returncode == 0) == (name == 'production'), (name, results[name])
    receipt = dict(passed=True, scope=__doc__, production_sha256=hashlib.sha256((condition + helpers + application).encode()).hexdigest(), results=results)
    (out / 'REGRESSION.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
