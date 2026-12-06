#!/usr/bin/env python3
"""Run real Jan'alai FSM routing/recovery helpers in local WSL with sanitizers.

Production functions are extracted verbatim, including the real Jan'alai
classifiers, map scan, damage-area classification and complete threat gate.
World APIs, spell effects and native execution are explicit doubles. This is
not full-core compilation, live mana-return measurement or a seed-effect test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from CombatDecisionLayersTest import block as extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='DpsFsm.cpp override for negative controls')
    parser.add_argument('--output-dir', type=Path)
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    path = args.source or module / 'playerbot/strategy/DpsFsm.cpp'
    source = path.read_text(encoding='utf-8-sig')
    manifest = []

    def take(marker, source_path=path, text=source):
        value = extract(text, marker)
        manifest.append({'file': str(source_path), 'symbol': marker.strip(),
                         'sha256': hashlib.sha256(value.encode()).hexdigest()})
        return value

    code = '\n\n'.join(take(marker) for marker in (
        '    enum class ThreatLevel',
        '    char const* ThreatLevelName(',
        '    static bool JanalaiLooseSingleTarget(',
        '    ThreatLevel EvalThreat(',
        '    bool WarlockThreatOk(',
        '    bool UseManaPotion(BotMem* m, Snapshot& s, double pctOverride)\n',
        '    bool PalProtJudgementUp(',
        '    static bool TickCollectorManaRecovery(',
        '    static bool TickJanalaiCollectorRecovery(',
        '    static bool KeepJanalaiSeedCast(',
        '    static bool TryEncounterAddAoe(',
    ))
    code = code.replace('enum class ThreatLevel { Wait, Throttle, Open }',
                        'enum class ThreatLevel { Wait, Throttle, Open };', 1)
    generated = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    generated = generated.replace('// PRODUCTION_HELPERS', code)
    tactics_path = module / 'playerbot/JanalaiTactics.h'
    tactics = tactics_path.read_text(encoding='utf-8-sig')
    shared = '\n\n'.join(take(marker, tactics_path, tactics) for marker in (
        '    inline bool IsHatcher(',
        '    inline instance_zulaman* ActiveInstance(',
        '    inline Tanks AssignTanks(',
        '    inline std::vector<Creature*> ArenaCreatures(',
        '    inline std::vector<Creature*> Hatchlings(Player* bot)\n    {',
        '    inline bool LooseHatchling(',
        '    inline bool CollectorRecovering(',
        '    inline bool DamageTargetCollected(',
    ))
    generated = generated.replace('// SHARED_JANALAI_HELPERS', shared)
    attack_path = module / 'playerbot/strategy/actions/AttackAction.cpp'
    attack = attack_path.read_text(encoding='utf-8-sig')
    threat = '\n\n'.join(take(marker, attack_path, attack) for marker in (
        '    bool IsThreatDamageEffect(',
        'bool AttackAction::IsDamageArea(',
        '    bool IsUtilityBlizzard(',
        'bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target)\n',
        'bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell, unsigned seedExplosions)',
    ))
    generated = generated.replace('// REAL_ATTACK_THREAT_GATE', threat)
    generated = generated.replace('// REAL_JANALAI_DAMAGE_READY', take('    static bool JanalaiDamageReady('))
    # TickInner is too large for this focused fixture. Check the real call order
    # so this helper cannot drift below the ordinary tank upkeep dispatch.
    inner = take('    static bool TickInner(')
    recovery = inner.index('TickJanalaiCollectorRecovery(ai, m, bot)')
    assert 'TickSurvival(ai)' not in inner   # survival runs once in PlayerbotAI::UpdateAI
    assert inner.index('TickPriorityProtection(ai, m, bot)') < recovery
    assert inner.index('MechanicPosition(ai, m, playerPullMovement)') < recovery
    assert recovery < inner.index('TickTankFsm(ai, m, ts)')
    focus = take('    static bool TryEncounterAddFocus(')
    assert focus.index('KeepJanalaiSeedCast(bot)') < focus.index('m->encounterFocus.Clear()')
    assert '!janalai::LooseHatchling(bot, add)' in focus
    assert 'janalai::LooseHatchling(bot, add) ? 1u' in focus
    tank = take('    ai::dpsfsm::TickResult TickTankFsm(')
    assert 'State st = State::Maintain;' in tank
    assert 'State st = m->state' not in tank
    assert 'LogTransition(ai, m, s, st);' in tank

    with tempfile.TemporaryDirectory(prefix='janalai-loose-recovery-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiLooseRecoveryTest.cpp', output / 'JanalaiLooseRecoveryTest'
        cpp.write_text(generated, encoding='utf-8')
        (output / 'source_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
        build = subprocess.run(['g++', '-std=c++17', '-O0', '-g', '-fno-pie', '-no-pie',
                                '-fsanitize=address,undefined', '-I' + str(module), str(cpp), '-o', str(binary)],
                               capture_output=True, text=True, timeout=60)
        (output / 'compile.log').write_text(build.stdout + build.stderr, encoding='utf-8')
        if build.returncode:
            print(build.stdout + build.stderr, end='')
            return build.returncode
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        (output / 'result.log').write_text(result.stdout + result.stderr, encoding='utf-8')
        print(result.stdout + result.stderr, end='')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
