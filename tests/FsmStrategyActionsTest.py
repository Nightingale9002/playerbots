#!/usr/bin/env python3
"""Execute the production FSM strategy branch with explicit action/world interfaces."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(source, signature):
    begin = source.index(signature)
    brace = source.index('{', begin)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--source-file', type=Path, help='Compare a saved version of the production scanner.')
    parser.add_argument('--benchmark', action='store_true', help='Measure the real scanner with controlled inactive registrations.')
    parser.add_argument('--negative-control', choices=('legacy-support', 'missing-fsm-rule'))
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = (args.source_file or root / 'playerbot/strategy/FsmStrategyActions.cpp').read_text(encoding='utf-8-sig')
    fixture = (root / 'tests/FsmStrategyActionsTest.in.cpp').read_text(encoding='utf-8')
    support_rules = (root / 'playerbot/strategy/FsmSupportRules.h').read_text(encoding='utf-8-sig')
    support_rules = '\n'.join(line for line in support_rules.splitlines()
                              if not line.startswith(('#include', '#pragma')))
    strategy_header = (root / 'playerbot/strategy/Strategy.h').read_text(encoding='utf-8-sig')
    classes_header = (root.parents[1] / 'game/Globals/SharedDefines.h').read_text(encoding='utf-8-sig')
    fixture = fixture.replace('// PRODUCTION_SUPPORT_RULES', support_rules)
    if args.negative_control == 'legacy-support':
        source = source.replace('!autonomousReactions && !bossRule && IsFsmSupportAction(action)', 'false')
    if args.negative_control == 'missing-fsm-rule':
        support_rules = support_rules.replace('{CLASS_MAGE, "remove curse", "remove curse", ACTION_DISPEL},', '')
        # Replace the table in the fixture, without changing any production source.
        original_rules = (root / 'playerbot/strategy/FsmSupportRules.h').read_text(encoding='utf-8-sig')
        original_rules = '\n'.join(line for line in original_rules.splitlines()
                                   if not line.startswith(('#include', '#pragma')))
        fixture = fixture.replace(original_rules, support_rules)
    fixture = fixture.replace('// PRODUCTION_ENUMS', extract(strategy_header, 'enum ActionPriority') + ';\n'
                              + extract(classes_header, 'enum Classes') + ';')
    if args.benchmark:
        fixture = fixture[:fixture.index('int main() {')] + (root / 'tests/FsmStrategyScanBenchmark.in.cpp').read_text(encoding='utf-8')
    action_header = (root / 'playerbot/strategy/Action.h').read_text(encoding='utf-8-sig')
    timing = extract(action_header, 'virtual bool ShouldReactionInterruptCastBeforeExecute(')
    fixture = fixture.replace('// PRODUCTION_INTERRUPT_TIMING', timing)
    item_header = (root / 'playerbot/strategy/actions/UseItemAction.h').read_text(encoding='utf-8-sig')
    timing = extract(item_header, 'bool ShouldReactionInterruptCastBeforeExecute(')
    fixture = fixture.replace('// PRODUCTION_ITEM_INTERRUPT_TIMING', timing)
    for signature in ('static bool IsBossRuleSource(', 'static bool IsStunAction(', 'static bool IsFsmSupportAction(',
                      'static bool TankCollectionDispelDeferred(',
                      'static bool IsCombatMaintenanceRoot(',
                      'bool ai::dpsfsm::TickBossStrategyActions(',
                      'bool ai::dpsfsm::TickStrategyActions(',
                      'bool ai::dpsfsm::TickAutonomousReactions(',
                      'bool ai::dpsfsm::detail::TickRegisteredActions('):
        fixture = fixture.replace('// PRODUCTION_FUNCTIONS', extract(source, signature)
                                  + '\n\n// PRODUCTION_FUNCTIONS', 1)
    reactions = (root / 'playerbot/strategy/ReactionEngine.cpp').read_text(encoding='utf-8-sig')
    for signature in ('void Reaction::SetAction(', 'bool Reaction::Update(',
                      'bool ReactionEngine::IsEventTrigger(', 'void ReactionEngine::ProcessEventTriggers(',
                      'void ReactionEngine::ObserveEvents(', 'void ReactionEngine::Advance(', 'bool ReactionEngine::PrepareBossPriority(',
                      'bool ReactionEngine::PrepareAutonomous(', 'bool ReactionEngine::ExecuteAutonomous(',
                      'bool ReactionEngine::FindReaction(', 'bool ReactionEngine::CanPreemptMaintainedControl(',
                      'bool ReactionEngine::StartReaction(', 'void ReactionEngine::StopReaction(',
                      'bool ReactionEngine::Update(',
                      'bool ReactionEngine::ListenAndExecute(Action* action, Event& event)',
                      'bool ReactionEngine::ListenAndExecute(Action* action, Event& event, bool* realExecuted)',
                      'ai::Action* ReactionEngine::InitializeAction(',
                      'void ReactionEngine::SetReactionDuration(', 'bool ReactionEngine::CancelReaction(', 'void ReactionEngine::Reset(',
                      'bool ReactionEngine::CanUpdateAIReaction(', 'const Reaction* ReactionEngine::GetReaction('):
        body = extract(reactions, signature).replace('ai::Action* ReactionEngine::InitializeAction(',
                                                   'Action* ReactionEngine::InitializeAction(')
        fixture = fixture.replace('// PRODUCTION_REACTIONS', body + '\n\n// PRODUCTION_REACTIONS', 1)
    with tempfile.TemporaryDirectory(prefix='fsm-strategy-actions-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'actual.cpp', output / 'FsmStrategyActionsTest'
        cpp.write_text(fixture, encoding='utf-8')
        optimization = ['-O2'] if args.benchmark else ['-O0', '-g1', '-fsanitize=address,undefined']
        built = subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *optimization,
                                '-fno-pie', '-no-pie', str(cpp),
                                '-o', str(binary)], text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=180)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        if built.returncode:
            print(built.stdout, end='')
            return built.returncode
        result = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=60 if args.benchmark else 20)
        (output / 'results.txt').write_text(result.stdout, encoding='utf-8')
        print(result.stdout, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
