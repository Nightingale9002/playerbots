#!/usr/bin/env python3
"""Execute eagle-gauntlet helpers, idle obstacles and the mechanic Execute branch.

Functions/branch are extracted verbatim. World, roster, threat, search and path
interfaces are explicit stubs. This does not run a server, real navigation,
spell effects, or an encounter simulation.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    while ';' in source[start:source.index('{', start)]:
        start = source.index(marker, start + len(marker))
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='eagle-stages-'))
    out.mkdir(parents=True, exist_ok=True)
    sources = {
        'playerbot/encounters/akilzon/akilzon.h': (root / 'playerbot/encounters/akilzon/akilzon.h').read_bytes(),
        'playerbot/encounters/akilzon/akilzon.cpp': (root / 'playerbot/encounters/akilzon/akilzon.cpp').read_bytes(),
        'playerbot/PullbackSafety.cpp': (root / 'playerbot/PullbackSafety.cpp').read_bytes(),
        'playerbot/PullbackSafety.h': (root / 'playerbot/PullbackSafety.h').read_bytes(),
        'playerbot/strategy/actions/PartyPositionActions.cpp':
            (root / 'playerbot/strategy/actions/PartyPositionActions.cpp').read_bytes(),
        'playerbot/TankCarryPolicy.h': (root / 'playerbot/TankCarryPolicy.h').read_bytes(),
        'playerbot/TargetRulePolicy.h': (root / 'playerbot/TargetRulePolicy.h').read_bytes(),
        'playerbot/EncounterPositioning.h': (root / 'playerbot/EncounterPositioning.h').read_bytes(),
        'playerbot/BotMovementPrimitives.h': (root / 'playerbot/BotMovementPrimitives.h').read_bytes(),
        'playerbot/strategy/DpsFsm.cpp': (root / 'playerbot/strategy/DpsFsm.cpp').read_bytes(),
    }
    tactics = sources['playerbot/encounters/akilzon/akilzon.h'].decode('utf-8-sig').replace('\r\n', '\n')
    safety = sources['playerbot/PullbackSafety.cpp'].decode('utf-8-sig').replace('\r\n', '\n')
    actions = sources['playerbot/strategy/actions/PartyPositionActions.cpp'].decode('utf-8-sig').replace('\r\n', '\n')
    geometry = sources['playerbot/PullbackSafety.h'].decode('utf-8-sig').replace('\r\n', '\n')
    carry = sources['playerbot/TankCarryPolicy.h'].decode('utf-8-sig').replace('\r\n', '\n')
    constants = '\n'.join(re.search(
        r'    constexpr [^\n]*\b' + name + r'\b[^\n]*;', tactics).group(0)
        for name in ['GauntletEagle', 'GauntletWarrior', 'GauntletWalkers',
                     'GauntletProtectors', 'GauntletTempest'])
    functions = extract(tactics, 'struct GauntletProgress') + ';\n'
    implementation = sources['playerbot/encounters/akilzon/akilzon.cpp'].decode('utf-8-sig').replace('\r\n', '\n')
    functions += 'Player* GauntletTank(Player*);\n'
    functions += extract(implementation, 'namespace {') + '\n'
    functions += extract(implementation, 'void GauntletBeginFrame(') + '\n'
    functions += 'bool GauntletRaidReady(Player*,float,float,float,float,bool = true,bool = false);\n'
    functions += 'bool GauntletPatrolClear(Player*,std::vector<pullback::Point> const&);\n'
    functions += 'bool GauntletPairPulled(Player*,size_t);\n'
    functions += 'uint32 GauntletStage(Player*);\n'
    functions += '\n\n'.join(extract(implementation, marker) for marker in [
        'bool GauntletActive(', 'bool GauntletFinished(',
        'Player* GauntletTank(',
        'std::set<Unit*> GauntletEnemies(Player* bot)',
        'Player* GauntletPullTank(', 'bool GauntletSpawnDead(',
        'GauntletProgress& GauntletMemory(',
        'bool GauntletOnFoot(', 'bool GauntletPreparingWithLeader(', 'void GauntletMountResolved(',
        'GauntletRide GauntletRideOf(', 'static bool GauntletOpeningRoute(',
        'bool GauntletWantsMount(', 'bool GauntletCampOpening(',
        'bool GauntletCampCombatReady(', 'bool GauntletTravelHeld(',
        'void GauntletCampConsecrated(', 'bool GauntletRideSlot(',
        'uint32 ComputeGauntletStage(', 'uint32 GauntletStage(',
        'bool GauntletDamageHeld(',
        'bool GauntletAdvanceReady(', 'bool GauntletTankAdvance(',
        'bool GauntletBurstTarget(',
        'bool GauntletRunIn(',
        'void GauntletGroundPoint(',
        'bool InsideConsecration(Unit* unit, DynamicObject* ground)',
        'bool GauntletRaidReady(', 'bool GauntletPairPulled(',
        'static bool GauntletPatrolIntersectsRoute(', 'bool GauntletPatrolClear(', 'Creature* GauntletFocusedWalker(',
        'Player* GauntletAssignedTank(', 'bool GauntletPermitsPull(', 'void GauntletAppendPullTargets(', 'bool GauntletPermitsApproach(',
        'bool GauntletAdvanceSlot(', 'Player* GauntletReturnTank(',
        'DynamicObject* GauntletConsecration(', 'bool GauntletAoeTargetAllowed(',
        'bool GauntletRangedPosition(', 'bool GauntletPositionActive(',
        'bool GauntletRouteAllowed(',
        'bool GauntletCasterSlot(', 'bool GauntletNeedsMove(', 'bool GauntletSlot('])
    obstacle_functions = '\n\n'.join(extract(safety, marker) for marker in [
        'float ObstacleDistance(', 'bool PermittedIdleHostile(',
        'std::vector<Obstacle> LiveObstacles(', 'bool RouteSafe(', 'bool MoveAllowed(',
        'bool AdmittedEncounterApproach('])
    # The idle-hazard layer must ask the same shared admission question as the
    # route layer; a drift back to a local copy would silently re-block pulls.
    hazards_text = (root / 'playerbot/strategy/values/HazardsValue.cpp').read_text(encoding='utf-8-sig')
    hazards_text = hazards_text.replace('\r\n', '\n')
    idle_hazard = extract(hazards_text, 'bool IdleMobHazard(')
    assert 'AdmittedEncounterApproach(bot, unit)' in idle_hazard, 'idle hazards must reuse the shared admission'
    template = Path(__file__).with_name('EagleGauntletStagesTest.in.cpp').read_text(encoding='utf-8')
    generated = template.replace('// INSERT_GAUNTLET_RIDE_TYPE', extract(tactics, 'enum class GauntletRide') + ';')
    generated = generated.replace('// INSERT_GAUNTLET', constants + '\n' + functions)
    generated = generated.replace('std::vector<pullback::Point>* checkedPath, pullback::FailureDetails* failure)',
        'std::vector<pullback::Point>* checkedPath = nullptr, pullback::FailureDetails* failure = nullptr)')
    generated = generated.replace('// INSERT_OBSTACLES', obstacle_functions)
    geometry_functions = '\n\n'.join(extract(geometry, marker) for marker in [
        'void RecordObstacleFailure(', 'void Bound(', 'bool Outside(',
        'float SegmentDistance(', 'bool Clear('])
    generated = generated.replace('// INSERT_GEOMETRY', geometry_functions)
    generated = generated.replace('// INSERT_EXECUTE_FLOOR_GUARD',
        re.search(r'    if \(bot->HasAura\(29768\)\) return false;', actions).group(0))
    prefix_functions = re.search(r'    constexpr float MaxStep[^\n]*;', carry).group(0)
    prefix_functions += '\n' + '\n\n'.join(extract(carry, marker) for marker in [
        'template<class PointT> inline bool Finite(',
        'template<class PointT> inline float Distance(',
        'template<class PointT> inline float PathLength(',
        'template<class PointT> inline std::vector<PointT> ShortPrefix('])
    generated = generated.replace('// INSERT_TANKCARRY', prefix_functions)
    execute = extract(actions, 'bool MoveToPartySlotAction::Execute(')
    # Execute's actual mechanic branch, without unrelated seat/formation setup.
    generated = generated.replace('// INSERT_EXECUTE_MECHANIC', extract(execute, 'if (mechanic)\n'))
    generated = generated.replace('// INSERT_FULL_EXECUTE', execute)
    primitives = sources['playerbot/BotMovementPrimitives.h'].decode('utf-8-sig').replace('\r\n', '\n')
    generated = generated.replace('// INSERT_PATH_OPTIONS', extract(primitives, 'struct PathOptions') + ';')
    generated = generated.replace('// INSERT_EXECUTE_PATH', extract(primitives, 'inline bool ExecutePath('))
    positioning = sources['playerbot/EncounterPositioning.h'].decode('utf-8-sig').replace('\r\n', '\n')
    generated = generated.replace('// INSERT_REQUIRED_HAZARD', extract(positioning, 'inline bool RequiredMechanicRouteHazard('))
    fsm = sources['playerbot/strategy/DpsFsm.cpp'].decode('utf-8-sig').replace('\r\n', '\n')
    generated = generated.replace('// INSERT_RIDE_TICK', extract(fsm, 'static bool TickGauntletRide('))
    cpp = out / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    manifest = {name: hashlib.sha256(data).hexdigest() for name, data in sources.items()}
    manifest['generated.cpp'] = hashlib.sha256(cpp.read_bytes()).hexdigest()
    (out / 'source_hashes.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    build = subprocess.run([
        'g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-O1', '-g',
        '-I', str(root),
        '-fsanitize=address,undefined', '-fno-pie', '-no-pie', str(cpp),
        '-o', str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print(build.stdout)
        return build.returncode
    result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    (out / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    print('Source SHA256: ' + json.dumps(manifest, sort_keys=True))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
