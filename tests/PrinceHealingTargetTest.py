#!/usr/bin/env python3
"""Run extracted production Prince healing-target collection with native stubs.

Requires Python 3.8+ and Linux g++ (C++17), including WSL Ubuntu-20.04. The
production EncounterSpreadPolicy.h is included unchanged; AllowsHealingTarget,
HealTgt and the complete HealCollectTargets are extracted verbatim. No mirrored
filter implementation or static routing assertion substitutes for execution.

Native object lookup, group iteration, map/range/LOS queries, auras and Vexallus
eligibility are explicit fixture seams. This tests candidate admission, not the
server's aura implementation, spell casting or gameplay. Input byte hashes,
extracted-definition hashes and these limits are retained in results.json.

Default artifacts are removed after execution; --output-dir retains them.
--source can run a frozen/baseline DpsFsm.cpp against the current tactics/policy.
--mutation-check also removes only the collector's encounter gate in generated
C++ and requires the regression assertions to detect that change.
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

MODULE = Path(__file__).resolve().parents[1]
DEFAULT_SOURCE = MODULE / 'playerbot/strategy/DpsFsm.cpp'
DEFAULT_TACTICS = MODULE / 'playerbot/EncounterTactics.h'
DEFAULT_POLICY = MODULE / 'playerbot/EncounterSpreadPolicy.h'
EXPECTED_CHECKS = 41
MUTATION_FAILURES = {
    'party_enfeebled_player_excluded', 'party_exact_candidates',
    'enfeebled_self_excluded', 'enfeebled_self_and_peer_leave_tank',
    'live_aura_addition_removes_patient', 'all_enfeebled_is_empty',
    'assigned_enfeebled_excluded', 'assigned_exact_candidates',
    'enfeebled_pet_excluded', 'enfeebled_escort_excluded',
}


def balanced(text: str, start: int) -> int:
    depth, quote, comment, escape = 0, None, None, False
    i = start
    while i < len(text):
        char, pair = text[i], text[i:i + 2]
        if comment == '//':
            if char == '\n':
                comment = None
        elif comment == '/*':
            if pair == '*/':
                comment = None
                i += 1
        elif quote:
            if escape:
                escape = False
            elif char == '\\':
                escape = True
            elif char == quote:
                quote = None
        elif pair in ('//', '/*'):
            comment = pair
            i += 1
        elif char in ('"', "'"):
            quote = char
        elif char == '{':
            depth += 1
        elif char == '}':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise ValueError('Unbalanced production definition')


def extract(text: str, name: str, path: Path, struct=False):
    pattern = (r'(?m)^    struct ' + re.escape(name) + r'\b' if struct else
               r'(?m)^    (?:(?:static|inline) )?[^\n]*\b' + re.escape(name) + r'\s*\(')
    for found in re.finditer(pattern, text):
        opening = text.find('{', found.start())
        semi = text.find(';', found.start())
        if opening == -1 or (semi != -1 and semi < opening):
            continue
        end = balanced(text, opening) + (1 if struct else 0)
        code = text[found.start():end]
        return code, dict(path=str(path), symbol=name,
                          line_start=text[:found.start()].count('\n') + 1,
                          line_end=text[:end].count('\n') + 1,
                          sha256=hashlib.sha256(code.encode('utf-8')).hexdigest())
    raise ValueError('Production definition not found: ' + name)


PREAMBLE = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
using uint32 = std::uint32_t;
using uint8 = std::uint8_t;
using ObjectGuid = std::uint64_t;
// Unrelated existing AbilityRule rows intentionally omit aggregate tail fields.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include POLICY_HEADER
#pragma GCC diagnostic pop

// Symbolic fixture enums: native numeric values are irrelevant at these seams.
enum FixturePetType { SUMMON_PET, MINI_PET };
enum FixtureAuraType { SPELL_AURA_MOD_HEALING_PCT };
struct Map { uint32 id; };
struct Unit {
    Map* map = nullptr;
    ObjectGuid guid = 0;
    uint32 hp = 10000, maxHp = 10000;
    bool alive = true, world = true, player = false, near = true, los = true;
    bool escort = false, vexAllowed = true;
    int healingModifier = 0;
    std::set<uint32> auras;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsPlayer() const { return player; }
    bool IsInMap(Unit const* other) const { return map == other->map; }
    Map* GetMap() const { return map; }
    uint32 GetMapId() const { return map ? map->id : 0; }
    ObjectGuid GetObjectGuid() const { return guid; }
    uint32 GetHealth() const { return hp; }
    uint32 GetMaxHealth() const { return maxHp; }
    bool HasAura(uint32 spell) const { return auras.count(spell) != 0; }
    bool IsWithinDistInMap(Unit const* target, float) const { return target->near; }
    bool IsWithinLOSInMap(Unit const* target, bool) const { return target->los; }
    int GetMaxNegativeAuraModifier(FixtureAuraType) const { return healingModifier; }
    float GetDistance(Unit const*) const { return 12.0f; }
    char const* GetName() const { return "fixture-unit"; }
};
struct Pet : Unit { FixturePetType type = SUMMON_PET; FixturePetType getPetType() const { return type; } };
struct Group;
struct Player : Unit {
    Group* group = nullptr;
    Pet* pet = nullptr;
    bool tank = false;
    Player() { player = true; }
    uint32 GetGUIDLow() const { return uint32(guid); }
    Group* GetGroup() const { return group; }
    Pet* GetPet() const { return pet; }
};
struct GroupReference {
    Player* member;
    GroupReference* following = nullptr;
    Player* getSource() const { return member; }
    GroupReference* next() const { return following; }
};
struct Group {
    std::vector<GroupReference> refs;
    void Set(std::initializer_list<Player*> members) {
        refs.clear();
        for (Player* member : members) refs.push_back({member, nullptr});
        for (size_t i = 1; i < refs.size(); ++i) refs[i - 1].following = &refs[i];
    }
    GroupReference* GetFirstMember() { return refs.empty() ? nullptr : &refs[0]; }
};
struct ObjectManager {
    std::map<ObjectGuid, Player*> players;
    Player* GetPlayer(ObjectGuid id) {
        auto found = players.find(id);
        return found == players.end() ? nullptr : found->second;
    }
} sObjectMgr;
template<class T> struct Value { T value; T const& Get() { return value; } };
struct Context {
    Value<std::list<ObjectGuid>> npcs;
    template<class T> Value<T>* GetValue(char const*) { return &npcs; }
};
struct PlayerbotAI {
    Context context;
    std::map<ObjectGuid, Unit*> units;
    Context* GetAiObjectContext() { return &context; }
    Unit* GetUnit(ObjectGuid id) {
        auto found = units.find(id);
        return found == units.end() ? nullptr : found->second;
    }
    static bool IsTank(Player* player) { return player->tank; }
};
struct BotMem { ObjectGuid healOpeningPatient = 0; uint32 healExcludeAt = 0; };
struct Snapshot { Player* bot; };
struct WorldTimer {
    static uint32 getMSTime() { return 10000; }
    static uint32 getMSTimeDiff(uint32 start, uint32 end) { return end - start; }
};
struct Logger { template<class... Args> void outError(char const*, Args...) {} } sLog;
std::mutex s_disabledMutex;
std::map<uint32, std::set<ObjectGuid>> s_healTargets;
std::map<uint32, uint32> s_healTank;
namespace ai {
    namespace dpsfsm { float HealingTargetRange(Player*) { return 40.0f; } }
    bool IsPartyEscort(Player*, Unit* unit) { return unit && unit->escort; }
}
namespace vexallus { bool AllowsHealing(Player*, Unit* unit) { return unit->vexAllowed; } }
'''

TESTS = r'''
unsigned checks = 0, failures = 0;
void check(bool ok, char const* name) {
    ++checks;
    if (!ok) ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
}
bool contains(std::vector<HealTgt> const& patients, Unit const* target) {
    return std::any_of(patients.begin(), patients.end(), [target](HealTgt const& h) { return h.u == target; });
}
bool exact(std::vector<HealTgt> const& patients, std::initializer_list<Unit*> wanted) {
    std::set<Unit*> actual;
    for (auto const& patient : patients) actual.insert(patient.u);
    return patients.size() == wanted.size() && actual == std::set<Unit*>(wanted);
}
struct Scene {
    Map kara{532}, other{1}, secondInstance{532};
    Player bot, tank, patient;
    Group party;
    PlayerbotAI ai;
    BotMem memory;
    Snapshot snapshot{&bot};
    Scene() {
        s_healTargets.clear(); s_healTank.clear(); sObjectMgr.players.clear();
        bot.guid = 1; tank.guid = 2; patient.guid = 3;
        bot.map = tank.map = patient.map = &kara;
        tank.tank = true; tank.hp = 4500; patient.hp = 1;
        party.Set({&bot, &patient, &tank}); bot.group = &party;
        for (Player* member : {&bot, &patient, &tank}) sObjectMgr.players[member->guid] = member;
    }
    std::vector<HealTgt> Collect(bool includeSelf = true) {
        std::vector<HealTgt> out;
        HealCollectTargets(&ai, &memory, snapshot, out, includeSelf);
        return out;
    }
};
int main() {
    size_t count = 0;
    auto const* rules = ai::spread::HealingTargetRules(count);
    bool princeRule = false;
    for (size_t i = 0; i < count; ++i)
        if (rules[i].mapId == 532 && rules[i].aura == 30843) princeRule = true;
    check(princeRule, "real_policy_contains_prince_enfeeble");
    check(encountertactics::AllowsHealingTarget(nullptr), "null_target_allowed");
    {
        Scene s;
        check(encountertactics::AllowsHealingTarget(&s.patient), "helper_normal_one_hp_allowed");
        s.patient.auras.insert(30843);
        check(!encountertactics::AllowsHealingTarget(&s.patient), "helper_enfeeble_disallowed");
        s.patient.hp = s.patient.maxHp;
        check(!encountertactics::AllowsHealingTarget(&s.patient), "helper_aura_independent_of_health");
        s.patient.map = &s.other;
        check(encountertactics::AllowsHealingTarget(&s.patient), "helper_same_aura_other_map_allowed");
        s.patient.map = &s.kara; s.patient.auras = {29946};
        check(encountertactics::AllowsHealingTarget(&s.patient), "helper_unrelated_debuff_allowed");
        s.patient.auras.clear();
        check(encountertactics::AllowsHealingTarget(&s.patient), "helper_removed_aura_allowed");
    }
    {
        Scene s;
        s.patient.auras.insert(30843);
        auto out = s.Collect();
        check(!contains(out, &s.patient), "party_enfeebled_player_excluded");
        check(contains(out, &s.tank), "party_wounded_tank_retained");
        check(exact(out, {&s.bot, &s.tank}), "party_exact_candidates");
        auto tank = std::find_if(out.begin(), out.end(), [&](HealTgt const& h) { return h.u == &s.tank; });
        check(tank != out.end() && tank->tank && tank->hp == 4500 && tank->maxHp == 10000
              && std::abs(tank->hpPct - 45.0f) < 0.001f, "tank_triage_snapshot_preserved");
    }
    {
        Scene s;
        s.bot.hp = 1; s.bot.auras.insert(30843); s.patient.auras.insert(30843);
        auto out = s.Collect();
        check(!contains(out, &s.bot), "enfeebled_self_excluded");
        check(exact(out, {&s.tank}), "enfeebled_self_and_peer_leave_tank");
        s.tank.auras.insert(30843);
        check(s.Collect().empty(), "all_enfeebled_is_empty");
    }
    {
        Scene s;
        auto out = s.Collect();
        check(contains(out, &s.patient), "normal_one_hp_retained");
        check(exact(out, {&s.bot, &s.patient, &s.tank}), "normal_party_preserved");
        s.patient.auras.insert(29946);
        check(contains(s.Collect(), &s.patient), "unrelated_debuff_retained");
        s.patient.auras.insert(30843);
        check(!contains(s.Collect(), &s.patient), "live_aura_addition_removes_patient");
        s.patient.auras.erase(30843);
        check(contains(s.Collect(), &s.patient), "live_aura_removal_restores_one_hp_patient");
        s.bot.hp = 1;
        check(contains(s.Collect(), &s.bot), "normal_one_hp_self_retained");
        s.bot.auras.insert(30843); s.bot.auras.erase(30843);
        check(contains(s.Collect(), &s.bot), "self_aura_removal_restores_candidate");
        check(!contains(s.Collect(false), &s.bot), "include_self_false_preserved");
    }
    {
        Scene s;
        s.bot.map = s.tank.map = s.patient.map = &s.other;
        s.patient.auras.insert(30843);
        check(contains(s.Collect(), &s.patient), "other_map_same_aura_retained");
        s.patient.map = &s.kara; s.patient.auras.clear();
        check(!contains(s.Collect(), &s.patient), "cross_map_native_exclusion_preserved");
        s.bot.map = s.tank.map = &s.kara;
        s.patient.map = &s.secondInstance;
        check(!contains(s.Collect(), &s.patient), "other_instance_native_exclusion_preserved");
    }
    {
        Scene s;
        s_healTargets[s.bot.GetGUIDLow()] = {s.bot.guid, s.patient.guid, s.tank.guid};
        s_healTank[s.bot.GetGUIDLow()] = s.tank.GetGUIDLow(); s.tank.tank = false;
        s.patient.auras.insert(30843);
        auto out = s.Collect();
        check(!contains(out, &s.patient), "assigned_enfeebled_excluded");
        check(exact(out, {&s.bot, &s.tank}), "assigned_exact_candidates");
        auto tank = std::find_if(out.begin(), out.end(), [&](HealTgt const& h) { return h.u == &s.tank; });
        check(tank != out.end() && tank->tank, "assigned_tank_identity_preserved");
        s.patient.auras.clear();
        check(contains(s.Collect(), &s.patient), "assigned_aura_removal_restores_candidate");
    }
    {
        Scene s;
        s.patient.alive = false;
        check(!contains(s.Collect(), &s.patient), "dead_native_exclusion_preserved");
        s.patient.alive = true; s.patient.near = false;
        check(!contains(s.Collect(), &s.patient), "range_native_exclusion_preserved");
        s.patient.near = true; s.patient.los = false;
        check(!contains(s.Collect(), &s.patient), "los_native_exclusion_preserved");
        s.patient.los = true; s.tank.vexAllowed = false;
        check(!contains(s.Collect(), &s.tank), "vexallus_tank_gate_preserved");
    }
    {
        Scene s;
        Pet pet; pet.map = &s.kara; pet.guid = 4; pet.hp = 1; s.patient.pet = &pet;
        check(contains(s.Collect(), &pet), "normal_pet_retained");
        pet.auras.insert(30843);
        check(!contains(s.Collect(), &pet), "enfeebled_pet_excluded");
        pet.auras.clear();
        check(contains(s.Collect(), &pet), "pet_aura_removal_restores_candidate");
        pet.healingModifier = -100;
        check(!contains(s.Collect(), &pet), "native_unhealable_pet_gate_preserved");
        Unit escort; escort.map = &s.kara; escort.guid = 5; escort.hp = 1; escort.escort = true;
        s.ai.context.npcs.value.push_back(escort.guid); s.ai.units[escort.guid] = &escort;
        check(contains(s.Collect(), &escort), "normal_escort_retained");
        escort.auras.insert(30843);
        check(!contains(s.Collect(), &escort), "enfeebled_escort_excluded");
        escort.auras.clear();
        check(contains(s.Collect(), &escort), "escort_aura_removal_restores_candidate");
    }
    std::cout << "TOTAL " << checks << " FAILED " << failures << '\n';
    return failures ? 1 : 0;
}
'''


def run_fixture(source_path, tactics_path, policy_path, output_dir, mutation_check):
    geometry_path = policy_path.with_name('SpreadGeometry.h')
    paths = [source_path, tactics_path, policy_path, geometry_path]
    inputs = {str(path): path.read_bytes() for path in paths}
    source = inputs[str(source_path)].decode('utf-8-sig')
    tactics = inputs[str(tactics_path)].decode('utf-8-sig')
    target, target_meta = extract(source, 'HealTgt', source_path, struct=True)
    collect, collect_meta = extract(source, 'HealCollectTargets', source_path)
    allows, allows_meta = extract(tactics, 'AllowsHealingTarget', tactics_path)
    preamble = PREAMBLE.replace('POLICY_HEADER', json.dumps(policy_path.as_posix()))
    definitions = [preamble, 'namespace encountertactics {', allows, '}', target, collect, TESTS]
    compiler = subprocess.run(['g++', '--version'], capture_output=True, text=True,
                              encoding='utf-8', errors='replace', check=True, timeout=15)
    report = dict(created_at=dt.datetime.now(dt.timezone.utc).isoformat(),
                  runtime=dict(python=sys.version, compiler=compiler.stdout.splitlines()[0]),
                  inputs=[dict(path=path, sha256=hashlib.sha256(data).hexdigest())
                          for path, data in inputs.items()],
                  extracted=[target_meta, collect_meta, allows_meta],
                  tests=[], passed=0, total=0, build_exit=None, test_exit=None,
                  limitations=[
                      'Offline production-function boundary test; no server or gameplay execution.',
                      'HasAura uses a mutable set; native aura application, health restoration and timing are not simulated.',
                      'Object lookup, roster iteration, map identity, range, LOS, escort and Vexallus eligibility are explicit stubs.',
                      'HealingTargetRange returns 40; spells, GCD arbitration, final recipient selection and actual healing are outside this test.',
                      'Complete production collector and helper execute unchanged; policy and SpreadGeometry headers are included directly.',
                  ])

    def compile_and_run(label, parts):
        fixture = output_dir / (label + '.cpp')
        binary = output_dir / label
        fixture.write_text('\n\n'.join(parts) + '\n', encoding='utf-8')
        command = ['g++', '-std=c++17', '-O0', '-g', '-Wall', '-Wextra', '-Werror',
                   '-fsanitize=undefined', '-fno-sanitize-recover=undefined',
                   '-I', str(policy_path.parent.parent), str(fixture), '-o', str(binary)]
        build = subprocess.run(command, capture_output=True, text=True, encoding='utf-8',
                               errors='replace', timeout=60)
        (output_dir / (label + '.build.log')).write_text(build.stdout + build.stderr, encoding='utf-8')
        result = dict(compile_command=command, build_exit=build.returncode, test_exit=None, tests=[])
        if build.returncode:
            result['diagnostic'] = build.stderr[-6000:]
            return result
        run = subprocess.run([str(binary)], capture_output=True, text=True, encoding='utf-8',
                             errors='replace', timeout=15)
        (output_dir / (label + '.run.log')).write_text(run.stdout + run.stderr, encoding='utf-8')
        result.update(test_exit=run.returncode,
                      tests=[dict(name=name, passed=status == 'PASS')
                             for status, name in re.findall(r'^(PASS|FAIL) (\S+)$', run.stdout, re.M)])
        if run.stderr:
            result['diagnostic'] = run.stderr[-6000:]
        return result

    actual = compile_and_run('prince_healing_target', definitions)
    report.update(actual)
    report.update(passed=sum(item['passed'] for item in actual['tests']), total=len(actual['tests']))
    if report['total'] != EXPECTED_CHECKS:
        report['error'] = 'Expected {} dynamic checks, got {}.'.format(EXPECTED_CHECKS, report['total'])
    if mutation_check and actual['build_exit'] == 0:
        gate = r'(?m)^\s*if\s*\(!encountertactics::AllowsHealingTarget\(u\)\)\s*\n\s*continue;'
        mutant, replaced = re.subn(gate, '', collect)
        if replaced != 1:
            raise ValueError('Mutation requires exactly one collector encounter gate; found ' + str(replaced))
        mutated = definitions.copy()
        mutated[-2] = mutant
        negative = compile_and_run('prince_healing_target_without_gate', mutated)
        failed = {item['name'] for item in negative['tests'] if not item['passed']}
        detected = (negative['build_exit'] == 0 and negative['test_exit'] == 1
                    and len(negative['tests']) == EXPECTED_CHECKS
                    and MUTATION_FAILURES.issubset(failed))
        negative.update(detected=detected, expected_failures=sorted(MUTATION_FAILURES),
                        observed_failures=sorted(failed),
                        mutation='Removed only AllowsHealingTarget(u) continue gate from extracted collector; production files unchanged.')
        report['mutation'] = negative
        if not detected:
            report['error'] = 'Collector-gate mutation was not detected by every required regression assertion.'
    report['source_unchanged_during_run'] = all(Path(path).read_bytes() == data for path, data in inputs.items())
    if not report['source_unchanged_during_run']:
        report['error'] = 'Production source changed during run; rerun against stable inputs.'
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--source', type=Path, default=DEFAULT_SOURCE)
    parser.add_argument('--tactics', type=Path, default=DEFAULT_TACTICS)
    parser.add_argument('--policy', type=Path, default=DEFAULT_POLICY)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--mutation-check', action='store_true')
    args = parser.parse_args()

    def run(directory, retained):
        directory.mkdir(parents=True, exist_ok=True)
        report = run_fixture(args.source.expanduser().resolve(), args.tactics.expanduser().resolve(),
                             args.policy.expanduser().resolve(), directory, args.mutation_check)
        (directory / 'results.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        summary = {key: report[key] for key in ('passed', 'total', 'build_exit', 'test_exit', 'source_unchanged_during_run')}
        summary['failed'] = [test['name'] for test in report['tests'] if not test['passed']]
        if 'mutation' in report:
            summary['mutation_detected'] = report['mutation']['detected']
            summary['mutation_failed_checks'] = len(report['mutation']['observed_failures'])
        summary['report'] = str(directory / 'results.json') if retained else 'TemporaryDirectory; automatically removed.'
        if report.get('error'):
            summary['error'] = report['error']
        print(json.dumps(summary, ensure_ascii=False))
        if report.get('diagnostic'):
            print(report['diagnostic'], file=sys.stderr)
        return 0 if (report['build_exit'] == 0 and report['test_exit'] == 0
                     and report['passed'] == report['total'] == EXPECTED_CHECKS
                     and not report.get('error')) else 1

    try:
        if args.output_dir is not None:
            return run(args.output_dir.expanduser().resolve(), True)
        with tempfile.TemporaryDirectory(prefix='playerbots-prince-healing-') as temporary:
            return run(Path(temporary), False)
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print('Prince healing-target fixture failed: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
