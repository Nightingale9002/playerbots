#!/usr/bin/env python3
"""Compile real TBC class registrations; check retired rotations and retained support/roles.

Registration methods are production bodies. Generic bases and world interfaces are
explicit doubles. This does not execute spells, the full engine, or a game encounter.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


FAMILIES = ('mage', 'warlock', 'warrior', 'rogue', 'hunter', 'druid', 'priest', 'paladin', 'shaman')
RETIRED = {
    'mage': {'frostbolt', 'fireball', 'arcane missiles', 'blizzard', 'flamestrike'},
    'warlock': {'shadow bolt', 'incinerate', 'corruption', 'rain of fire', 'seed of corruption on attacker'},
    'warrior': {'heroic strike', 'mortal strike', 'bloodthirst', 'shield slam', 'whirlwind'},
    'rogue': {'sinister strike', 'eviscerate', 'slice and dice', 'mutilate back', 'mutilate front'},
    'hunter': {'auto shot', 'steady shot', 'multi-shot', 'volley'},
    'druid': {'wrath', 'starfire', 'mangle (cat)', 'mangle (bear)', 'swipe (bear)'},
    'priest': {'mind blast', 'mind flay', 'shadow word: pain'},
    'paladin': {'crusader strike', 'consecration', 'judgement', 'holy shield'},
    'shaman': {'lightning bolt', 'chain lightning', 'stormstrike'},
}
MIGRATED_SUPPORT = {
    'mage': {'counterspell', 'counterspell on enemy healer', 'remove curse', 'remove curse on party', 'spellsteal'},
    'warlock': {'spell lock', 'spell lock on enemy healer'},
    'warrior': {'pummel', 'pummel on enemy healer', 'shield bash', 'shield bash on enemy healer'},
    'rogue': {'kick', 'kick on enemy healer', 'kidney shot'},
    'hunter': set(),
    'druid': {'rebirth', 'remove curse', 'remove curse on party', 'abolish poison', 'abolish poison on party', 'bash', 'bash on enemy healer'},
    'priest': {'dispel magic', 'dispel magic on party', 'abolish disease', 'abolish disease on party', 'silence', 'silence on enemy healer'},
    'paladin': {'cleanse magic', 'cleanse magic on party', 'cleanse poison', 'cleanse poison on party', 'cleanse disease', 'cleanse disease on party'},
    'shaman': {'purge', 'earth shock', 'cure poison', 'cure poison on party', 'cure disease', 'cure disease on party'},
}
SUPPORT = {'mage': {'polymorph'}, 'warlock': {'banish on cc'}, 'hunter': {'freezing trap on cc'}}
for family, actions in MIGRATED_SUPPORT.items():
    RETIRED[family].update(actions)


def end_brace(text, begin):
    depth, mode, cursor = 1, '', begin + 1
    while cursor < len(text):
        char, pair = text[cursor], text[cursor:cursor + 2]
        if mode == '//':
            if char == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                cursor += 1
        elif mode:
            if char == '\\':
                cursor += 1
            elif char == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            cursor += 1
        elif char in ('"', "'"):
            mode = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
            if not depth:
                return cursor + 1
        cursor += 1
    raise ValueError('unbalanced source')


def preprocess(text):
    # Keep real expansion conditionals; includes are outside the fixture ABI.
    text = re.sub(r'^\s*#\s*include[^\n]*', '', text, flags=re.M)
    result = subprocess.run(['g++', '-E', '-P', '-x', 'c++', '-DMANGOSBOT_ONE', '-'],
                            input=text, text=True, capture_output=True, check=True)
    return result.stdout


def generate(root, negative_control):
    strategy = root / 'playerbot/strategy'
    functions, owners, role_checks, extra = {}, {}, [], []
    for family in FAMILIES:
        for path in sorted((strategy / family).glob('*Strategy.cpp')):
            text = preprocess(path.read_text(encoding='utf-8-sig'))
            for match in re.finditer(r'void\s+WarlockPetStrategy::InitNonCombatTriggers\([^)]*\)\s*\{', text):
                extra.append(text[match.start():end_brace(text, match.end() - 1)])
            for match in re.finditer(r'void\s+(\w+)::InitCombatTriggers\([^)]*\)\s*\{', text):
                name = match[1]
                functions[name] = text[match.start():end_brace(text, match.end() - 1)]
                owners[name] = family
        for path in sorted((strategy / family).glob('*Strategy.h')):
            text = preprocess(path.read_text(encoding='utf-8-sig'))
            for match in re.finditer(r'class\s+(\w+PlaceholderStrategy)\s*:[^{]+\{', text):
                body = text[match.end():end_brace(text, match.end() - 1) - 1]
                role = re.search(r'int\s+GetType\(\)\s+override\s*\{\s*return\s+([^;]+);', body)
                if role:
                    expression = role[1]
                    if negative_control == 'role' and match[1] == 'FrostMagePlaceholderStrategy':
                        expression = 'STRATEGY_TYPE_GENERIC'
                    role_checks.append((match[1], expression))
    if negative_control == 'rotation':
        name = 'FrostMageAoeStrategy'
        functions[name] = functions[name][:-1] + '''
    triggers.push_back(new TriggerNode("ranged high aoe",
        NextAction::array(0, new NextAction("blizzard", ACTION_HIGH), NULL)));
}'''
    dependencies = set(re.findall(r'(\w+)::InitCombatTriggers', '\n'.join(functions.values())))
    unknown = dependencies - functions.keys()
    # Only shared generic base registrations are mocked, never another class body.
    if any(not re.match(r'^(Class|Aoe|Buff|Boost|Cc|Cure|Offheal|Offdps|Stealth)', x) for x in unknown):
        raise ValueError('Unexpected missing production class: ' + ', '.join(sorted(unknown)))
    header = (strategy / 'Strategy.h').read_text(encoding='utf-8-sig')
    enums = '\n'.join(header[m.start():end_brace(header, m.end() - 1)] + ';'
                      for m in re.finditer(r'enum\s+(?:StrategyType|ActionPriority)\s*\{', header))
    declarations = '\n'.join('struct ' + name + ' { static void InitCombatTriggers(std::list<TriggerNode*>&); '
                             + ('static void InitNonCombatTriggers(std::list<TriggerNode*>&); ' if name == 'WarlockPetStrategy' else '') + '};'
                             for name in sorted(functions.keys() | unknown))
    stubs = '\n'.join('void ' + name + '::InitCombatTriggers(std::list<TriggerNode*>&) {}'
                      for name in sorted(unknown))
    calls = []
    for name, family in sorted(owners.items()):
        retired = ','.join(json.dumps(x) for x in sorted(RETIRED[family]))
        calls.append('check(' + json.dumps(family) + ', ' + json.dumps(name) + ', &' + name
                     + '::InitCombatTriggers, {' + retired + '});')
    expected_support = '\n'.join('require(support[' + json.dumps(family) + '].count(' + json.dumps(action)
                                   + '), ' + json.dumps('retained support: ' + action) + ');'
                                   for family in FAMILIES for action in sorted(SUPPORT.get(family, ())))
    roles = []
    for name, expression in role_checks:
        role = 'STRATEGY_TYPE_HEAL' if any(x in name for x in ('Holy', 'Discipline', 'Restoration')) else (
            'STRATEGY_TYPE_TANK' if any(x in name for x in ('Protection', 'TankFeral')) else 'STRATEGY_TYPE_DPS')
        roles.append('require(((' + expression + ') & ' + role + ') != 0, ' + json.dumps('role: ' + name) + ');')
    code = r'''
#include <cstdarg>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
enum class BotState { BOT_STATE_COMBAT };
struct AI { bool aoe = false; bool HasStrategy(char const*, BotState) { return aoe; } } world;
AI* ai = &world;
std::string triggerName = "manual fixture trigger", actionName = "manual fixture action";
struct NextAction {
    std::string name;
    NextAction(char const* n, float = 0) : name(n) {}
    NextAction(std::string const& n, float = 0) : name(n) {}
    static NextAction** array(int count, ...) {
        std::vector<NextAction*> values;
        va_list args; va_start(args, count);
        while (auto* next = va_arg(args, NextAction*)) values.push_back(next);
        va_end(args);
        auto** result = new NextAction*[values.size() + 1];
        unsigned i = 0; for (auto* next : values) result[i++] = next;
        result[i] = nullptr; return result;
    }
};
struct TriggerNode {
    NextAction** actions;
    TriggerNode(char const*, NextAction** a) : actions(a) {}
    TriggerNode(std::string const&, NextAction** a) : actions(a) {}
    ~TriggerNode() { for (unsigned i = 0; actions && actions[i]; ++i) delete actions[i]; delete[] actions; }
};
unsigned checks = 0;
void require(bool value, char const* message) {
    ++checks; if (!value) throw std::runtime_error(message);
}
std::map<std::string, std::set<std::string>> support;
void check(char const* family, char const* name, void (*registerRules)(std::list<TriggerNode*>&),
           std::set<std::string> const& retired) {
    for (bool aoe : {false, true}) {
        world.aoe = aoe;
        std::list<TriggerNode*> rules; registerRules(rules);
        bool clean = true;
        for (auto* rule : rules) {
            bool onlyRetired = rule->actions && rule->actions[0];
            for (unsigned i = 0; rule->actions && rule->actions[i]; ++i) {
                std::string action = rule->actions[i]->name;
                support[family].insert(action);
                onlyRetired = onlyRetired && retired.count(action);
            }
            clean = clean && !onlyRetired; delete rule;
        }
        require(clean, name);
    }
}
'''
    code += enums + '\n' + declarations + '\n' + stubs + '\n' + '\n'.join(extra + list(functions.values()))
    code += '\nint main() {\n' + '\n'.join(calls) + '\n' + expected_support + '\n' + '\n'.join(roles)
    code += '\nstd::cout << "checks=" << checks << " failures=0\\n";\n}\n'
    return code, {'registration_bodies': len(functions), 'role_expressions': len(role_checks),
                  'doubles': sorted(unknown), 'negative_control': negative_control}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--negative-control', choices=('rotation', 'role'))
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='legacy-strategy-retirement-'))
    output.mkdir(parents=True, exist_ok=True)
    code, scope = generate(root, args.negative_control)
    cpp, binary = output / 'actual.cpp', output / 'LegacyStrategyRetirementTest'
    cpp.write_text(code, encoding='utf-8')
    (output / 'scope.json').write_text(json.dumps(scope, indent=2), encoding='utf-8')
    built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                            '-O0', '-g1', '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                            str(cpp), '-o', str(binary)], text=True, capture_output=True)
    (output / 'compile.log').write_text(built.stdout + built.stderr, encoding='utf-8')
    if built.returncode:
        print(built.stderr[-5000:])
        return built.returncode
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    (output / 'results.txt').write_text(result.stdout + result.stderr, encoding='utf-8')
    print(result.stdout + result.stderr, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
