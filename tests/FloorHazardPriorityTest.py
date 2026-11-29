#!/usr/bin/env python3
"""Exercise the production unsafe-floor branch with explicit movement/spell doubles."""
import argparse
import json
from pathlib import Path
import subprocess


def unsafe_branch(source):
    start = source.index('if (!partypos::SafeFromHazards', source.index('bool TickSurvival('))
    opening = source.index('{', start)
    depth, cursor = 1, opening + 1
    while depth:
        depth += (source[cursor] == '{') - (source[cursor] == '}')
        cursor += 1
    return source[start:cursor]


TEMPLATE = r'''
#include <iostream>
#include <string>
#include <vector>
static std::vector<std::string> calls;
static bool safe, possible, route, casting, requireNoCast;
static int failures, checks, ordinary;
struct Event {};
struct PlayerbotAI {};
struct BotMem { bool holdThisTick = false; };
struct Player {
    float GetPositionX() const { return 0; }
    float GetPositionY() const { return 0; }
    void InterruptNonMeleeSpells(bool) { calls.push_back("interrupt"); casting = false; }
};
namespace partypos {
bool SafeFromHazards(Player*, float, float) { return safe; }
}
struct MoveAwayFromHazard {
    void SetReaction(bool value) { if (value) calls.push_back("reaction"); }
    bool isPossible() { calls.push_back("possible"); return possible && (!requireNoCast || !casting); }
    bool Execute(Event&) { calls.push_back("escape"); return route; }
};
static bool TickSurvivalInstants(PlayerbotAI*, BotMem*, Player*) {
    calls.push_back("instant"); return false;
}
static bool floorDecision(PlayerbotAI* ai, BotMem* m, Player* bot) {
    MoveAwayFromHazard escape;
    @BRANCH@
    return false;
}
static void check(bool ok, const char* message) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL " << message << '\n'; }
}
static void scenario(bool clear, bool movable, bool path, bool inCast, bool castGate) {
    safe=clear; possible=movable; route=path; casting=inCast; requireNoCast=castGate;
    ordinary=0; calls.clear();
    PlayerbotAI ai; BotMem mem; Player bot;
    bool handled=floorDecision(&ai, &mem, &bot);
    if (!handled) ++ordinary;
    if (clear) {
        check(!handled && !mem.holdThisTick && ordinary==1, "safe floor allows normal decision");
        check(calls.empty() && casting==inCast, "safe floor preserves current cast");
        return;
    }
    check(handled && mem.holdThisTick && ordinary==0, "unsafe floor owns turn even without a route");
    check(!casting, "unsafe floor cancels current cast");
    check(!calls.empty() && calls.front()=="interrupt", "interruption precedes escape admission");
    check(!calls.empty() && calls.back()=="instant", "instant defenses remain available");
    auto expected=std::vector<std::string>{"interrupt", "reaction", "possible"};
    if (movable) expected.push_back("escape");
    expected.push_back("instant");
    check(calls==expected, "escape checks run after interruption exactly once");
}
int main() {
    scenario(true,true,true,true,false);
    scenario(false,true,true,true,false);
    scenario(false,true,false,true,false);
    scenario(false,false,false,true,false);
    scenario(false,true,true,true,true);
    scenario(false,true,false,false,false);
    std::cout << "checks=" << checks << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = root / 'playerbot/strategy/DpsFsm.cpp'
    args.output_dir.mkdir(parents=True, exist_ok=True)
    current = source.read_text(encoding='utf-8-sig')
    branch = unsafe_branch(current)
    broken = branch.replace('m->holdThisTick = true;', 'm->holdThisTick = false;').replace('return true;', 'return false;')
    negative = current.replace(branch, broken, 1)
    results = {}
    for name, text in [('current', current), ('negative_fallthrough', negative)]:
        cpp = args.output_dir / (name + '.cpp')
        binary = args.output_dir / name
        cpp.write_text(TEMPLATE.replace('@BRANCH@', unsafe_branch(text)), encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O0', '-g', '-no-pie',
                   '-fsanitize=address,undefined', str(cpp), '-o', str(binary)]
        compiled = subprocess.run(command, text=True, capture_output=True, timeout=60)
        (args.output_dir / (name + '.compile.log')).write_text(compiled.stdout + compiled.stderr)
        if compiled.returncode:
            print(compiled.stdout + compiled.stderr)
            return compiled.returncode
        executed = subprocess.run([str(binary)], text=True, capture_output=True, timeout=30)
        (args.output_dir / (name + '.run.log')).write_text(executed.stdout + executed.stderr)
        results[name] = {'returncode': executed.returncode, 'stdout': executed.stdout,
                         'stderr': executed.stderr}
    results['scope'] = 'Actual unsafe-floor branch; movement/spell/world doubles; no native navmesh or game simulation.'
    (args.output_dir / 'report.json').write_text(json.dumps(results, indent=2))
    print(json.dumps(results))
    return 0 if results['current']['returncode'] == 0 and results['negative_fallthrough']['returncode'] == 1 else 1


if __name__ == '__main__':
    raise SystemExit(main())
