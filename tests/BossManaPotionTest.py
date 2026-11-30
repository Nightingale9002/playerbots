#!/usr/bin/env python3
"""Run extracted Boss mana selection and native potion admission with thin doubles.

Run in WSL. No server, database, game process or shared build tree is used.
Native cooldown and strict cast answers are controlled interfaces, not a replay
of the server's cooldown clock or of a complete Boss encounter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def block(source, marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth, mode = 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed production block: ' + marker)
        char, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if char == '\\':
                pos += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise RuntimeError('Negative control needs exactly one occurrence: ' + old)
    return source.replace(old, new, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--sanitizers', default='address,undefined')
    parser.add_argument('--negative-controls', action='store_true')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='boss-mana-potion-'))
    output.mkdir(parents=True, exist_ok=True)
    sources = {}

    def read(relative):
        path = module / relative
        value = path.read_text(encoding='utf-8-sig')
        sources[str(path)] = hashlib.sha256(value.encode()).hexdigest()
        return value

    dps = read('playerbot/strategy/DpsFsm.cpp')
    header = read('playerbot/strategy/DpsFsm.h')
    items = read('playerbot/strategy/actions/UseItemAction.cpp')
    fixed = read('playerbot/FixedPotionPolicy.h')
    update = block(read('playerbot/PlayerbotAI.cpp'), 'void ai::dpsfsm::Update(')
    sections = {
        'ENUMS': block(header, '        enum class State') + ';\n'
                 + block(header, '        enum class Spec') + ';',
        'FIXED': fixed[fixed.index('namespace ai::potions'):],
        'CAN_USE': block(items, 'bool ai::potions::CanUse('),
        'USE': block(items, 'bool ai::potions::Use('),
        'MANA': block(dps, '    bool UseManaPotion(BotMem* m, Snapshot& s, double pctOverride, int32 deficitOverride)'),
        'BOSS': block(dps, '    static bool UseBossManaPotion('),
    }
    tick = block(dps, '    static bool TickInner(PlayerbotAI* ai)')
    boss_tick = block(dps, '    bool TickBossStrategy(PlayerbotAI* ai)')
    assert tick.index('TickPriorityProtection(ai, m, bot)') < tick.index('UseBossManaPotion(ai, m, bot)')
    assert tick.index('UseBossManaPotion(ai, m, bot)') < tick.index('DispatchHealFsm(ai,m,bot)')
    assert update.index('bossReady && TickBossStrategy(ai)') < update.index('bool const combatDecision = Tick(ai);')
    assert boss_tick.index('TickPriorityProtection(ai, m, bot)') < boss_tick.index('UseBossManaPotion(ai, m, bot)')
    assert boss_tick.index('UseBossManaPotion(ai, m, bot)') < boss_tick.index('MechanicPosition(ai, m, false)')
    schedule = {
        'static_checks': 5,
        'TickInner': 'Boss sustain follows priority protection and precedes healing dispatch and rotation state dispatch.',
        'Update': 'Early TickBossStrategy tries Boss sustain after protection and before mechanic/Boss actions can end the frame.',
        'boss_priority_has_mana_entry': 'UseBossManaPotion(ai, m, bot)' in boss_tick,
        'limits': 'Movement, emergency/control actions, reactions and internal update/cast waits may reserve a frame. This audit does not simulate their timing.',
    }
    (output / 'schedule_audit.json').write_text(json.dumps(schedule, indent=2) + '\n', encoding='utf-8')
    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
               '-O1', '-g', '-fno-omit-frame-pointer', '-fno-pie', '-no-pie']
    if args.sanitizers:
        command += ['-fsanitize=' + args.sanitizers]

    def run(name, values):
        cpp, binary = output / (name + '.generated.cpp'), output / name
        text = template
        for key, value in values.items():
            text = text.replace('@' + key + '@', value)
        cpp.write_text(text, encoding='utf-8')
        compiled = subprocess.run(command + [str(cpp), '-o', str(binary)], text=True,
                                  capture_output=True, timeout=60)
        (output / (name + '.compile.log')).write_text(compiled.stdout + compiled.stderr, encoding='utf-8')
        if compiled.returncode:
            print(compiled.stdout + compiled.stderr, end='')
            raise RuntimeError(name + ': compilation failed')
        result = subprocess.run([str(binary)], text=True, capture_output=True, timeout=30)
        (output / (name + '.result.log')).write_text(result.stdout + result.stderr, encoding='utf-8')
        return result

    scope = {
        'sources': sources,
        'extracted': {key: hashlib.sha256(value.encode()).hexdigest() for key, value in sections.items()},
        'compiled_production': ['complete UseBossManaPotion', 'complete UseManaPotion',
                                'complete potions::CanUse and potions::Use',
                                'FixedPotionPolicy declarations/constants/IsFixed', 'State/Spec enums'],
        'doubles': ['World/AI/Player/Creature, role and attacker facts',
                    'BuildSnapshot only supplies bot and resource percentage',
                    'TP configuration, clock and logger', 'native IsSpellReady and CheckCast results',
                    'UseSupplyItemAction receipt and mana effect'],
        'limits': ['No native cooldown expiry simulation, DBC replay, full server build or gameplay test',
                   'TickInner and Update schedule are static checks; their complete executors are not run'],
        'compiler': command,
    }
    (output / 'scope.json').write_text(json.dumps(scope, indent=2) + '\n', encoding='utf-8')
    result = run('BossManaPotionTest', sections)
    print(result.stdout + result.stderr, end='')
    if result.returncode:
        return result.returncode
    print('PASS 5 static scheduling checks')
    if args.negative_controls:
        controls = [
            ('missing_hunter', {'BOSS': replace_once(sections['BOSS'],
                'bot->getClass() == CLASS_HUNTER', 'false')}),
            ('off_by_one', {'BOSS': replace_once(sections['BOSS'], '<= 3000', '<= 3001')}),
            ('no_active_boss', {'BOSS': replace_once(sections['BOSS'],
                'if (!bossFight) return false;', '(void)bossFight;')}),
            ('cast_consumes_retry', {'BOSS': replace_once(sections['BOSS'],
                '|| bot->IsNonMeleeSpellCasted(false, false, true)', '')}),
            ('native_cooldown_bypassed', {'CAN_USE': replace_once(sections['CAN_USE'],
                'if (!bot->IsSpellReady(use.SpellId, proto)) return false;',
                '(void)bot->IsSpellReady(use.SpellId, proto);')}),
            ('false_success', {'MANA': replace_once(sections['MANA'],
                'if (!potions::Use(s.bot->GetPlayerbotAI(), potions::Mana)) return false;',
                '(void)potions::Use(s.bot->GetPlayerbotAI(), potions::Mana);')}),
            ('config_overrides_boss', {'BOSS': replace_once(sections['BOSS'],
                'UseManaPotion(m, s, -1.0, 3000)', 'UseManaPotion(m, s, -1.0, -1)')}),
            ('recover_only', {'BOSS': replace_once(sections['BOSS'],
                'Player* bot)\n    {\n',
                'Player* bot)\n    {\n        if (m->state != State::Recover) return false;\n')}),
        ]
        for name, changes in controls:
            negative = run('negative_' + name, {**sections, **changes})
            if not negative.returncode or 'FAIL ' not in negative.stdout + negative.stderr:
                raise RuntimeError(name + ': behavior assertions did not reject the regression')
            print('PASS negative control: ' + name + ' rejected by behavior assertions')
    print('artifacts=' + str(output))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
