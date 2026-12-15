#!/usr/bin/env python3
"""Exercise optional player packets, ordinary spline routes, serialization and stops."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[4])
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--compiler', default='g++-10')
    parser.add_argument('--g3d-library', type=Path, default=Path('/root/nb-build/dep/g3dlite/libg3dlite.a'))
    parser.add_argument('--negative-control', action='store_true', help='Disable the optional player packet dispatch.')
    parser.add_argument('--stop-negative-control', action='store_true', help='Restore the stale server position at ordinary stops.')
    parser.add_argument('--facing-negative-control', action='store_true', help='Allow facing-only requests to replace active bot routes.')
    parser.add_argument('--follow-negative-control', action='store_true', help='Reintroduce the 1.5-yard endpoint continuity gate.')
    parser.add_argument('--speed-negative-control', action='store_true', help='Keep caller velocity for player direction packets.')
    parser.add_argument('--ground-heartbeat-negative-control', action='store_true',
                        help='Restore the floor correction heartbeat that bypasses player synchronization.')
    parser.add_argument('--hybrid-negative-control', action='store_true', help='Promote native follow to player packets again.')
    parser.add_argument('--leg-facing-negative-control', action='store_true', help='Restore fixed facing across path bends.')
    args = parser.parse_args()
    root = args.source_root.resolve()
    output = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-strafe-'))
    output.mkdir(parents=True, exist_ok=True)
    read = lambda name: (root / name).read_text(encoding='utf-8-sig')
    unit = read('src/game/Entities/Unit.cpp')
    obj = read('src/game/Entities/Object.h')
    init = read('src/game/Movement/MoveSplineInit.cpp')
    spline = read('src/game/Movement/MoveSpline.cpp')
    opcodes = read('src/game/Server/Opcodes.h')
    enum_ops = extract(opcodes, 'enum Opcodes') + ';'
    declarations = '\n'.join(extract(obj, marker) + ';' for marker in
                             ['struct Position\n', 'enum UnitMoveType\n', 'enum MovementFlags\n', 'class MovementInfo\n'])
    definitions = '\n\n'.join(extract(unit, marker) for marker in [
        'void MovementInfo::Write(', 'float Unit::GetXYFlagBasedSpeed(uint32 moveFlags)', 'void Unit::UpdateSplineMovement(',
        'void Unit::DisableSpline(', 'void Unit::EndSpline(', 'void Unit::SetFacingTo(float ori)'])
    # Keep world relocation lightweight, but execute the actual ground admission
    # expression and dispatch branch reached by UpdateSplineMovement/follow polls.
    position = extract(unit, 'void Unit::UpdateSplinePosition(')
    ground_admission = position[position.index('    bool const settledGroundBot ='):
                                position.index('    m_lastMoveTime =')]
    ground_dispatch = extract(position, '    if (settledGroundBot')
    leg_facing = extract(position, '    if (movespline->UsesPlayerMovement() && !movespline->Finalized())')
    if args.leg_facing_negative_control:
        leg_facing = ''
    if args.ground_heartbeat_negative_control:
        ground_dispatch = ground_dispatch.replace(
            'if (settledGroundBot && !movespline->UsesPlayerMovement())', 'if (settledGroundBot)', 1)
    definitions += ('\nvoid Unit::UpdateSplinePosition() {\n'
                    '    auto p = spline.ComputePosition();\n'
                    '    if (transport) p.x += transport->offsetX;\n'
                    '    Position pos(p.x,p.y,p.z,p.orientation);\n'
                    + leg_facing.replace('        faced = true;\n', '') + '\n'
                    '    bool const relocateOnly = false;\n'
                    + ground_admission +
                    '    SetPosition(pos.x,pos.y,pos.z,pos.o);\n'
                    '    if (!player) m_movementInfo.ChangePosition(pos.x,pos.y,pos.z,pos.o);\n'
                    + ground_dispatch + '\n}\n')
    definitions += '\nnamespace Movement {\n' + '\n'.join(extract(init, marker) for marker in [
        'MovementFlags MoveSplineInit::PlayerMovementDirection(',
        'float MoveSplineInit::PlayerMovementFacing(',
        'void MoveSplineInit::SendPlayerMovement(', 'void MoveSplineInit::Stop(']) + '\n}\n'
    if args.stop_negative_control:
        definitions = definitions.replace('bool const serverDriven = IsServerDrivenMover(unit);',
                                          'bool const serverDriven = IsServerDrivenMover(unit); (void)serverDriven;')
        definitions = definitions.replace('if (serverDriven && !move_spline.Finalized())',
                                          'if (playerMovement && !move_spline.Finalized())')
        definitions = definitions.replace('if (!serverDriven && !move_spline.Finalized())',
                                          'if (!move_spline.Finalized())')
        definitions = definitions.replace(extract(init, '        if (serverDriven)\n'), '')
    # Keep the actual movement flag and wire-dispatch sections. Terrain admission
    # remains covered by the existing collision tests and the complete core build.
    flags = init[init.index('        uint32 moveFlags ='):init.index('        if (!args.Validate(&unit))')]
    velocity_marker = '        if (args.playerMovement)\n        {\n            // Observers extrapolate'
    tail = init[init.index(velocity_marker):init.index('    void MoveSplineInit::Stop(')]
    if args.follow_negative_control:
        tail = tail.replace('&& !move_spline.Finalized();',
                            '&& !move_spline.Finalized()\n'
                            '            && (move_spline.FinalDestination()-args.path.back()).squaredLength()<=2.25f;', 1)
    if args.speed_negative_control:
        tail = tail.replace(extract(init, velocity_marker), '')
    guard = extract(init, '        if (args.playerMovement &&')
    promotion = extract(init, '        if (!args.playerMovement && !args.nativeMovement')
    if args.hybrid_negative_control:
        promotion = promotion.replace(' && !args.nativeMovement', '')
    facing_guard = extract(init, '        if (facingOnly && unit.IsPlayer()')
    if args.facing_negative_control:
        facing_guard = ''
    if args.negative_control:
        tail = tail.replace('        if (args.playerMovement)\n', '        if (false)\n', 1)
    # Launch's diagnostic callback lives before the extracted wire sections.
    # Keep their production trace calls and stub only the logging dependency.
    launch = ('int32 Movement::MoveSplineInit::LaunchWire() {\n'
              '    auto trace = [](char const*) {};\n'
              '    auto botMoveTrace = [](char const*, char const*) {};\n'
              '    bool const previousActive = !unit.movespline->Finalized();\n'
              '    uint32 const previousSplineId = unit.movespline->GetId();\n'
              '    uint32 const previousSplineAge = previousActive\n'
              '        ? uint32(double(unit.movespline->GetElapsedValue()) * double(unit.movespline->Duration())) : 0;\n'
              '    bool const facingOnly = args.path.empty() && args.flags.isFacing();\n'
              '    bool const pathEmpty = args.path.empty();\n'
              '    (void)facingOnly; (void)previousActive; (void)previousSplineId; (void)previousSplineAge;\n'
              + facing_guard + '\n'
              '    if (args.path.empty()) MoveTo(Vector3(unit.GetPositionX(),unit.GetPositionY(),unit.GetPositionZ()));\n'
              '    Vector3 realPosition(unit.GetPositionX(),unit.GetPositionY(),unit.GetPositionZ());\n'
              '    if (unit.GetTransport()) unit.GetTransport()->CalculatePassengerOffset(realPosition.x,realPosition.y,realPosition.z,nullptr);\n'
              '    args.path[0] = unit.movespline->Finalized() ? realPosition : Vector3(unit.movespline->ComputePosition());\n'
              + promotion + '\n' + guard + flags + tail)
    fixture = Path(__file__).with_name('TankStrafeProtocol.in.cpp').read_text(encoding='utf-8')
    generated = fixture.replace('// INSERT_OPCODES', enum_ops).replace('// INSERT_DECLARATIONS', declarations)
    collision_source = read('src/game/Movement/MovementCollision.h')
    collision = '\n'.join(extract(collision_source, marker) for marker in (
        '    template<class SegmentCheck, class CycleHandler>', '    template<class SegmentCheck>'))
    packet_source = read('src/game/Movement/packet_builder.cpp')
    generated = generated.replace('// INSERT_COLLISION', collision)
    generated = generated.replace('// INSERT_PACKETS', packet_source[packet_source.index('namespace Movement'):])
    create = extract(read('src/game/Entities/Object.cpp'), '    if (updateFlags & UPDATEFLAG_LIVING)')
    generated = generated.replace('// INSERT_CREATE', create)
    generated = generated.replace('// INSERT_SPLINE', spline[spline.index('namespace Movement'):])
    generated = generated.replace('// INSERT_PRODUCTION', definitions + '\n' + launch)
    common = '''#pragma once
#include "Platform/Define.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#define MANGOS_ASSERT assert
#define M_PI_F 3.14159265358979323846f
struct TestLog { template<class... T> void outError(T...) {} };
inline TestLog sLog;
'''
    (output / 'Common.h').write_text(common, encoding='utf-8')
    cpp = output / 'generated.cpp'
    cpp.write_text(generated, encoding='utf-8')
    command = [args.compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unknown-pragmas',
               '-Wno-cast-function-type', '-Wno-deprecated-copy', '-ffunction-sections', '-fdata-sections', '-O0',
               '-I', str(output), '-I', str(root / 'src/shared'), '-I', str(root / 'src/game'),
               '-I', str(root / 'dep/g3dlite'), '-I', str(root / 'dep/include/utf8cpp'),
               str(cpp), str(root / 'src/game/Movement/spline.cpp'), str(args.g3d_library),
               '-Wl,--gc-sections', '-lpthread', '-ldl', '-lz', '-o', str(output / 'test')]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'compile.log').write_text(build.stdout, encoding='utf-8')
    if build.returncode:
        print('\n'.join(line for line in build.stdout.splitlines() if 'error:' in line)[:5000])
        return build.returncode
    result = subprocess.run([str(output / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
    print(result.stdout, end='')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
