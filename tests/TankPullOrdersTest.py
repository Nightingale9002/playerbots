#!/usr/bin/env python3
"""Execute production one-tank order allocation and command routing with controlled interfaces."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import subprocess
import tempfile


def extract(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    if marker.startswith('struct '):
        end += 1
    return source[start:end]


def guard_statement(body, marker):
    """Keep a production if and its complete block, including movement cleanup."""
    position = body.index(marker)
    start = body.rfind('if (', 0, position)
    end = position
    depth = 1
    while depth:
        end += 1
        depth += (body[end] == '(') - (body[end] == ')')
    end += 1
    while body[end].isspace():
        end += 1
    if body[end] == '{':
        block_end = end + 1
        depth = 1
        while depth:
            depth += (body[block_end] == '{') - (body[block_end] == '}')
            block_end += 1
        return body[start:block_end]
    return body[start:body.index(';', end) + 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-root', type=Path, help='Optional candidate source overlay; missing files use repository sources.')
    parser.add_argument('--skip-negative-controls', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-pull-orders-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {
        'orders': root / 'playerbot/TankPullOrders.h',
        'split': root / 'playerbot/strategy/TankSplit.h',
        'dps': root / 'playerbot/strategy/DpsFsm.cpp',
        'actions': root / 'playerbot/strategy/actions/PullActions.cpp',
        'position': root / 'playerbot/strategy/actions/PositionAction.cpp',
        'movement': root / 'playerbot/strategy/actions/MovementActions.cpp',
        'event': root / 'playerbot/strategy/Event.h',
        'ai_header': root / 'playerbot/PlayerbotAI.h',
        'ai_source': root / 'playerbot/PlayerbotAI.cpp',
    }
    if args.source_root:
        paths = {name: args.source_root / path.relative_to(root)
                 if (args.source_root / path.relative_to(root)).exists() else path for name, path in paths.items()}
    source_bytes = {name: path.read_bytes() for name, path in paths.items()}
    sources = {name: data.decode('utf-8-sig').replace('\r\n', '\n') for name, data in source_bytes.items()}
    generated = Path(__file__).with_name('TankPullOrders.in.cpp').read_text(encoding='utf-8')
    generated = generated.replace('// INSERT_EVENT',
        re.sub(r'^\s*#(?:include|pragma)[^\n]*\n', '', sources['event'], flags=re.MULTILINE))
    generated = generated.replace('// INSERT_CHAT_HOLDER', extract(sources['ai_header'], 'class ChatCommandHolder') + ';')
    # Keep every production helper definition verbatim; engine includes are replaced by fixture interfaces.
    orders = re.sub(r'^\s*#(?:include|pragma)[^\n]*\n', '', sources['orders'], flags=re.MULTILINE)
    generated = generated.replace('// INSERT_ORDERS', orders)
    plans = '\n\n'.join(extract(sources['split'], marker) for marker in [
        'struct PullPlan', 'inline std::mutex& PullPlanMutex(', 'inline std::map<uint32, PullPlan>& PullPlans(',
        'inline PullPlan GetPullPlan(', 'inline void SetPullPlan(', 'inline Player* PullOwner(',
        'struct Verdict', 'inline Verdict Decide(', 'inline bool AllowsPullAttack('])
    generated = generated.replace('// INSERT_PLAN', plans)
    actions = sources['actions']
    generated = generated.replace('// INSERT_COMMAND', 'constexpr float kPullRangeShorten = 2.0f;\n' +
        '\n\n'.join(extract(actions, marker) for marker in [
            'float PullMaxDistance(', 'bool PullFallsBackToAttack(', 'bool NeedsPullPosition(', 'void SetPullEscort(']))
    generated = generated.replace('// INSERT_REQUEST', extract(actions, 'bool PullRequestAction::Execute('))
    generated = generated.replace('// INSERT_GET_TARGET', extract(actions, 'Unit* PullMyTargetAction::GetTarget(')
                                  .replace('PullMyTargetAction::GetTarget', 'PullRequestAction::GetTarget', 1))
    generated = generated.replace('// INSERT_POSITION', extract(sources['position'], 'bool PositionAction::Execute('))
    generated = generated.replace('// INSERT_SYNC_RETURN', extract(sources['position'], 'void ai::SyncAssignedPullback('))
    generated = generated.replace('// INSERT_REACH_USEFUL', extract(actions, 'bool ReachPullAction::isUseful('))
    generated = generated.replace('// INSERT_START', extract(actions, 'bool PullStartAction::Execute('))
    generated = generated.replace('// INSERT_TAUNT', extract(sources['dps'], 'static bool TryHandoffTaunt('))
    queued_branches = '\n'.join(extract(sources['ai_source'], marker) for marker in [
        'else if (command == "pullback"', 'else if (command == "pull" ||'])
    generated = generated.replace('// INSERT_QUEUE_PROCESS', '''void PlayerbotAI::ProcessQueued(ChatCommandHolder holder)
{
    std::queue<ChatCommandHolder> chatCommands;chatCommands.push(holder);
    for(bool once=true;once;once=false)
    {
        std::string command=holder.GetCommand();Player*owner=holder.GetOwner();
        if(false) {}
''' + queued_branches + '''
    }
}''')

    # Execute real entry guards too, without duplicating all engine movement/pathfinding interfaces.
    for marker, name in [('bool TankApproach(', 'ProductionApproachGuard'),
                         ('bool MovementAction::ChaseTo(', 'ProductionChaseGuard')]:
        key = 'dps' if name == 'ProductionApproachGuard' else 'movement'
        body = extract(sources[key], marker)
        if 'tanksplit::AllowsPullAttack' not in body:
            raise RuntimeError('Expected production ownership guard missing: ' + marker)
        guard = guard_statement(body, 'tanksplit::AllowsPullAttack')
        generated = generated.replace('// INSERT_' + name.upper(),
            'bool ' + name + '(Player* bot, Unit* target)\n{\n    Unit* obj=target; (void)obj;\n    ' + guard + '\n    return true;\n}')
    fsm_guard = guard_statement(extract(sources['dps'], 'ai::dpsfsm::TickResult TickTankFsm('),
                                'tanksplit::AllowsPullAttack')
    generated = generated.replace('// INSERT_FSM_GUARD', '''void ProductionFsmGuard(Player*bot,Unit*&target)
{
    PlayerbotAI*ai=bot->ai;dpsfsm::BotMem memory;auto*m=&memory;dpsfsm::Snapshot s{bot,target};
''' + fsm_guard + '''
    target=s.target;
}''')

    variants = [('fixed', generated, None)]
    if not args.skip_negative_controls:
        mutations = [
            ('broadcast_duplicate', 'if (!assignment.fresh) return true; // Other deliveries of this same party order.',
             '// Duplicate delivery deliberately admitted.', 'broadcast starts exactly one ranged opener'),
            ('busy_tank_reused', 'if (Busy(tank, orders, now)) continue;',
             '// Busy reservation deliberately ignored.', 'second target is assigned to second tank'),
            ('lost_shared_rally', 'rally = {seed, bot->GetMapId(), bot->GetInstanceId(), false, {}};',
             'rally = {orders.back().seed, bot->GetMapId(), bot->GetInstanceId(), false, {}};',
             'two pulls retain first command rally after requester moves'),
            ('unowned_pack_adds', 'if (SameMap(order, bot))\n            {\n                Player* tank',
             'if (order.returnToRally && SameMap(order, bot))\n            {\n                Player* tank',
             'single ordered wave adds cannot be stolen by idle peer load balancing'),
            ('holding_tank_no_return', 'if (!opening && (!bot->IsInCombat() || bot->getAttackers().empty())) return;',
             'if (!opening) return;', 'holding first tank and second opener return to same rally'),
            ('queue_snapshot_ignored', 'if (event.hasPullTarget()) return ai->GetUnit(event.getPullTarget());',
             'if (event.getPullAssignee()) return ai->GetUnit(event.getPullTarget());',
             'queued broadcast retains original target after selection changes'),
            ('chase_not_stopped', 'if (bot->GetVictim() == obj) bot->AttackStop();\n        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);',
             'if (bot->GetVictim() == obj) bot->AttackStop();',
             'nonowner chase guard stops existing peer-wave attack and combat movement'),
            ('fsm_not_stopped', 'bot->AttackStop();\n            bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);',
             'bot->AttackStop();', 'real tank FSM clears in-flight peer-owned target and combat chase'),
            ('failed_order_retained', 'if (!keepManualTarget && ai) tankorders::Release(ai->GetBot(), target);',
             '// Failed allocation deliberately retained.', 'restored opener can retry same target immediately'),
            ('return_restarted', 'order.returnToRally && !order.returnStarted && SameMap(order, bot)',
             'order.returnToRally && SameMap(order, bot)',
             'completed holding return is not restarted next tick'),
        ]
        for name, before, after, expected in mutations:
            if generated.count(before) != 1:
                raise RuntimeError('Negative control requires one production anchor: ' + name)
            variants.append((name, generated.replace(before, after, 1), expected))
    env = os.environ.copy()
    env['ASAN_OPTIONS'] = 'detect_leaks=1:abort_on_error=1'
    env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
    report = {
        'scope': 'Verbatim TankPullOrders definitions and extracted production command functions; engine interfaces are stubs.',
        'candidate_overlay': str(args.source_root) if args.source_root else None,
        'limitations': ['No real spell emission, navmesh movement, server ticks or database.',
                        'TankApproach/ChaseTo execute only their exact production ownership guard.',
                        'Healer selection and spell range are controlled interfaces.'],
        'compiler': subprocess.check_output(['g++', '--version'], text=True).splitlines()[0],
        'sources': {name: {'path': str(paths[name]), 'sha256': hashlib.sha256(data).hexdigest()}
                    for name, data in source_bytes.items()}, 'runs': {},
    }
    for name, source, expected in variants:
        cpp = out / (name + '.cpp')
        executable = out / (name + '.bin')
        cpp.write_text(source, encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers',
                   '-pthread', '-g', '-O1', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                   '-fno-pie', '-no-pie', '-I', str(root), str(cpp), '-o', str(executable)]
        build = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (out / (name + '.compile.log')).write_text(build.stdout, encoding='utf-8')
        if build.returncode:
            print(build.stdout)
            return build.returncode
        result = subprocess.run([str(executable)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, timeout=20)
        (out / (name + '.results.txt')).write_text(result.stdout, encoding='utf-8')
        failed = [line[5:] for line in result.stdout.splitlines() if line.startswith('FAIL ')]
        sanitizer = any(term in result.stdout for term in ('AddressSanitizer', 'runtime error:', 'UndefinedBehaviorSanitizer'))
        passed = (result.returncode == 0 and not failed if name == 'fixed'
                  else result.returncode == 1 and expected in failed) and not sanitizer
        summary = result.stdout.splitlines()[-1] if result.stdout else ''
        report['runs'][name] = {'passed': passed, 'returncode': result.returncode, 'summary': summary,
                                'failed_checks': failed, 'sanitizer_error': sanitizer, 'compile_command': command}
        print(name + ': ' + summary)
        if name == 'fixed' and not passed:
            print(result.stdout, end='')
            break
    report['sources_unchanged_during_test'] = all(path.read_bytes() == source_bytes[name] for name, path in paths.items())
    report['passed'] = all(run['passed'] for run in report['runs'].values()) and report['sources_unchanged_during_test']
    (out / 'REGRESSION.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('passed=' + str(report['passed']) + ' output=' + str(out))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
