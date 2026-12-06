#!/usr/bin/env python3
"""Execute production Jan'alai formation and firewall helpers with explicit fixtures.

Run from the module in local WSL Ubuntu-20.04. Spell rows, DBC radii, world
objects and cast/movement interfaces are fixtures, not a running encounter.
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
    parser.add_argument('--source-dir', type=Path, help='Explicit playerbot source directory for negative controls')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    source_dir = args.source_dir or module / 'playerbot'
    paths = {name: source_dir / 'encounters/janalai/janalai.cpp' for name in ('JanalaiTactics', 'JanalaiSlows')}
    paths['JanalaiHeader'] = source_dir / 'encounters/janalai/janalai.h'
    paths['EncounterPositioning'] = source_dir / 'EncounterPositioning.h'
    paths['DpsFsm'] = source_dir / 'strategy' / 'DpsFsm.cpp'
    sources = {name: path.read_text(encoding='utf-8-sig') for name, path in paths.items()}
    definitions = {}

    def body(name, signature, declaration=False):
        if name in ('JanalaiTactics', 'JanalaiSlows'):
            if 'struct ' in signature or 'FirewallPathSafe(' in signature:
                name = 'JanalaiHeader'
                signature = signature.lstrip()
            else:
                signature = signature.strip().replace('inline ', '').replace('\n    {', '')
        result = extract(sources[name], signature)
        if signature.startswith('bool ReceivingPoint('):
            result = result.replace('float setback)', 'float setback = 9.5f)')
        definitions[signature.strip()] = hashlib.sha256(result.encode()).hexdigest()
        return result + (';' if declaration else '')

    tactics = '\n\n'.join(body('JanalaiTactics', marker, declaration) for marker, declaration in (
        ('    inline bool IsHatcher(', False),
        ('    inline instance_zulaman* ActiveInstance(', False),
        ('    inline bool Center(', False),
        ('    inline std::vector<Creature*> ArenaCreatures(', False),
        ('    inline bool OnPlatform(', False),
        ('    inline bool EntryPoint(', False),
        ('    inline std::vector<Creature*> Hatchlings(Player* bot)\n    {', False),
        ('    inline bool SecondFormation(', False),
        ('    inline bool ReceivingPoint(', False),
        ('    inline float FormationAngle(', False),
        ('    inline bool PickupPoint(', False),
        ('    inline bool HunterPoint(', False),
        ('    inline bool HunterTrapPoint(', False),
        ('    struct ArenaBounds', True),
        ('    inline std::vector<Creature*> Firewalls(', False),
        ('    inline float FirewallRadius(', False),
        ('    inline ArenaBounds FirewallBounds(', False),
        ('    inline bool Inside(', False),
        ('    inline bool FirewallPointSafe(', False),
        ('    template<class Points> inline bool FirewallPathSafe(', False),
        ('    inline bool IsPackCaster(', False),
        ('    struct Tanks', True),
        ('    inline Tanks AssignTanks(', False),
        ('    inline bool CollectorAwaitingHatchlings(', False),
        ('    inline bool CollectorRecovering(', False),
    ))
    positioning = '\n\n'.join(body('EncounterPositioning', marker) for marker in (
        '            inline std::vector<Player*> ZulAmanMembers(',
        '            inline bool ZulAmanGround(',
        '            inline bool ZulAmanSlot(',
        '            inline bool ZulAmanMayInterrupt(',
    ))
    # The complete dispatcher also owns Nalorakk's fixed platform geometry.
    positioning = '\n'.join(re.findall(r'^\s*inline constexpr float Nalorakk\w+ = [^;]+;',
        sources['EncounterPositioning'], re.MULTILINE)) + '\n' + positioning
    replacements = {
        '// @TACTICS@': tactics,
        '// @SLOWS@': '\n\n'.join(body('JanalaiSlows', marker) for marker in (
            '    inline bool NeedsFrostTrapPlacement(', '    inline unsigned CountUnslowed(',
            '    inline bool TryFrostTrap(')),
        '// @DAMAGE@': body('DpsFsm', '    static bool JanalaiAoeReady('),
        '// @FIGHT@': body('EncounterPositioning', '            struct ZulAmanFight', True),
        '// @POSITIONING@': positioning,
        '// @BOSS_POSITION@': '\n\n'.join(body('JanalaiTactics', marker) for marker in (
            'static std::vector<Player*> FormationMembers(', 'static bool GroundSlot(',
            'bool PositionActive(', 'static bool PickupSlot(', 'bool PositionSlot(')),
        '// @CAST@': body('EncounterPositioning', '        inline bool SlotMayInterruptCast('),
    }
    generated = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for marker, replacement in replacements.items():
        generated = generated.replace(marker, replacement)
    summary = {
        'source_sha256': {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths.values()},
        'extracted_sha256': definitions,
        'scope': 'verbatim Janalai geometry, complete ZulAmanSlot dispatcher, cast admission and firewall point/path helpers',
        'fixture_facts': 'Explicit local-data fixture: center43098, four21252 positions,43114 periodic aura/radius3,player combatReach1.5,breath full cone30deg. Not loaded DBC or DB access during test.',
        'limits': 'Map/group/spell storage, hazard status, terrain and non-Janalai encounters are stubs. No full UpdateAI, native spell hits, actual movement, navigation, or game acceptance.',
    }
    with tempfile.TemporaryDirectory(prefix='janalai-formation-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiFormationTest.cpp', output / 'JanalaiFormationTest'
        cpp.write_text(generated, encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                   '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I' + str(module), str(cpp), '-o', str(binary)]
        built = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        summary.update(compiler_command=command, compile_returncode=built.returncode, passed=False)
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
            summary['passed'] = run.returncode == 0 and not run.stderr and summary['runtime'].get('failed') == 0
            print(run.stdout, end='')
            if run.stderr:
                print(run.stderr, end='')
        (output / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        return 0 if summary['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
