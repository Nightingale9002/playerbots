#!/usr/bin/env python3
"""Run extracted production loot decisions with explicit world and movement doubles.

Use WSL Ubuntu-20.04 python3 -B. This checks the loot admission/selection/follow
and movement decisions; it does not replay native loot packets or a live game.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    begin = source.index(marker)
    brace = source.index('{', begin)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='loot-in-place-'))
    out.mkdir(parents=True, exist_ok=True)
    markers = {
        'playerbot/LootObjectStack.cpp': [
            'bool LootObject::IsLootPossible(',
            'bool LootObjectStack::CanLoot(',
            'LootObject LootObjectStack::GetLoot(',
            'std::vector<LootObject> LootObjectStack::OrderByDistance('],
        'playerbot/strategy/actions/LootAction.cpp': ['bool LootAction::Execute('],
        'playerbot/strategy/actions/MovementActions.cpp': ['bool MoveToLootAction::Execute('],
        'playerbot/strategy/actions/FollowActions.cpp': ['bool FollowAction::isUseful('],
        'playerbot/strategy/triggers/LootTriggers.cpp': ['bool FarFromCurrentLootTrigger::IsActive('],
        'playerbot/strategy/values/AvailableLootValue.h': ['virtual bool Calculate() override'],
    }
    production, hashes = [], {}
    for path, names in markers.items():
        raw = (root / path).read_bytes()
        hashes[path] = hashlib.sha256(raw).hexdigest()
        source = raw.decode('utf-8-sig').replace('\r\n', '\n')
        for name in names:
            function = extract(source, name)
            if name == 'virtual bool Calculate() override':
                function = function.replace(name, 'bool CanLootValue::Calculate()', 1)
            production.append(function)
    header = (root / 'playerbot/strategy/actions/MovementActions.h').read_text(encoding='utf-8-sig')
    loot_class = extract(header, '    class MoveToLootAction :')
    assert all(name not in loot_class for name in ('corpseTarget', 'corpseProgressAt', 'corpseDistance'))
    template = (root / 'tests/LootInPlaceTest.in.cpp').read_text(encoding='utf-8')
    generated = template.replace('// PRODUCTION_FUNCTIONS', '\n\n'.join(production))
    cpp = out / 'loot_in_place.cpp'
    cpp.write_text(generated, encoding='utf-8')
    binary = out / 'loot_in_place'
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter',
               str(cpp), '-o', str(binary)]
    compiled = subprocess.run(command, capture_output=True, text=True)
    (out / 'compile.log').write_text(compiled.stdout + compiled.stderr, encoding='utf-8')
    if compiled.returncode:
        raise RuntimeError(compiled.stderr)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    (out / 'run.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    if run.returncode:
        raise RuntimeError(run.stdout + run.stderr)

    # Negative controls demonstrate that the actual function bodies, rather than
    # a mirrored policy, detect both missing admission and the direct-action bypass.
    mutations = {
        'missing_corpse_admission': (
            'if (guid.IsCreature() && sServerFacade.GetDistance2d(bot, object) > INTERACTION_DISTANCE)',
            'if (false)'),
        'direct_action_moves_corpse': (
            'if (loot.guid.IsCreature())\n        return false;\n\n    WorldObject *wo',
            'if (false)\n        return false;\n\n    WorldObject *wo'),
    }
    controls = {}
    for name, (old, new) in mutations.items():
        assert generated.count(old) == 1, name
        path = out / (name + '.cpp')
        path.write_text(generated.replace(old, new), encoding='utf-8')
        executable = out / name
        result = subprocess.run(command[:-3] + [str(path), '-o', str(executable)],
                                capture_output=True, text=True)
        (out / (name + '.compile.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
        assert result.returncode == 0, result.stderr
        result = subprocess.run([str(executable)], capture_output=True, text=True)
        (out / (name + '.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
        assert result.returncode != 0, name + ' unexpectedly passed'
        controls[name] = 'rejected'
    summary = {'result': 'PASS', 'production_functions': len(production),
               'output': run.stdout.strip(), 'negative_controls': controls,
               'sha256': hashes,
               'limits': 'Synthetic world/permission/movement doubles; no native packet or game replay.'}
    (out / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({k: v for k, v in summary.items() if k != 'sha256'}, ensure_ascii=False))


if __name__ == '__main__':
    main()
