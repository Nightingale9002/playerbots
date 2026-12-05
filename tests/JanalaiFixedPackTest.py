#!/usr/bin/env python3
"""Execute verbatim Janalai fixed-pack helpers with explicit world/cast fixtures.

Run in WSL Ubuntu-20.04. This exercises actual production function bodies with
ASan/UBSan; it is not a full FSM, navigation, spell-effect or live encounter test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from IllhoofAoeTest import extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    paths = {name: module / 'playerbot' / (name + '.h') for name in (
        'JanalaiTactics', 'JanalaiSlows', 'EncounterPositioning')}
    sources = {name: path.read_text(encoding='utf-8') for name, path in paths.items()}
    definitions = {}

    def get(name, marker):
        body = extract(sources[name], marker)
        definitions[marker.strip()] = hashlib.sha256(body.encode()).hexdigest()
        return body

    tactics = '\n\n'.join(get('JanalaiTactics', marker) for marker in (
        '    inline bool IsHatcher(',
        '    inline instance_zulaman* ActiveInstance(',
        '    inline bool Center(',
        '    inline std::vector<Creature*> ArenaCreatures(',
        '    inline bool OnPlatform(',
        '    inline std::vector<Creature*> Hatchlings(Player* bot)\n    {',
        '    inline bool SecondFormation(',
        '    inline bool ReceivingPoint(',
        '    inline float FormationAngle(',
        '    inline bool PickupPoint(',
        '    inline bool IsPackCaster(',
        '    inline bool AtPickupPoint(',
        '    inline bool UnslowedHatchling(',
        '    inline bool HeldBy(',
        '    inline bool HoldAgainstHatchlings(',
        '    inline bool DamageTargetCollected(',
        '    inline bool CollectorAwaitingHatchlings(',
        '    inline bool CollectorRecovering(',
    ))
    positioning = '\n\n'.join(get('EncounterPositioning', marker) for marker in (
        '            inline std::vector<Player*> ZulAmanMembers(',
        '            inline bool ZulAmanGround(',
        '            inline bool JanalaiPickupSlot(',
    ))
    slows = re.search(r'    constexpr unsigned MinSlowTargets = \d+;', sources['JanalaiSlows']).group(0)
    slows += '\n\n' + '\n\n'.join(get('JanalaiSlows', marker) for marker in (
        '    inline unsigned CountUnslowed(',
        '    inline bool TryImprovedBlizzard(',
    ))
    dispatch = get('EncounterPositioning', '            inline bool ZulAmanSlot(')
    interrupt = get('EncounterPositioning', '            inline bool ZulAmanMayInterrupt(')
    static_checks = {
        'remaining_members_use_shared_fixed_rays': 'return JanalaiPickupSlot(bot, boss, out);' in dispatch,
        'hunter_has_persistent_side_seat': 'janalai::HunterPoint(bot, sx, sy, sz)' in dispatch,
        'tank_dispatch_uses_fixed_pickup_point': 'else if (!janalai::PickupPoint(bot, sx, sy, sz)) return false;' in dispatch,
        'main_tank_dispatch_keeps_center': 'if (bot == tanks.main)' in dispatch and
            'if (!janalai::Center(bot, sx, sy, sz)) return false;' in dispatch,
        'pursuit_no_longer_drives_positions_or_interrupts': 'JanalaiPursued(' not in sources['EncounterPositioning'],
        'janalai_interrupt_checks_unarrived_non_tank': '!PlayerbotAI::IsTank(bot) && ZulAmanSlot(bot, fight, slot)' in interrupt,
    }
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    # This positional/rank fixture has no ignore rules; dedicated AOE tests cover bit 128.
    template = '#include "playerbot/TargetRulePolicy.h"\n' + template
    template = template.replace('namespace ai::janalai\n',
        'namespace ai {struct PossibleAttackTargetsValue {\n'
        'static targetpolicy::IgnoreMode IgnoreModeOf(Unit*){return targetpolicy::IgnoreMode::None;}\n'
        '};}\nnamespace ai::janalai\n', 1)
    generated = template.replace('// @TACTICS@', tactics).replace('// @POSITIONING@', positioning).replace('// @SLOWS@', slows)
    summary = {
        'scope': 'verbatim Janalai pickup/collection/slow/rank-selection/caster-position bodies; explicit world and native-cast fixtures',
        'source_sha256': {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths.values()},
        'extracted_sha256': definitions,
        'static_checks': static_checks,
        'limits': [
            'Tank assignment, world objects, hazard geometry, terrain and native cast success/range are explicit fixtures.',
            'Rank-chain, learned ranks and per-rank native cast admission are explicit fixtures; loaded costs/spellmods are not simulated.',
            'Dispatcher and interrupt wiring are static checks; full FSM and movement scheduling are not executed.',
            'Actual game effects, live bomb/firewall timing and real navigation remain untested.',
        ],
    }
    with tempfile.TemporaryDirectory(prefix='janalai-fixed-pack-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiFixedPackTest.cpp', output / 'JanalaiFixedPackTest'
        cpp.write_text(generated, encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                   '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(module), str(cpp), '-o', str(binary)]
        summary['compiler_command'] = command
        built = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        summary['compile_returncode'] = built.returncode
        summary['passed'] = False
        if built.returncode:
            print(built.stdout, end='')
        else:
            run = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
            (output / 'run.stdout.log').write_text(run.stdout, encoding='utf-8')
            (output / 'run.stderr.log').write_text(run.stderr, encoding='utf-8')
            summary['run_returncode'] = run.returncode
            try:
                summary['runtime'] = json.loads(run.stdout)
            except json.JSONDecodeError:
                summary['runtime'] = {'parse_error': True}
            summary['passed'] = (run.returncode == 0 and not run.stderr and
                summary['runtime'].get('failed') == 0 and all(static_checks.values()))
            print(run.stdout, end='')
            if run.stderr:
                print(run.stderr, end='')
        (output / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
        print(json.dumps({'passed': summary['passed'], 'static_checks': len(static_checks),
            'static_failed': [name for name, passed in static_checks.items() if not passed],
            'artifacts': str(output) if args.output_dir else 'temporary (removed on exit)'}))
        return 0 if summary['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
