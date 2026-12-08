#!/usr/bin/env python3
"""Execute production dispel selection and pre-transaction admission in local WSL.

World/auras and the native transaction after admission are explicit doubles.
This does not execute the native spell engine, hits, or a boss encounter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

from MaulgarCombatPolicyTest import block


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control', choices=['selector', 'body', 'native'])
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    core = root.parents[1] / 'game'
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='offensive-dispel-'))
    output.mkdir(parents=True, exist_ok=True)
    manifest = []

    def take(path, marker=None):
        text = path.read_text(encoding='utf-8-sig')
        value = block(text, marker) if marker else text
        manifest.append(dict(file=str(path), symbol=marker or 'complete source',
                             sha256=hashlib.sha256(value.encode()).hexdigest()))
        return value

    native_enums = []
    for path, name in [('Spells/SpellEffectDefines.h','SpellEffects'),
                       ('Spells/SpellAuraDefines.h','AuraType'),
                       ('Globals/SharedDefines.h','Classes'),
                       ('Globals/SharedDefines.h','DispelType'),
                       ('Entities/ObjectGuid.h','TypeID')]:
        source = (core/path).read_text(encoding='utf-8-sig')
        match = re.search(r'\benum\s+'+name+r'\s*\{', source)
        if not match:
            raise ValueError('Missing native enum: '+name)
        native_enums.append(take(core/path,match.group())+';')
    policy = take(root/'playerbot/TargetRulePolicy.h')
    policy = policy[policy.index('namespace ai { namespace targetpolicy {')+len('namespace ai { namespace targetpolicy {'):]
    policy = policy.rsplit('} }',1)[0]
    body = take(root/'playerbot/PlayerbotAI.cpp', 'bool PlayerbotAI::CastSpellBody(')
    end = body.index('    if (!IsRealPlayer() && !targetadmission::IsManualOpening(')
    prefix = body[:end]
    if args.negative_control == 'body':
        prefix = re.sub(r'    if \(!pSpellInfo \|\| !ai::targetadmission::AllowsDispelTarget\(.*?return false;\n', '', prefix, flags=re.S)
    prefix += '    ++prepared; ++gcd; ++replacements; usefulCast=false; return true;\n}\n'
    selector = take(root/'playerbot/strategy/actions/OffensiveDispelActions.cpp')
    selector = re.sub(r'^#include[^\n]*\n', '', selector, flags=re.M)
    if args.negative_control == 'selector':
        selector = re.sub(r'        if \(!unit \|\| !targetadmission::AllowsDispelTarget\(.*?continue;\n', '', selector, flags=re.S)
    gate = take(root/'playerbot/BossBurstControl.h','    inline bool AllowCast(')
    if args.negative_control == 'native':
        gate = re.sub(r'        if \(!targetadmission::AllowsDispelTarget\(.*?return false;\n', '', gate, flags=re.S)
    parts = {
        'ENUMS': '\n'.join(native_enums), 'TARGET_POLICY': policy,
        'UTILITY': take(root/'playerbot/TargetCastAdmission.h','    inline bool AllowsUtility('),
        'DISPEL_GATE': take(root/'playerbot/TargetCastAdmission.h','    inline bool AllowsDispelTarget('),
        'EXCLUDED_BUFF': take(root/'playerbot/strategy/actions/OffensiveDispelActions.h','        inline bool IsExcludedStealableMagicBuff('),
        'EXCLUDED_TARGET': take(root/'playerbot/strategy/actions/OffensiveDispelActions.h','        inline bool HasExcludedStealableMagicBuff('),
        'NATIVE_GATE': gate, 'BODY_PREFIX': prefix, 'SELECTOR': selector,
    }
    fixture = (root/'tests/OffensiveDispelAdmissionTest.in.cpp').read_text(encoding='utf-8')
    for name, value in parts.items():
        token = '@'+name+'@'
        assert fixture.count(token) == 1, token
        fixture = fixture.replace(token,value)
    cpp, binary = output/'fixture.cpp', output/'offensive-dispel-admission'
    cpp.write_text(fixture,encoding='utf-8')
    (output/'sources.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    built = subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',
                            '-Wno-unused-parameter','-Wno-unused-variable',
                            '-Wno-missing-field-initializers','-O1','-g',
                            '-fsanitize=address,undefined','-fno-pie','-no-pie',
                            str(cpp),'-o',str(binary)],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    (output/'compile.log').write_text(built.stdout,encoding='utf-8')
    if built.returncode:
        print(built.stdout,end='')
        return built.returncode
    result = subprocess.run([str(binary)],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    (output/'results.txt').write_text(result.stdout,encoding='utf-8')
    print(result.stdout,end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
