#!/usr/bin/env python3
"""Execute the production Prince backline range expression and canWork lambda.

Python 3.8+, native Linux/WSL g++, C++17 and UBSan are required. The real
SpreadGeometry.h is included; HealingTargetRange(), UsableCombatRange(), and
TickExplosionBand()'s role/range definitions and complete canWork lambda are
extracted verbatim. Native spell/config lookup, squared center distance, combat
reach, LOS and tank-leading heading are explicit fixture seams. This does not
test the complete encounter state machine, pathfinding, movement or gameplay.

--output-dir retains generated C++, binaries, logs and source/hash metadata;
otherwise artifacts are temporary. --position accepts a frozen older header.
--mutation-check requires separate uncapped-range and inclusive-healer-boundary
mutations to fail the relevant dynamic regression assertions.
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
EXPECTED_CHECKS = 37
UNCAPPED_FAILURES = {'default_range_capped_at_35', 'center_38_rejected',
                     'center_40_rejected', 'configured_shorter_range_preserved'}
INCLUSIVE_FAILURES = {'center_38_rejected', 'short_spell_exact_boundary_rejected',
                      'configured_exact_boundary_rejected'}


def balanced(text, start):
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


def metadata(path, text, start, end, symbol):
    code = text[start:end]
    return dict(path=str(path), symbol=symbol, line_start=text[:start].count('\n') + 1,
                line_end=text[:end].count('\n') + 1,
                sha256=hashlib.sha256(code.encode('utf-8')).hexdigest())


def function(text, name, path):
    pattern = r'(?m)^[ \t]+(?:(?:static|inline) )?[^\n]*\b' + re.escape(name) + r'\s*\('
    for found in re.finditer(pattern, text):
        opening = text.find('{', found.start())
        semi = text.find(';', found.start())
        if opening == -1 or (semi != -1 and semi < opening):
            continue
        end = balanced(text, opening)
        return text[found.start():end], metadata(path, text, found.start(), end, name), found.start()
    raise ValueError('Production function not found: ' + name)


def statement(text, pattern, name, path, source, offset, block=False):
    matches = list(re.finditer(pattern, text, re.M))
    if len(matches) != 1:
        raise ValueError('Expected one {} definition; found {}.'.format(name, len(matches)))
    start = matches[0].start()
    end = (balanced(text, text.index('{', start)) if block else start)
    end = text.index(';', end) + 1
    return text[start:end], metadata(path, source, offset + start, offset + end, name)


PREAMBLE = r'''
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
#include GEOMETRY_HEADER

// Symbolic fixture values, not claims about native enum numbering.
enum FixtureClass { CLASS_PRIEST, CLASS_PALADIN, CLASS_SHAMAN, CLASS_DRUID };
enum FixtureDistanceMode { DIST_CALC_NONE };
struct Map { bool los = true; };
struct Unit {
    float x = 0, y = 0, z = 0, reach = 1.5f;
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetCombatReach() const { return reach; }
    float GetDistance(float px, float py, float pz, FixtureDistanceMode) const {
        return (x-px)*(x-px) + (y-py)*(y-py) + (z-pz)*(z-pz);
    }
};
struct PlayerbotAI {
    bool spellKnown = true;
    float spellRange = 40.0f, rangedRange = 30.0f;
    bool GetSpellRange(char const*, float* range) { *range = spellRange; return spellKnown; }
};
struct Player : Unit {
    Map map;
    PlayerbotAI ai;
    FixtureClass playerClass = CLASS_PRIEST;
    uint32 GetGUIDLow() const { return 1; }
    FixtureClass getClass() const { return playerClass; }
    PlayerbotAI* GetPlayerbotAI() { return &ai; }
    Map* GetMap() { return &map; }
    float GetCombinedCombatReach(Unit const* target, bool) const { return reach + target->reach; }
};
struct Heading { float x = 1, y = 0; };
namespace ai { namespace dpsfsm {
    struct Config { bool configured = false; double healRange = 0; } config;
    Config* Mem(uint32) { return &config; }
    double TP(Config* memory, char const*, double fallback) {
        return memory->configured ? memory->healRange : fallback;
    }
} }
namespace partypos {
    enum FixtureRole : uint8 { ROLE_MELEE, ROLE_TANK, ROLE_HEALER, ROLE_RANGED };
    float RangedRotationRange(Player* member, float) { return member->ai.rangedRange; }
    bool SlotHasLosTo(Unit*, Map* map, float, float, float) { return map->los; }
}
struct Result { float range; bool works; };
'''

TESTS = r'''
unsigned checks = 0, failures = 0;
void check(bool ok, char const* name) {
    ++checks;
    if (!ok) ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
}
struct Scene {
    Player bot, tank;
    bool healer = true, leading = false;
    Heading heading;
    Scene() { ai::dpsfsm::config = {}; }
    Result At(float x, float y = 0, float z = 0) {
        return Evaluate(&bot, &tank, &tank, healer, leading, heading, ai::spread::Point{x, y, z});
    }
};
int main() {
    check(ai::dpsfsm::HealingTargetRange(nullptr) == 0.0f, "null_healer_range_zero");
    {
        Scene s;
        check(s.At(0).range == 35.0f, "default_range_capped_at_35");
        check(s.At(37.9f).works, "center_37_9_with_two_reaches_allowed");
        check(!s.At(38.0f).works, "center_38_rejected");
        check(!s.At(40.0f).works, "center_40_rejected");
        check(!s.At(43.0f).works, "center_43_rejected");
        check(s.At(0, 37.9f).works, "y_axis_center_distance_allowed");
        check(s.At(0, 0, 37.9f).works, "z_axis_center_distance_allowed");
        s.bot.reach = 2.0f; s.tank.reach = 4.0f;
        check(s.At(40.9f).works, "live_combined_reaches_used");
        check(!s.At(41.0f).works, "changed_reaches_exact_boundary_rejected");
    }
    {
        Scene s;
        s.bot.ai.spellRange = 20.0f;
        check(s.At(0).range == 20.0f, "actual_short_spell_tightens_range");
        check(s.At(22.9f).works, "short_spell_just_inside_allowed");
        check(!s.At(23.0f).works, "short_spell_exact_boundary_rejected");
        check(!s.At(24.0f).works, "short_spell_outside_rejected");
        s.bot.ai.spellKnown = false;
        check(s.At(0).range == 30.0f, "native_spell_lookup_fallback_preserved");
        check(s.At(32.9f).works, "fallback_just_inside_allowed");
        check(!s.At(33.0f).works, "fallback_exact_boundary_rejected");
    }
    {
        Scene s;
        ai::dpsfsm::config.configured = true; ai::dpsfsm::config.healRange = 25.0;
        check(s.At(0).range == 25.0f, "configured_shorter_range_preserved");
        check(s.At(27.9f).works, "configured_just_inside_allowed");
        check(!s.At(28.0f).works, "configured_exact_boundary_rejected");
        ai::dpsfsm::config.healRange = 45.0;
        check(s.At(0).range == 40.0f, "actual_spell_limits_long_configured_range");
        check(s.At(42.9f).works, "long_configured_just_inside_allowed");
        check(!s.At(43.0f).works, "long_configured_exact_boundary_rejected");
    }
    {
        Scene s;
        s.bot.map.los = false;
        check(!s.At(20.0f).works, "blocked_los_rejected");
        s.bot.map.los = true;
        check(s.At(20.0f).works, "effective_los_allowed");
        s.tank.x = 10.0f; s.leading = true;
        check(!s.At(11.0f).works, "leading_tank_forward_point_rejected");
        check(s.At(9.0f).works, "leading_tank_backward_point_allowed");
        check(s.At(10.0f, 1.0f).works, "leading_tank_perpendicular_point_allowed");
        s.heading.x = -1.0f;
        check(s.At(11.0f).works, "reversed_heading_flips_allowed_side");
        check(!s.At(9.0f).works, "reversed_heading_flips_rejected_side");
        s.leading = false;
        check(s.At(9.0f).works, "stationary_tank_direction_gate_inactive");
    }
    {
        Scene s; s.healer = false;
        check(s.At(0).range == 30.0f, "ranged_rotation_range_preserved");
        check(s.At(33.0f).works, "ranged_exact_boundary_stays_inclusive");
        check(!s.At(33.01f).works, "ranged_outside_boundary_rejected");
        s.bot.map.los = false;
        check(!s.At(20.0f).works, "ranged_los_gate_preserved");
        s.bot.map.los = true; s.leading = true;
        check(!s.At(1.0f).works, "ranged_tank_direction_gate_preserved");
        check(s.At(-1.0f).works, "ranged_backward_side_allowed");
    }
    std::cout << "TOTAL " << checks << " FAILED " << failures << '\n';
    return failures ? 1 : 0;
}
'''


def run_fixture(position_path, source_path, coordinator_path, output_dir, mutation_check):
    geometry_path = MODULE / 'playerbot/SpreadGeometry.h'
    paths = [position_path, source_path, coordinator_path, geometry_path]
    inputs = {str(path): path.read_bytes() for path in paths}
    position = inputs[str(position_path)].decode('utf-8-sig')
    source = inputs[str(source_path)].decode('utf-8-sig')
    coordinator = inputs[str(coordinator_path)].decode('utf-8-sig')
    tick, tick_meta, offset = function(position, 'TickExplosionBand', position_path)
    healing_range, healing_meta, _ = function(source, 'HealingTargetRange', source_path)
    usable_range, usable_meta, _ = function(coordinator, 'UsableCombatRange', coordinator_path)
    role, role_meta = statement(tick, r'^[ \t]+uint8 const role = healer\b', 'TickExplosionBand::role',
                                position_path, position, offset)
    range_code, range_meta = statement(tick, r'^[ \t]+float const range = healer\b', 'TickExplosionBand::range',
                                      position_path, position, offset)
    can_work, can_meta = statement(tick, r'^[ \t]+auto const canWork\s*=', 'TickExplosionBand::canWork',
                                  position_path, position, offset, block=True)
    preamble = PREAMBLE.replace('GEOMETRY_HEADER', json.dumps(geometry_path.as_posix()))
    prefix = [preamble, 'namespace ai { namespace dpsfsm {', healing_range, '} }',
              'namespace partypos {', usable_range, '}']

    def fixture_parts(range_definition, predicate):
        return prefix + [
            'Result Evaluate(Player* bot, Unit* anchor, Player* tank, bool healer, bool tankLeading, '
            'Heading heading, ai::spread::Point const& point) {',
            role, range_definition, predicate, 'return {range, canWork(point)};', '}', TESTS]

    def compile_and_run(label, parts):
        fixture = output_dir / (label + '.cpp')
        binary = output_dir / label
        fixture.write_text('\n\n'.join(parts) + '\n', encoding='utf-8')
        command = ['g++', '-std=c++17', '-O0', '-g', '-Wall', '-Wextra', '-Werror',
                   '-fsanitize=undefined', '-fno-sanitize-recover=undefined',
                   str(fixture), '-o', str(binary)]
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

    compiler = subprocess.run(['g++', '--version'], capture_output=True, text=True,
                              encoding='utf-8', errors='replace', check=True, timeout=15)
    report = dict(created_at=dt.datetime.now(dt.timezone.utc).isoformat(),
                  runtime=dict(python=sys.version, compiler=compiler.stdout.splitlines()[0]),
                  inputs=[dict(path=path, sha256=hashlib.sha256(data).hexdigest()) for path, data in inputs.items()],
                  extracted=[tick_meta, healing_meta, usable_meta, role_meta, range_meta, can_meta],
                  mutations=[], limitations=[
                      'Offline geometric admission boundary only; complete TickExplosionBand state and slot selection are not executed.',
                      'The production range expression, complete canWork lambda, UsableCombatRange and HealingTargetRange execute unchanged.',
                      'Native GetSpellRange and TP/Mem configuration lookup are controlled fixture inputs.',
                      'Combat reach, DIST_CALC_NONE squared center distance and SlotHasLosTo are explicit stubs; native collision/LOS is not simulated.',
                      'tankLeading and heading are supplied; native spline ownership, heading derivation, hazard avoidance and pathfinding are outside this test.',
                      'No cast, movement, GCD, healing delivery or game test is claimed.',
                  ])
    actual = compile_and_run('prince_healing_position', fixture_parts(range_code, can_work))
    report.update(actual)
    report.update(passed=sum(test['passed'] for test in actual['tests']), total=len(actual['tests']))
    if report['total'] != EXPECTED_CHECKS:
        report['error'] = 'Expected {} dynamic checks, got {}.'.format(EXPECTED_CHECKS, report['total'])
    if mutation_check and actual['build_exit'] == 0:
        pattern = (r'std::min\((partypos::UsableCombatRange\(\s*bot\s*,\s*anchor\s*,\s*role\s*,\s*false\s*\))'
                   r',\s*ai::dpsfsm::HealingTargetRange\(bot\)\)')
        old_range, replaced = re.subn(pattern, r'\1', range_code)
        if replaced != 1:
            raise ValueError('Uncapped-range mutation requires exactly one production min expression.')
        inclusive, replaced = re.subn(r'\bdistSq < reach \* reach\b', 'distSq <= reach * reach', can_work)
        if replaced != 1:
            raise ValueError('Inclusive-boundary mutation requires exactly one strict healer comparison.')
        for label, mutated_range, predicate, required in [
            ('old_uncapped_healing_range', old_range, can_work, UNCAPPED_FAILURES),
            ('inclusive_healer_boundary', range_code, inclusive, INCLUSIVE_FAILURES),
        ]:
            negative = compile_and_run(label, fixture_parts(mutated_range, predicate))
            failed = {test['name'] for test in negative['tests'] if not test['passed']}
            detected = (negative['build_exit'] == 0 and negative['test_exit'] == 1
                        and len(negative['tests']) == EXPECTED_CHECKS and required.issubset(failed))
            negative.update(name=label, detected=detected, expected_failures=sorted(required), observed_failures=sorted(failed))
            report['mutations'].append(negative)
            if not detected:
                report['error'] = 'Required regression assertions did not detect mutation: ' + label
    report['source_unchanged_during_run'] = all(Path(path).read_bytes() == data for path, data in inputs.items())
    if not report['source_unchanged_during_run']:
        report['error'] = 'Production input changed during run; rerun against stable inputs.'
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--position', type=Path, default=MODULE / 'playerbot/EncounterPositioning.h')
    parser.add_argument('--source', type=Path, default=MODULE / 'playerbot/strategy/DpsFsm.cpp')
    parser.add_argument('--coordinator', type=Path, default=MODULE / 'playerbot/PartyPositionCoordinator.h')
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--mutation-check', action='store_true')
    args = parser.parse_args()

    def run(directory, retained):
        directory.mkdir(parents=True, exist_ok=True)
        report = run_fixture(args.position.expanduser().resolve(), args.source.expanduser().resolve(),
                             args.coordinator.expanduser().resolve(), directory, args.mutation_check)
        (directory / 'results.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        summary = {key: report[key] for key in ('passed', 'total', 'build_exit', 'test_exit', 'source_unchanged_during_run')}
        summary['failed'] = [test['name'] for test in report['tests'] if not test['passed']]
        summary['mutations'] = [dict(name=item['name'], detected=item['detected'], failed=len(item['observed_failures']))
                                for item in report['mutations']]
        summary['report'] = str(directory / 'results.json') if retained else 'TemporaryDirectory; automatically removed.'
        if report.get('error'):
            summary['error'] = report['error']
        print(json.dumps(summary, ensure_ascii=False))
        if report.get('diagnostic'):
            print(report['diagnostic'], file=sys.stderr)
        return 0 if (report['build_exit'] == 0 and report['test_exit'] == 0
                     and report['passed'] == report['total'] == EXPECTED_CHECKS and not report.get('error')) else 1

    try:
        if args.output_dir is not None:
            return run(args.output_dir.expanduser().resolve(), True)
        with tempfile.TemporaryDirectory(prefix='playerbots-prince-position-') as temporary:
            return run(Path(temporary), False)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print('Prince healing-position fixture failed: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
