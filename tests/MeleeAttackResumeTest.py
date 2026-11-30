#!/usr/bin/env python3
"""Exercise the production single-target handoff after a suspended swing."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    module = Path(__file__).resolve().parents[1]
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else module / 'playerbot/strategy/DpsFsm.cpp'
    source = path.read_text(encoding='utf-8-sig')
    start = source.index('    static bool SelectSingleDamageLayer(')
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    actual = source[start:end]
    fixture = r'''
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
using uint8 = uint8_t;
using ObjectGuid = int;
enum { UNIT_STAT_MELEE_ATTACKING = 1, CURRENT_AUTOREPEAT_SPELL = 2 };
struct Unit { int guid; int GetObjectGuid() { return guid; } };
template<class T> struct Value { void Reset() {} };
struct Context {
    template<class T> Value<T>* GetValue(const char*, const char*) {
        static Value<T> v; return &v;
    }
};
struct Player {
    Unit* victim = nullptr;
    bool swinging = false, refuse = false;
    int starts = 0, stops = 0, interrupts = 0;
    Unit* GetVictim() { return victim; }
    bool hasUnitState(int) { return swinging; }
    void InterruptSpell(int) { ++interrupts; }
    bool Attack(Unit* target, bool melee) {
        ++starts;
        if (refuse) return false;
        victim = target; swinging = melee; return true;
    }
    void AttackStop() { ++stops; victim = nullptr; swinging = false; }
    void SetSelectionGuid(ObjectGuid) {}
};
struct BotMem { int spec = 1; bool scanCacheValid = true; };
struct PlayerbotAI {
    Player* bot;
    Context context;
    Player* GetBot() { return bot; }
    Context* GetAiObjectContext() { return &context; }
};
bool IsMeleeSpec(int spec) { return spec == 1; }
bool threatBlocked = false;
struct AttackAction {
    static bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*) { return threatBlocked; }
};
Unit* selected = nullptr;
Unit* SelectSingleDamageTarget(PlayerbotAI*, BotMem*, bool) { return selected; }
template<class T> void AiSetValue(Context*, const char*, T) {}
// ACTUAL
int main() {
    Unit target{1}, other{2}; Player bot;
    PlayerbotAI ai{&bot, {}}; BotMem mem;
    selected = &target; bot.victim = &target;
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(bot.swinging && bot.starts == 1);
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(bot.starts == 1); // An active swing must not be restarted each tick.
    bot.swinging = false; threatBlocked = true;
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(!bot.swinging && bot.starts == 1 && bot.victim == &target);
    threatBlocked = false;
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(bot.swinging && bot.starts == 2); // Same victim, gate reopened.
    bot.swinging = false; mem.spec = 2;
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(!bot.swinging && bot.starts == 2); // Ranged rotation stays ranged.
    selected = nullptr;
    assert(!SelectSingleDamageLayer(&ai, &mem, false));
    assert(bot.starts == 2);
    selected = &other; mem.spec = 1;
    assert(SelectSingleDamageLayer(&ai, &mem, false));
    assert(bot.victim == &other && bot.swinging && bot.starts == 3);
    bot.swinging = false; bot.refuse = true;
    assert(!SelectSingleDamageLayer(&ai, &mem, false));
    assert(!bot.swinging && bot.victim == nullptr && bot.starts == 5);
    std::cout << "7 melee handoff/regating cases passed\n";
}
'''.replace('// ACTUAL', actual)
    with tempfile.TemporaryDirectory(prefix='melee-resume-') as temporary:
        cpp = Path(temporary) / 'test.cpp'
        binary = Path(temporary) / 'test'
        cpp.write_text(fixture, encoding='utf-8')
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
