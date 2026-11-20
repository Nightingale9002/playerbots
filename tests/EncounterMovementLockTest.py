#!/usr/bin/env python3
"""Compile shared movement rules and their executor against a fake instance.
No server, real auras, MotionMaster, or native displacement is simulated.
"""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--ubsan-only', action='store_true', help='run UBSan without the address sanitizer')
options = parser.parse_args()
sanitizers = 'undefined' if options.ubsan_only else 'address,undefined'
mock = r'''
#include <vector>
#include <utility>
#include <cstdint>
using uint32 = uint32_t;
using uint8 = uint8_t;
struct Map;
struct SpellEntry { uint32 Id = 30004; };
struct Spell { SpellEntry* m_spellInfo; int state = 0; int getState() const { return state; } };
constexpr int CURRENT_GENERIC_SPELL = 0, SPELL_STATE_FINISHED = 1;
struct Unit {
    bool player = false, alive = true, world = true;
    uint32 mapid = 532; Map* map = nullptr;
    bool IsPlayer() const { return player; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    uint32 GetMapId() const { return mapid; }
    Map* GetMap() const { return map; }
};
struct Group;
struct Player : Unit {
    Group* group = nullptr; bool aura = false;
    Player() { player = true; }
    bool HasAura(uint32 id) const { return aura && id == 29946; }
    bool IsInMap(Player* other) const { return map == other->map; }
    Group* GetGroup() const { return group; }
};
struct Creature : Unit {
    uint32 entry = 16524; bool combat = true, near = true; Spell* cast = nullptr;
    uint32 GetEntry() const { return entry; }
    bool IsInCombat() const { return combat; }
    bool IsWithinDistInMap(Player*, float) const { return near; }
    Spell* GetCurrentSpell(int) const { return cast; }
};
struct Store {
    std::vector<std::pair<int, Creature*>> creatures;
    template<class T> auto begin() { return creatures.begin(); }
    template<class T> auto end() { return creatures.end(); }
};
struct Map { Store store; Store& GetObjectsStore() { return store; } };
struct GroupReference {
    Player* member; GroupReference* following = nullptr;
    Player* getSource() const { return member; }
    GroupReference* next() const { return following; }
};
struct Group { GroupReference* first = nullptr; GroupReference* GetFirstMember() const { return first; } };
'''
driver = r'''
#include "playerbot/EncounterMovementLock.h"
#include <cassert>
#include <iostream>
int main() {
    unsigned checks = 0;
    Map room, otherInstance;
    Player bot, human;
    Creature boss;
    SpellEntry info; Spell cast{&info};
    bot.map = human.map = &room; boss.map = &room;
    room.store.creatures.push_back({1, &boss});
    GroupReference humanRef{&human}; Group group{&humanRef}; bot.group = &group;
    auto expect = [&](bool value) { assert(ai::encounterlock::Active(&bot) == value); ++checks; };
    expect(false);
    boss.cast = &cast; expect(true); // cast begins before auras exist
    cast.state = SPELL_STATE_FINISHED; expect(false);
    boss.cast = nullptr; human.aura = true; expect(true); // wreath on a human freezes bot too
    human.map = &otherInstance; expect(false); // same map ID, different instance
    human.map = &room; human.alive = false; expect(false);
    human.alive = true; human.world = false; expect(false);
    human.world = true; expect(true);
    boss.combat = false; expect(false); // evade unlocks, even stale aura
    boss.combat = true; boss.alive = false; expect(false);
    boss.alive = true; human.aura = false; expect(false); // real aura expiration
    bot.aura = true; expect(true);
    bot.alive = false; expect(false); bot.alive = true;
    bot.world = false; expect(false); bot.world = true;
    bot.mapid = 1; expect(false); bot.mapid = 532;
    bot.aura = false; boss.cast = &cast; cast.state = 0; boss.near = false; expect(false);
    boss.near = true; expect(true);
    info.Id = 29973; expect(false); // unrelated cast never locks
    assert(!ai::encounterlock::Active(nullptr)); ++checks;
    info.Id = 30004; boss.entry = 15690; expect(false); // unrelated boss never inherits a rule
    boss.entry = 16524; bot.player = false; expect(false); // native creature is unaffected
    bot.player = true; bot.map = nullptr; expect(false); // actor is not attached to a map
    std::cout << "EncounterMovementLock: " << checks << " production-header checks passed\n";
}
'''
with tempfile.TemporaryDirectory(prefix='wreath-test-') as d:
    root = Path(d)
    (root/'mock.h').write_text(mock)
    for name in ['Entities/Player.h','Entities/Creature.h','Entities/Unit.h','Maps/Map.h','Groups/Group.h','Spells/Spell.h']:
        p = root/name
        p.parent.mkdir(parents=True,exist_ok=True)
        p.write_text('#pragma once\n')
    (root/'test.cpp').write_text(driver)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers',
                    '-fsanitize='+sanitizers,'-g',
                    '-include',str(root/'mock.h'),'-I'+str(root),'-I'+str(module),str(root/'test.cpp'),'-o',str(root/'test')],check=True)
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:abort_on_error=1')
    subprocess.run([str(root/'test')],env=env,timeout=30,check=True)
