#!/usr/bin/env python3
"""Run current Janalai admission/seed-priority/protection helpers with sanitizers.

Run in local WSL Ubuntu-20.04. Production definitions are extracted verbatim;
TargetRulePolicy.h is included directly. World APIs, tank assignment, the DB
ignore-mode lookup and core spell execution are explicit fixtures. Four AOE
call sites and the survival EmergencyCast branch are checked statically.
This is neither a full FSM test nor a live encounter/spell-effect test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from IllhoofAoeTest import extract


def sha256(text):
    return hashlib.sha256(text.encode()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, help='Persist generated source, binary, logs and summary here')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    dps_path = module / 'playerbot/strategy/DpsFsm.cpp'
    tactics_path = module / 'playerbot/JanalaiTactics.h'
    slows_path = module / 'playerbot/JanalaiSlows.h'
    flee_path = module / 'playerbot/FleeTargetPolicy.h'
    provenance_paths = (dps_path, tactics_path, slows_path, module / 'playerbot/TargetRulePolicy.h',
                        module / 'playerbot/strategy/DpsFsmPolicy.h', flee_path)
    source_sha256 = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in provenance_paths}
    dps, tactics, slows = (path.read_text(encoding='utf-8') for path in (dps_path, tactics_path, slows_path))
    definitions = {}

    def definition(source, marker):
        body = extract(source, marker)
        definitions[marker.strip()] = {'sha256': sha256(body), 'bytes': len(body.encode())}
        return body

    phase_enum = re.search(r'    enum class WarlockPhase \{[^\n]+', tactics).group(0)
    tactic_code = 'constexpr uint32 HatcherRight = 23818, HatcherLeft = 24504;\n' + phase_enum + '\n' + '\n\n'.join(definition(tactics, marker) for marker in (
        '    inline bool IsHatcher(',
        '    inline instance_zulaman* ActiveInstance(',
        '    inline bool Center(',
        '    inline std::vector<Creature*> ArenaCreatures(',
        '    inline std::vector<Creature*> Hatchlings(Player* bot)\n    {',
        '    inline WarlockPhase WarlockWork(',
        '    inline bool ReceivingPoint(',
        '    inline bool PickupPoint(',
        '    inline bool AtPickupPoint(',
        '    inline bool UnslowedHatchling(',
        '    inline bool HeldBy(',
        '    inline bool DamageTargetCollected(',
        '    inline Player* HatchlingProtectionTarget(',
    ))
    damage_code = '\n\n'.join(definition(dps, marker) for marker in (
        '    static void ResetJanalaiAoeEntries(',
        '    static bool JanalaiAoeReady(',
        '    static bool JanalaiDamageReady(',
        '    static bool JanalaiSeedPreferred(',
        '    static Creature* JanalaiSeedTarget(',
        '    bool DungeonFrostNovaAllowed(',
        '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, float x, float y, float z)',
    ))
    slow_code = re.search(r'    constexpr unsigned MinSlowTargets = \d+;', slows).group(0) + '\n\n'
    slow_code += '\n\n'.join(definition(slows, marker) for marker in (
        '    inline unsigned CountUnslowed(',
        '    inline bool TryImprovedBlizzard(',
        '    inline bool TryAreaSlow(',
    ))
    static_checks = []

    def require(name, condition):
        static_checks.append({'name': name, 'passed': bool(condition)})

    require('janalai_forbids_full_map_creature_scan', 'GetObjectsStore(' not in tactics)

    sites = (
        ('area_footprint', '    bool FsmAreaCanAffect('),
        ('seed_blast_footprint', '    bool WarlockSeedThreatSafe('),
        ('seed_center', '    static Creature* JanalaiSeedTarget('),
        ('encounter_aoe_center', '    static bool TryEncounterAddAoe('),
    )
    for name, marker in sites:
        body = definition(dps, marker)
        require(name + '_uses_helper_once', body.count('JanalaiDamageReady(') == 1)
        require(name + '_no_old_collection_bypass', 'janalai::DamageTargetCollected(' not in body)
    for name, marker in sites:
        require(name + '_uses_entry_gate', '!JanalaiAoeReady(' in extract(dps, marker))
    require('collector_observes_entries_before_cast_state',
            extract(dps, '    bool PalConsecrate(').index('JanalaiAoeReady(') <
            extract(dps, '    bool PalConsecrate(').index('if (s.casting)'))
    require('retry_reset_is_connected_to_frame',
            'ResetJanalaiAoeEntries(ai->GetBot(), m);' in extract(dps, '    void BeginFrame('))
    aoe_layer = extract(dps, '    static bool TryThreatAllowedAoe(')
    require('aoe_centers_prefer_actual_health',
            'return a.target->GetHealth() > b.target->GetHealth();' in aoe_layer)
    require('aoe_health_precedes_coverage', aoe_layer.index('if (a.target->GetHealth()') <
            aoe_layer.index('if (a.aoe30 != b.aoe30)'))
    area = extract(dps, '    bool FsmAreaCanAffect(')
    require('damage_gate_keeps_control_and_defensive_exemptions',
            re.search(r'if\s*\(damage\s*&&\s*!defensive\s*&&\s*enemy == primary\s*&&\s*!JanalaiDamageReady\(', area))
    require('ordinary_collateral_uses_half_footprint_budget',
            'if (threatTargets && threatPassed * 2 < threatTargets)' in area and
            'if (held && (AttackAction::UsesRankedTankCeiling(enemy, bot)' in area and
            'creaturecombat::GetThreatRule(enemy->GetMapId(), enemy->GetEntry()).Enabled()' in area)
    require('area_keeps_target_cc_and_native_footprint_guards', all(token in area for token in (
        'PossibleAttackTargetsValue::AllowsTarget(enemy, bot)',
        'enemy->HasBreakableByDamageCrowdControlAura()',
        'ai::spelladmission::CanAffect(bot, spell, enemy)',
        'enemy->IsWithinLOS(',
    )))
    mage_area = definition(dps, '    bool MageAreaSafe(')
    require('mage_has_one_area_admission_path', mage_area.count('FsmAreaCanAffect(') == 1 and
            'CountHostilesNear(' not in mage_area and 'GetTankThreat(' not in mage_area)
    warlock_threat = definition(dps, '    bool WarlockThreatOk(')
    require('warlock_single_target_gate_does_not_scan_collateral', 'CountHostilesNear(' not in warlock_threat)
    require('warlock_uses_shared_finish_budget', 'AttackAction::CanFinishWithinTankThreat(' in warlock_threat)
    require('area_primary_uses_jump_target_or_current_victim',
            'Unit* const primary = jumpTarget ? jumpTarget : bot->GetVictim();' in area)
    seed_safety = extract(dps, '    bool WarlockSeedThreatSafe(')
    require('seed_collection_checks_primary_without_ordinary_primary_veto',
            '!JanalaiDamageReady(s.bot, primary)' in seed_safety and
            'AttackAction::WaitingForTankThreat(ai, s.bot, primary)' not in seed_safety and
            'JanalaiDamageReady(s.bot, u)' not in seed_safety)
    require('seed_uses_half_actual_blast_budget',
            'passed * 2 >= blast.size()' in seed_safety and
            'AttackAction::WaitingForTankThreat(ai, s.bot, victim,' in seed_safety and
            'elite && victim != primary ? explosion : seedSpell, explosions)' in seed_safety)
    require('seed_preserves_ranked_tank_budget',
            'if (held && (elite || AttackAction::UsesRankedTankCeiling(victim, s.bot)' in seed_safety and
            'creaturecombat::GetThreatRule(victim->GetMapId(), victim->GetEntry()).Enabled()' in seed_safety)
    require('seed_keeps_native_blast_geometry_and_eligibility', all(token in seed_safety for token in (
        'ai::spelladmission::CanAffect(s.bot, explosion, u)',
        'ai::dpsfsm::policy::WithinRadius(dx, dy, dz, blastRadius)',
        'PossibleAttackTargetsValue::AllowsTarget(victim, s.bot)',
    )))
    seed = extract(dps, '    static bool TryJanalaiSeed(')
    require('seed_cast_uses_selected_center', 'JanalaiSeedTarget(ai, m)' in seed and
            'TryCast(ai, m, s, "seed of corruption", center)' in seed)
    selector = extract(dps, '    static Creature* JanalaiSeedTarget(')
    require('seed_selector_uses_real_preference_once',
            selector.count('JanalaiSeedPreferred(center, count, best, bestCount)') == 1)
    require('seed_selector_keeps_two_target_minimum',
            re.search(r'if\s*\(count < 2\s*\|\|\s*!JanalaiSeedPreferred\(', selector))
    require('seed_selector_keeps_native_cast_admission', '!ai->CanCastSpell(seedId, center, 0)' in selector)
    require('seed_selector_keeps_own_seed_exclusion',
            'center->GetSpellAuraHolder(seedId, bot->GetObjectGuid())' in selector)
    require('seed_selector_requires_fixed_eight_yard_pickup', '!janalai::AtPickupPoint(bot, center, 8.0f)' in selector)
    require('seed_selector_keeps_target_eligibility',
            '!PossibleAttackTargetsValue::AllowsDamageTarget(center, bot)' in selector)
    require('seed_selector_keeps_collection_and_uses_full_blast_admission',
            '!JanalaiDamageReady(bot, center)' in selector and
            'AttackAction::WaitingForTankThreat(ai, bot, center)' not in selector and
            'WarlockSeedThreatSafe(ai, m, seed)' in selector)
    require('seed_selector_keeps_native_footprint_count',
            'add->GetDistance(center, true, DIST_CALC_NONE) <= radius * radius' in selector and
            'ai::spelladmission::CanAffect(bot, explosion, add)' in selector)
    require('seed_selector_keeps_blast_safety_before_assignment',
            selector.index('if (!WarlockSeedThreatSafe(ai, m, seed)) continue;') <
            selector.index('best = center;'))
    survival = definition(dps, '    static bool TickSurvivalInstants(')
    require('protection_uses_survival_emergency_cast', re.search(
        r'if\s*\(Player\* warlock = janalai::HatchlingProtectionTarget\(bot\)\)\s*'
        r'if\s*\(EmergencyCast\(ai, m, support, "blessing of protection", warlock, true\)\)', survival))
    require('protection_has_survival_state_and_log', 'm->state = State::Survival;' in survival and
            '[JANALAI-PROTECTION]' in survival)
    require('survival_keeps_budget_guard', '!bot->IsInCombat() || ai->SkillIssuedThisTick()' in survival)
    require('survival_keeps_fsm_budget_scope', 'm->insideFsm = true;' in survival and
            '~Restore() { mem->insideFsm = previous; }' in survival)
    unit_area = definition(dps, '    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, Unit* target)')
    require('unit_area_nova_ban_before_manual_opening', unit_area.index('DungeonFrostNovaAllowed(') <
            unit_area.index('targetadmission::IsManualOpening('))
    require('slow_keeps_real_coordinate_area_admission',
            'dpsfsm::CanStartDamageArea(bot, spell, x, y, z)' in slow_code)
    require('slow_uses_fixed_pickup_point', 'if (!PickupPoint(bot, x, y, z)) return false;' in slow_code)
    require('slow_dispatch_remains_in_fsm', 'janalai::TryAreaSlow(ai, adds)' in dps)
    focus = definition(dps, '    static bool TryEncounterAddFocus(')
    require('janalai_focus_rescores_current_target', 'if (aran || dragonhawks || !oldReachable)' in focus)
    require('janalai_focus_enforces_current_reachability',
            'if (dragonhawks) { inRangeOnly = true; priorityAdd = 0; }' in focus and
            'if (dragonhawks && !reachable(add)) return;' in focus)
    require('janalai_focus_hatcher_priority_respects_pack_work',
            re.search(r'unsigned const hatchPriority = !dragonhawks \? 0u\s*'
                      r': janalai::IsHatcher\(add\) \? \(packWork \? 4u : 0u\)\s*'
                      r': \(janalai::LooseHatchling\(bot, add\) \? 1u\s*'
                      r': \(!packCaster && janalai::UnslowedHatchling\(add\) \? 2u : 3u\)\);', focus))
    flee_danger = definition(flee_path.read_text(encoding='utf-8'), '    inline bool HasDanger(')
    require('ordinary_flee_hold_precedes_pursuit_source',
            flee_danger.index('if (janalai::HoldAgainstHatchlings(bot)) return false;') <
            flee_danger.index('if (Source(bot, fallback)) return true;'))
    require('test_fixture_uses_npc_ids_from_encounter_header', all(re.search(pattern,
        (module.parents[1] / 'game/AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h')
            .read_text(encoding='utf-8')) for pattern in (
                r'NPC_JANALAI\s*=\s*23578', r'NPC_HATCHLING\s*=\s*23598')))

    template = Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    generated = template.replace('// @TACTICS@', tactic_code).replace('// @DAMAGE@', damage_code).replace('// @SLOWS@', slow_code)
    summary = {
        'scope': 'verbatim entry gate, remaining-health seed selector, admission/protection/slow helpers with explicit world and native-cast stubs',
        'source_sha256': source_sha256,
        'test_sha256': {str(path): hashlib.sha256(path.read_bytes()).hexdigest()
                        for path in (Path(__file__), Path(__file__).with_suffix('.in.cpp'))},
        'extracted_definitions': definitions,
        'static_checks': static_checks,
        'limits': [
            'Tank assignment and ignore-mode DB lookup are fixtures; real TargetRulePolicy is included.',
            'Full area/seed threat, focus and ordinary flee branches are statically checked, not executed; seed selector uses an explicit threat-acceptance stub.',
            'Shared CanFinishWithinTankThreat/DamageThreat implementations and database ignore rows are outside this fixture.',
            'Core CheckCast, LOS/range, mana/CD/GCD, interruptibility and movement budgets are not simulated.',
            'BoP availability/effect, real bomb timing, target selection scheduling and live survival remain game-test work.',
            'Hunter frost trap is a stub in this mage-only slow regression fixture.',
        ],
    }
    with tempfile.TemporaryDirectory(prefix='janalai-aoe-protection-') as temporary:
        output = args.output_dir or Path(temporary)
        output.mkdir(parents=True, exist_ok=True)
        cpp, binary = output / 'JanalaiAoeProtectionTest.cpp', output / 'JanalaiAoeProtectionTest'
        cpp.write_text(generated, encoding='utf-8')
        command = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                   '-fsanitize=address,undefined', '-fno-pie', '-no-pie', '-I', str(module), str(cpp), '-o', str(binary)]
        summary['compiler_command'] = command
        built = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        (output / 'compile.log').write_text(built.stdout, encoding='utf-8')
        summary['compile_returncode'] = built.returncode
        if built.returncode:
            print(built.stdout, end='')
            summary['passed'] = False
        else:
            run = subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, timeout=30)
            (output / 'run.stdout.log').write_text(run.stdout, encoding='utf-8')
            (output / 'run.stderr.log').write_text(run.stderr, encoding='utf-8')
            summary['run_returncode'] = run.returncode
            try:
                summary['runtime'] = json.loads(run.stdout)
            except json.JSONDecodeError:
                summary['runtime'] = {'parse_error': True}
            summary['passed'] = (run.returncode == 0 and not run.stderr and
                                 summary['runtime'].get('failed') == 0 and
                                 all(check['passed'] for check in static_checks))
            print(json.dumps({'runtime': {key: summary['runtime'].get(key)
                                          for key in ('checks', 'passed', 'failed')},
                              'failed_names': summary['runtime'].get('failed_names', [])}))
            if run.stderr:
                print(run.stderr, end='')
        summary['source_sha256_after'] = {
            str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in provenance_paths}
        summary['sources_unchanged_during_run'] = summary['source_sha256_after'] == source_sha256
        summary['passed'] = summary['passed'] and summary['sources_unchanged_during_run']
        (output / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
        print(json.dumps({'passed': summary['passed'],
                          'static_checks': len(static_checks),
                          'static_failed': [check['name'] for check in static_checks if not check['passed']],
                          'sources_unchanged_during_run': summary['sources_unchanged_during_run'],
                          'artifacts': str(output) if args.output_dir else 'temporary (removed on exit)'}))
        return 0 if summary['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
