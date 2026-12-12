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
    parser.add_argument('--taunt-only', action='store_true', help='Run production and only the immunity negative control.')
    parser.add_argument('--before-pull-header', type=Path, help='Optional old PullStrategy.h for the forced-combat-clear negative control.')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='tank-pull-orders-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {
        'orders': root / 'playerbot/TankPullOrders.h',
        'runtime': root / 'playerbot/EncounterGroupRuntime.cpp',
        'janalai': root / 'playerbot/encounters/janalai/janalai.cpp',
        'split': root / 'playerbot/strategy/TankSplit.h',
        'dps': root / 'playerbot/strategy/DpsFsm.cpp',
        'control': root / 'playerbot/CombatControl.h',
        'actions': root / 'playerbot/strategy/actions/PullActions.cpp',
        'position': root / 'playerbot/strategy/actions/PositionAction.cpp',
        'movement': root / 'playerbot/strategy/actions/MovementActions.cpp',
        'event': root / 'playerbot/strategy/Event.h',
        'ai_header': root / 'playerbot/PlayerbotAI.h',
        'ai_source': root / 'playerbot/PlayerbotAI.cpp',
        'mgr': root / 'playerbot/PlayerbotMgr.cpp',
        'random_mgr': root / 'playerbot/RandomPlayerbotMgr.cpp',
        'core_chat': root.parents[1] / 'game/Chat/ChatHandler.cpp',
    }
    if args.source_root:
        paths = {name: args.source_root / path.relative_to(root)
                 if root in path.parents and (args.source_root / path.relative_to(root)).exists() else path for name, path in paths.items()}
    source_bytes = {name: path.read_bytes() for name, path in paths.items()}
    sources = {name: data.decode('utf-8-sig').replace('\r\n', '\n') for name, data in source_bytes.items()}
    generated = Path(__file__).with_name('TankPullOrders.in.cpp').read_text(encoding='utf-8')
    generated = generated.replace('// INSERT_EVENT',
        re.sub(r'^\s*#(?:include|pragma)[^\n]*\n', '', sources['event'], flags=re.MULTILINE))
    generated = generated.replace('// INSERT_CHAT_HOLDER', extract(sources['ai_header'], 'class ChatCommandHolder') + ';')
    # Keep every production helper definition verbatim; engine includes are replaced by fixture interfaces.
    orders = re.sub(r'^\s*#(?:include|pragma)[^\n]*\n', '', sources['orders'], flags=re.MULTILINE)
    generated = generated.replace('// INSERT_ORDERS', orders)
    generated = generated.replace('// INSERT_PLANNED_OWNER',
        extract(sources['runtime'], 'Player* PlannedOwner(') + '\n'
        + extract(sources['runtime'], 'bool HumanMainTankCouncilPull('))
    generated = generated.replace('// INSERT_JANALAI_TANKS', extract(sources['janalai'], 'Tanks AssignTanks('))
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
    generated = generated.replace('// INSERT_TAUNT_IMMUNITY', extract(sources['control'], 'inline bool IsImmuneToTaunt('))
    generated = generated.replace('// INSERT_TAUNT', extract(sources['dps'], 'static bool TryHandoffTaunt('))
    pal_taunt = extract(sources['dps'], 'bool PalTaunt(')
    assert pal_taunt.index('combatcontrol::IsImmuneToTaunt(enemy)') < pal_taunt.index('PalCastOnEnemyRaw(')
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

    # Execute the real identity allocation/fanout and split/queue statements.
    # Chat filters, unrelated commands and opcode decoding remain outside this
    # fixture; the tested input paths are ordinary pull/push, queue and pullback.
    chat = sources['core_chat']
    allocation = 'uint64 const botCommandId = ai::Event::NextCommandId();'
    assert chat.count(allocation) == 1
    core_calls = re.findall(r'^.*HandleCommand\([^\n]*;', chat, flags=re.MULTILINE)
    assert len(core_calls) == 13 and all('botCommandId' in call for call in core_calls)
    guild_start = chat.index('            PlayerbotMgr* mgr = GetPlayer()->GetPlayerbotMgr();')
    guild = chat[guild_start:chat.index('#endif', guild_start)]
    ai_command = extract(sources['ai_source'], 'void PlayerbotAI::HandleCommand(')
    split_ai = extract(ai_command, '    if (filtered.find(sPlayerbotAIConfig.commandSeparator)')
    prefix_ai = extract(ai_command, '    if (!sPlayerbotAIConfig.commandPrefix.empty())')
    pullback_ai = extract(ai_command, '    if (lang != LANG_ADDON && (type == CHAT_MSG_PARTY')
    delayed_ai = extract(ai_command, '    else if (type != CHAT_MSG_WHISPER && filtered.size() > 6')
    normal_ai = extract(ai_command, '    else\n    {\n        ChatCommandHolder cmd(filtered,')
    do_ai = extract(ai_command, '    if ((filtered.size() > 2 && filtered.substr(0, 2) == "d ")')
    chat_chain = extract(sources['mgr'], 'void PlayerbotMgr::HandleCommand(') + '\n'
    chat_chain += extract(sources['random_mgr'], 'void RandomPlayerbotMgr::HandleCommand(') + '\n'
    chat_chain += '''void WorldSession::DispatchGuild(std::string const&msg)
{uint32 type=CHAT_MSG_GUILD,lang=LANG_UNIVERSAL;
''' + allocation + '\n' + guild + '\n}\n'
    chat_chain += '''void PlayerbotAI::HandleCommand(uint32 type,std::string const&text,Player&fromPlayer,uint32 lang,uint64 commandId,uint32 commandPart)
{
    if (!commandId) commandId = Event::NextCommandId();
    auto&chatCommands=*commands;std::string filtered=text,pullbackCommand=text;
''' + pullback_ai + '\n' + split_ai + '\n' + prefix_ai + '\nif(false){}\n' + delayed_ai + '\n' + normal_ai + '\n}\n'
    chat_chain += '''void PlayerbotAI::HandleDo(std::string const&filtered,Player&fromPlayer,uint64 commandId,uint32 commandPart)
{
''' + do_ai + '\n}\n'
    generated = generated.replace('// INSERT_CHAT_CHAIN', chat_chain)
    generated = generated.replace('// INSERT_CONSOLE_COMMAND',
        extract(sources['mgr'], 'std::string PlayerbotHolder::HandleConsoleCmd('))

    # Execute real entry guards too, without duplicating all engine movement/pathfinding interfaces.
    for marker, name in [('bool TankApproach(', 'ProductionApproachGuard')]:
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
            ('encounter_duties_ignored',
             'if (ai::encountergroup::HasAssignedOwner(bot, mob))\n        {\n            v.owner = ai::encountergroup::Owner(bot, mob);',
             'if (false)\n        {\n            v.owner = ai::encountergroup::Owner(bot, mob);',
             'encounter co-owner supersedes manual opening claim without boss-specific IDs'),
            ('encounter_pursuit_ignored',
             'if (mob && ai::encountergroup::HasAssignedOwner(bot, mob))\n            return ai::encountergroup::Owner(bot, mob) == bot;',
             'if (false) return false;',
             'encounter co-owner supersedes manual opening claim without boss-specific IDs'),
            ('prepull_duties_ignored', 'Player* planned = assignedTarget\n',
             'Player* planned = assignedTarget && encountergroup::HasAssignedOwner(bot, assignedTarget)\n',
             'pre-pull ready duties override nearest tank before combat'),
            ('immune_taunt_cast', '|| combatcontrol::IsImmuneToTaunt(enemy)', '',
             'taunt immune target never enters a cast path'),
            ('console_opening_legacy',
             'ai->HandleCommand(CHAT_MSG_WHISPER, sPlayerbotAIConfig.commandPrefix + param, *master);',
             'helper.ParseChatCommand(param, master);',
             'console opening queues native command without relying on blocked legacy engine'),
            ('broadcast_duplicate', 'if (!assignment.fresh) return true;\n        if (!assignment.tank)\n        {\n            ai->TellPlayerNoFacing(requester, "命令未执行，请检查目标和坦克状态。");',
             'if (!assignment.tank)\n        {\n            ai->TellPlayerNoFacing(requester, "命令未执行，请检查目标和坦克状态。");',
             'each new command immediately kicks one tank regardless of combat load and old orders'),
            ('old_chat_revived', 'commandId < claim.commandId ||', 'false ||',
             'late older chat identity cannot resurrect replaced target'),
            ('separator_part_ignored', 'commandPart <= claim.commandPart', 'true',
             'one real chat with two separator commands executes both parts exactly once'),
            ('immediate_kick_removed', '(void)opening.Execute(event);', '(void)opening;',
             'each new command immediately kicks one tank regardless of combat load and old orders'),
            ('per_bot_chat_id', 'HandleCommand(type, msg, *GetPlayer(), lang, botCommandId);',
             'HandleCommand(type, msg, *GetPlayer(), lang, ai::Event::NextCommandId());',
             'real chat opcode shares one identity across owned and random bot deliveries'),
            ('queue_identity_lost', 'Event event(source, param, owner);\n            event.SetCommandIdentity(holder.GetCommandId(), holder.GetCommandPart());',
             'Event event(source, param, owner);\n            event.SetCommandIdentity(0);',
             'actual chat queue and Event preserve target snapshot and deduplicate broadcast'),
            ('queue_snapshot_ignored', 'if (event.hasPullTarget()) return ai->GetUnit(event.getPullTarget());',
             'if (event.getPullAssignee()) return ai->GetUnit(event.getPullTarget());',
             'actual chat queue and Event preserve target snapshot and deduplicate broadcast'),
        ]
        for name, before, after, expected in mutations:
            if args.taunt_only and name != 'immune_taunt_cast': continue
            if generated.count(before) != 1:
                raise RuntimeError('Negative control requires one production anchor: ' + name)
            variants.append((name, generated.replace(before, after, 1), expected))
    if args.before_pull_header:
        before_header = args.before_pull_header.read_text(encoding='utf-8-sig')
        before_helpers = 'namespace ai {\n' + extract(before_header, 'inline bool HasCombatEnemy(') + '\n'
        before_helpers += extract(before_header, 'inline void ClearStalePartyCombat(') + '\n}\n'
        before_source = generated.replace('// INSERT_COMBAT_HELPERS', before_helpers)
        anchor = '    const float maxPullDistance = sPlayerbotAIConfig.reactDistance * 3;'
        assert before_source.count(anchor) == 1
        before_source = before_source.replace(anchor, '    ai::ClearStalePartyCombat(bot);\n' + anchor, 1)
        variants.append(('before_forced_combat_clear', before_source,
                         'pull and push preserve tank party and human combat on acceptance pickup or rejection'))
    env = os.environ.copy()
    env['ASAN_OPTIONS'] = 'detect_leaks=1:abort_on_error=1'
    env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
    report = {
        'scope': 'Verbatim TankPullOrders definitions and extracted production command functions; engine interfaces are stubs.',
        'candidate_overlay': str(args.source_root) if args.source_root else None,
        'limitations': ['No real spell emission, navmesh movement, server ticks or database.',
                        'TankApproach executes its combat ownership guard; generic movement is covered separately.',
                        'Healer selection, spell range and immediate PullAction kickoff are controlled interfaces.',
                        'Chat opcode executes its identity allocation and guild fanout; manager/random-manager methods are complete.',
                        'AI command handling executes production split, ordinary/delayed/pullback queue and immediate do statements; unrelated filters are omitted.',
                        'Delayed-holder execution assumes it is due; no wall-clock scheduling is simulated.'],
        'compiler': subprocess.check_output(['g++', '--version'], text=True).splitlines()[0],
        'sources': {name: {'path': str(paths[name]), 'sha256': hashlib.sha256(data).hexdigest()}
                    for name, data in source_bytes.items()}, 'runs': {},
    }
    for name, source, expected in variants:
        cpp = out / (name + '.cpp')
        executable = out / (name + '.bin')
        source = source.replace('RaidOpeningCountdownHeld(bot, countdown->GetTarget())', 'countdown && false')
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
