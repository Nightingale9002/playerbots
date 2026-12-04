#!/usr/bin/env python3
"""Run production Maulgar target gates, opener assignments and combat-edge observer.

World objects, roles, clock and event scheduling are explicit doubles. This does
not simulate navigation, spell hits, threat redirection or an actual boss fight.
Use --compile-only to prepare the fixture without executing any assertions.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compile-only', action='store_true')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='maulgar-policy-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def take(path, marker):
        text = block((root / path).read_text(encoding='utf-8-sig'), marker)
        manifest.append({'file': str(root / path), 'symbol': marker,
                         'sha256': hashlib.sha256(text.encode()).hexdigest()})
        return text

    gate = 'playerbot/TargetCastAdmission.h'
    opening = 'playerbot/MaulgarOpening.h'
    template = (root / 'tests/MaulgarCombatPolicyTest.in.cpp').read_text(encoding='utf-8')
    pieces = {
        'STEP': take(opening, '    struct Step') + ';',
        'OPENING': take(opening, '    struct Opening') + ';',
        'START': take(opening, '    inline bool Start('),
        'WAIT_MAGE': take(opening, '    inline bool WaitingForMage('),
        'RELEASE_MAGE': take(opening, '    inline void ReleaseMage('),
        'SPELL_OBSERVER': take(opening, '    inline void NativeSpellLaunched('),
        'OBSERVER': take(opening, '    inline void NativeCombatStart('),
        'OPENING_ATTACK': take(opening, '    inline bool AllowsAttack('),
        'OWNS_AI': take(opening, '    inline bool OwnsAI('),
        'CONTROLLER': take(gate, '    inline Player* Controller('),
        'HELPER': take(gate, '    inline bool AllowsMaulgarTarget('),
        'ATTACK': take(gate, '    inline bool AllowsAttack('),
        'DAMAGE_TARGET': take('playerbot/strategy/values/PossibleAttackTargetsValue.cpp',
                              'bool PossibleAttackTargetsValue::AllowsDamageTarget('),
        'COUNTDOWN': take('playerbot/EncounterGroupRuntime.cpp', 'namespace encounterpull\n'),
    }
    pulse = take(opening, '    inline void Pulse(Unit& owner,std::uint64_t token)\n')
    start = pulse.index('            uint32 lead=0;')
    end = pulse.index('            state->scheduled=true;', start) + len('            state->scheduled=true;')
    pieces['SCHEDULE_READY'] = pulse[start:end]
    spell = take(gate, '    inline bool Allows(Unit* caster,')
    stop = spell.index('        if(target->IsPlayer() && maulgaropening::Salvation(spell)')
    pieces['SPELL_PREFIX'] = spell[:stop] + '        return true;\n    }'
    for name, value in pieces.items():
        token = '@' + name + '@'
        assert template.count(token) == 1, token
        template = template.replace(token, value)
    source = output / 'fixture.cpp'
    source.write_text(template, encoding='utf-8')
    (output / 'sources.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    binary = output / 'maulgar-policy-test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-parameter', '-Wno-missing-field-initializers',
                    '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-pie', '-no-pie', '-I', str(root), str(source), '-o', str(binary)], check=True)
    print('Compiled production fixture:', binary, flush=True)
    if not args.compile_only:
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
