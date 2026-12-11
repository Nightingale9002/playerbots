#!/usr/bin/env python3
"""Exercise production encounter admission, tail-window and threat/modifier paths.

The fixture supplies explicit world/spell data. It is not a game encounter test.
"""
import argparse
import csv
import os
import re
import struct
from pathlib import Path
import subprocess
import tempfile


def extract(source, signature):
    begin = source.index(signature)
    brace = source.index('{', begin)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def area_data(core):
    """Use repository spell_template rows and local DBC stores, never invented weights."""
    source = (core / 'sql/base/dbc/original_data/Spell.sql').read_text(encoding='utf-8')
    columns = re.findall(r'^  `([^`]+)`', source, re.M)
    wanted = {10, 6141, 27085, 5740, 27022, 16914, 27012, 27243, 27285}
    all_rows = {}
    for match in re.finditer(r'\((\d+),', source):
        spell_id = int(match[1])
        begin, cursor, quoted, escaped = match.start() + 1, match.end(), False, False
        while cursor < len(source):
            char = source[cursor]
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == "'":
                quoted = not quoted
            elif char == ')' and not quoted:
                break
            cursor += 1
        row = next(csv.reader([source[begin:cursor]], delimiter=',', quotechar="'", escapechar='\\'))
        if len(row) == len(columns):
            all_rows[spell_id] = dict(zip(columns, row))
    pending = list(wanted)
    for spell_id in pending:
        row = all_rows[spell_id]
        for effect in range(1, 4):
            child = int(row[f'EffectTriggerSpell{effect}'])
            if child and child not in wanted:
                wanted.add(child)
                pending.append(child)
    code = ['void LoadAreaData() {']
    arrays = ['Effect', 'EffectApplyAuraName', 'EffectTriggerSpell', 'EffectImplicitTargetA',
              'EffectImplicitTargetB', 'EffectChainTarget', 'EffectBasePoints', 'EffectBaseDice',
              'EffectDieSides', 'EffectAmplitude', 'EffectRadiusIndex', 'EffectPointsPerComboPoint']
    for spell_id in sorted(wanted):
        row = all_rows[spell_id]
        code += [f'{{ SpellEntry s; s.Id={spell_id};']
        for name in ['DurationIndex', 'CastingTimeIndex', 'StartRecoveryTime', 'rangeIndex', 'AttributesEx', 'AttributesEx2', 'AttributesEx3', 'DmgClass']:
            # SQL uses RangeIndex; the core member is rangeIndex.
            key = 'RangeIndex' if name == 'rangeIndex' else name
            code.append(f's.{name}={row[key]};')
        for name in arrays:
            for index in range(3):
                code.append(f's.{name}[{index}]={row[f"{name}{index+1}"]};')
        code.append(f'spells[{spell_id}]=s; }}')
    dbc = Path(os.environ.get('KABU_TEST_DBC_DIR', core.parent / 'x64_Debug/dbc'))
    for name, target, field, floating in [('SpellDuration', 'durations', 1, False),
                                        ('SpellCastTimes', 'castTimes', 1, False),
                                        ('SpellRadius', 'sSpellRadiusStore.data', 1, True),
                                        ('SpellRange', 'sSpellRangeStore.data', 2, True)]:
        data = (dbc / f'{name}.dbc').read_bytes()
        assert data[:4] == b'WDBC'
        count, fields, size, _ = struct.unpack_from('<4I', data, 4)
        assert fields * 4 == size
        for index in range(count):
            offset = 20 + index * size
            identity = struct.unpack_from('<I', data, offset)[0]
            value = struct.unpack_from('<f' if floating else '<i', data, offset + 4 * field)[0]
            literal = repr(value) + 'f' if floating else str(value)
            code.append(f'{target}[{identity}]={{{literal}}};' if floating else f'{target}[{identity}]={literal};')
    chain = (core / 'sql/base/mangos.sql').read_text(encoding='utf-8')
    section = chain.split('INSERT INTO `spell_chain` VALUES', 1)[1].split(';', 1)[0]
    for match in re.finditer(r'\((\d+),(\d+),(\d+),', section):
        if int(match[1]) in wanted:
            code.append(f'sSpellMgr.roots[{match[1]}]={match[3]};')
    code.append('}')
    return '\n'.join(code)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control', action='store_true',
                        help='restore old area thresholds in the extracted fixture; assertions must fail')
    parser.add_argument('--negative-nightbane', action='store_true',
                        help='remove the collected-skeleton hook; assertions must fail')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    core = module.parents[2]
    attack = (module / 'playerbot/strategy/actions/AttackAction.cpp').read_text(encoding='utf-8-sig')
    manager = (core / 'src/game/Combat/ThreatManager.cpp').read_text(encoding='utf-8-sig')
    unit = (core / 'src/game/Entities/Unit.cpp').read_text(encoding='utf-8-sig')
    unit_header = (core / 'src/game/Entities/Unit.h').read_text(encoding='utf-8-sig')
    player = (core / 'src/game/Entities/Player.h').read_text(encoding='utf-8-sig')
    spell_manager = (core / 'src/game/Spells/SpellMgr.h').read_text(encoding='utf-8-sig')
    targets = (core / 'src/game/Spells/SpellTargetDefines.h').read_text(encoding='utf-8-sig')
    policy = (module / 'playerbot/strategy/DpsFsmPolicy.h').read_text(encoding='utf-8-sig')
    kaelthas = (module / 'playerbot/encounters/kaelthas/kaelthas.cpp').read_text(encoding='utf-8-sig')
    encounter = (module / 'playerbot/EncounterTactics.h').read_text(encoding='utf-8-sig')
    dps_fsm = (module / 'playerbot/strategy/DpsFsm.cpp').read_text(encoding='utf-8-sig')
    # A static connection check only; the complete snapshot builder is not simulated.
    nearby = re.sub(r'\s+', '', extract(dps_fsm, 'void BuildNearbyEnemies('))
    assert ('e.threatOpen=encountertactics::IgnoresThreat(u)'
            '||NearbyThreatOpen(m,s,e.myThreat,e.tankThreat,e.tankAlive);') in nearby, \
        'secondary DoT admission must include the encounter threat exemption'
    fixture = (module / 'tests/RemainingHealthThreatTest.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// ACTUAL_AREA_DATA', area_data(core))
    generated = generated.replace('// ACTUAL_UNIT_STATE', extract(unit_header, 'enum UnitState\n') + ';')
    generated = generated.replace('// ACTUAL_KAEL_PHASE_TWO', extract(kaelthas, 'bool PhaseTwo('))
    generated = generated.replace('// ACTUAL_ENCOUNTER_IGNORE_THREAT', extract(encounter, 'inline bool IgnoresThreat('))
    spell_header = (core / 'src/game/Spells/Spell.h').read_text(encoding='utf-8-sig')
    generated = generated.replace('// ACTUAL_SPELL_STATE', extract(spell_header, 'enum SpellState\n') + ';')
    generated = generated.replace('// ACTUAL_SPELL_MOD', extract(player, 'template <class T> void Player::ApplySpellMod('))
    generated = generated.replace('// ACTUAL_TOTAL_MODIFIER', extract(unit, 'float Unit::ApplyTotalThreatModifier('))
    generated = generated.replace('// ACTUAL_THREAT_CALC', extract(manager, 'float ThreatCalcHelper::CalcThreat('))
    generated = generated.replace('// ACTUAL_DAMAGE_THREAT', extract(attack, 'float AttackAction::DamageThreat('))
    generated = generated.replace('// ACTUAL_SPELL_TARGETS', extract(targets, 'enum SpellTarget\n') + ';')
    generated = generated.replace('// ACTUAL_AREA_TARGET', extract(spell_manager, 'inline bool IsAreaEffectTarget('))
    generated = generated.replace('// ACTUAL_THREAT_POLICY', extract(policy, 'inline bool TankThreatOpeningHolds(')
        + '\n' + extract(policy, 'inline bool TankThreatHoldLine(')
        + '\n' + extract(policy, 'inline bool TankThreatResumeLine(')
        + '\n' + extract(policy, 'inline double AreaThreatWithMargin('))
    generated = generated.replace('// ACTUAL_DAMAGE_EFFECT', extract(attack, 'bool IsThreatDamageEffect('))
    generated = generated.replace('// ACTUAL_DAMAGE_AREA', extract(attack, 'bool AttackAction::IsDamageArea('))
    share_source = attack[attack.index('namespace\n{\n    bool IsUtilityBlizzard('):attack.index('bool AttackAction::CanFinishWithinTankThreat(')]
    generated = generated.replace('// ACTUAL_AREA_SHARE', share_source)
    generated = generated.replace('// ACTUAL_TAIL_WINDOW', extract(attack, 'bool AttackAction::CanFinishWithinTankThreat('))
    generated = generated.replace('// ACTUAL_AREA_THREAT', '')  # included in the contiguous area helpers above
    generated = generated.replace('// ACTUAL_ELITE_TARGET', extract(attack, 'bool AttackAction::IsEliteThreatTarget('))
    # Encounter classifiers are explicit false fixtures in this generic budget
    # suite; JanalaiLooseRecoveryTest executes the real loose-add classifier.
    generated = generated.replace('// ACTUAL_CONTROL_THREAT',
        'namespace akilzon { bool GauntletBurstTarget(Player*, Unit*) { return false; } }\n'
        'namespace janalai { bool LooseHatchling(Player*, Unit*) { return false; } }\n'
        + extract(attack, 'bool AttackAction::ShouldControlThreat('))
    generated = generated.replace('// ACTUAL_WAIT_THREAT', extract(attack, 'bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target)'))
    # [2026-12-11 站长口径] 面积伤害改成"面积内每一只怪 + 暴击投影 + 100%"判定；
    #   网格枚举（Cell::VisitAllObjects）不进这个通用预算夹具，按"不越线"打桩，
    #   面积口径本身由 AttackAction 的静态断言与实机验证覆盖。
    assert 'AreaThreatWouldOverdraw(ai, bot, target, damageSpell, seedExplosions)' in attack, \
        'elite AOE must consult every target in the area'
    generated = generated.replace('// ACTUAL_AREA_OVERDRAW',
        'bool gAreaOverdrawForTest = false;\n'
        'bool AreaThreatWouldOverdraw(PlayerbotAI*, Player*, Unit*, SpellEntry const*, unsigned)'
        '{ return gAreaOverdrawForTest; }')
    generated = generated.replace('// ACTUAL_WAIT_SPELL_THREAT', extract(attack, 'bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell,'))
    if args.negative_nightbane:
        old = 'nightbane::IgnoresThreat(bot, target)'
        assert generated.count(old) == 1
        generated = generated.replace(old, 'false')
    if args.negative_control:
        old = 'return threat + threat / 10.0;'
        assert generated.count(old) == 1
        generated = generated.replace(old, 'return threat;')
    with tempfile.TemporaryDirectory(prefix='remaining-health-threat-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        print('static wiring: secondary DoT encounter threat exemption present', flush=True)
        cpp, binary = output / 'actual.cpp', output / 'RemainingHealthThreatTest'
        cpp.write_text(generated, encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                                '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                                str(cpp), '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=180)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=20)
        (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
