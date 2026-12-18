"""Substantive policy regression checks; no database or cloud connection.

Set FIXED_GEAR_INPUT/PLAN/BASELINE/TALENTS to additionally run mutation checks
against a complete generation. These catch regressions after a solver succeeds.
"""

from copy import deepcopy
import json
import os
from pathlib import Path
import unittest

from fixed_gear_migration import apply_patch_model, guarded_patch, migration_sql, read_baseline
from fixed_gear_rules import curves_for


class MigrationTests(unittest.TestCase):
    def test_hand_edit_on_any_target_preserves_every_row(self):
        before = {(0, 8, 0, 0): (30206, "head"), (0, 8, 0, 2): (30210, "shoulder")}
        desired = {k: (v[0] + 1, "new") for k, v in before.items()}
        patch = guarded_patch(before, desired)
        edited = dict(before); edited[(0, 8, 0, 2)] = (99999, "operator edit")
        after, conflicts = apply_patch_model(edited, patch)
        self.assertEqual(after, edited)
        self.assertEqual(conflicts, [(0, 8, 0, 2)])

    def test_repeat_is_noop_and_unrelated_roles_are_preserved(self):
        before = {(0, 11, 1, 0): (1, "old"), (0, 8, 3, 0): (27781, "mage tank")}
        patch = guarded_patch(before, {(0, 11, 1, 0): (8345, "Wolfshead Helm")})
        once, conflict = apply_patch_model(before, patch)
        twice, second_conflict = apply_patch_model(once, patch)
        self.assertFalse(conflict or second_conflict)
        self.assertEqual(once, twice)
        self.assertEqual(once[(0, 8, 3, 0)], before[(0, 8, 3, 0)])

    def test_missing_expected_row_is_a_conflict(self):
        key = (0, 1, 0, 0)
        patch = guarded_patch({key: (1, "old")}, {key: (2, "new")})
        self.assertTrue(apply_patch_model({}, patch)[1])
        sql, _ = migration_sql({key: (1, "old")}, {key: (2, "new")}, "fixture")
        self.assertIn("g.item_entry <=> p.new_entry", sql)

    def test_missing_baseline_row_is_inserted_once(self):
        key = (0, 1, 0, 0)
        patch = guarded_patch({}, {key: (2, "new")})
        once, conflict = apply_patch_model({}, patch)
        self.assertFalse(conflict)
        self.assertEqual(apply_patch_model(once, patch), (once, []))


class RatingBudgetTests(unittest.TestCase):
    def test_template_precision_reduces_special_melee_budget(self):
        self.assertEqual(curves_for("fury", {"melee_hit_pct": 3})["hitrtng"], (95, .86))
        self.assertEqual(curves_for("arms", {})["hitrtng"], (142, 0))

    def test_spell_hit_exact_boundary_and_shadow_talent(self):
        self.assertEqual(curves_for("fire", {"spell_hit_pct": 3})["spellhitrtng"][0], 164)
        self.assertEqual(curves_for("shadow", {"spell_hit_pct": 10})["spellhitrtng"][0], 76)
        self.assertEqual(curves_for("elemental", {"spell_hit_pct": 12})["spellhitrtng"][0], 51)
        self.assertEqual(curves_for("destro", {})["spellhitrtng"][0], 202)


class EquipmentAttackPowerTests(unittest.TestCase):
    def setUp(self):
        from fixed_gear_optimizer import GearData

        def attack_power_spell(name, amount):
            return dict(SpellName=name, Effect1=6, Effect2=0, Effect3=0,
                        EffectApplyAuraName1=99, EffectBasePoints1=amount - 1,
                        EffectMiscValue1=0)

        self.data = GearData.__new__(GearData)
        self.data.spells = {
            44901: attack_power_spell("Attack Power - Feral (+0337)", 337),
            15811: attack_power_spell("Attack Power 46", 46),
        }

    def test_feral_aura_does_not_count_as_general_attack_power(self):
        for spec in ("assassination", "combat", "subtlety", "fury", "balance", "feral", "bear"):
            with self.subTest(spec=spec):
                self.assertEqual(self.data.spell_stats(44901, spec)["atkpwr"],
                                 337 if spec in ("feral", "bear") else 0)
                self.assertEqual(self.data.spell_stats(15811, spec)["atkpwr"], 46)

    def test_hunter_weapon_counts_only_ranged_attack_power_auras(self):
        self.data.spells[15811].update(Effect2=6, EffectApplyAuraName2=124,
                                       EffectBasePoints2=45, EffectMiscValue2=0)
        for spec in ("bm", "marks", "surv"):
            with self.subTest(spec=spec):
                stats = self.data.spell_stats(15811, spec)
                self.assertEqual(stats["atkpwr"], 0)
                self.assertEqual(stats["rngatkpwr"], 46)
                self.assertEqual(self.data.spell_stats(44901, spec)["atkpwr"], 0)


@unittest.skipUnless(all(os.environ.get(k) for k in ("FIXED_GEAR_INPUT", "FIXED_GEAR_PLAN", "FIXED_GEAR_BASELINE", "FIXED_GEAR_TALENTS")),
                     "Complete input/plan paths not supplied")
class GeneratedPlanMutationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from fixed_gear_optimizer import GearData, load_snapshot
        from fixed_gear_validate import validate_loadout, validate_plan
        snapshot = load_snapshot(os.environ["FIXED_GEAR_INPUT"])
        snapshot["talent_config"] = Path(os.environ["FIXED_GEAR_TALENTS"]).read_text(encoding="utf-8-sig")
        cls.data = GearData(snapshot)
        cls.data.current = {k: v[0] for k, v in read_baseline(os.environ["FIXED_GEAR_BASELINE"]).items()}
        cls.plan = json.loads(Path(os.environ["FIXED_GEAR_PLAN"]).read_text(encoding="utf-8"))
        cls.validate_loadout = staticmethod(validate_loadout)
        cls.validate_plan = staticmethod(validate_plan)

    def row(self, name, phase):
        return deepcopy(next(r for r in self.plan["plan"] if r["spec"] == name and r["phase"] == phase))

    def test_complete_result_passes(self):
        self.assertEqual(self.validate_plan(self.plan, self.data), [])

    def test_high_ep_head_cannot_replace_wolfshead(self):
        row = self.row("feral", 3); row["items"]["0"] = 32235
        self.assertTrue(any("prescribed slot 0" in e for e in self.validate_loadout(row, self.data)))

    def test_breaking_bear_four_piece_is_rejected(self):
        row = self.row("bear", 1); row["items"]["2"] = 33300
        self.assertTrue(any("required set 640=4" in e for e in self.validate_loadout(row, self.data)))

    def test_t6_cannot_replace_cross_stage_arcane_t5(self):
        row = self.row("arcane", 3); row["items"]["0"] = 31056
        self.assertTrue(any("required set 649=2" in e for e in self.validate_loadout(row, self.data)))

    def test_staff_and_nonempty_offhand_is_rejected(self):
        row = self.row("feral", 2); row["items"]["16"] = 28734
        self.assertTrue(any("twohand/offhand" in e for e in self.validate_loadout(row, self.data)))

    def test_missing_matrix_row_is_rejected(self):
        value = deepcopy(self.plan); value["plan"].pop()
        self.assertTrue(any("exactly 112" in e for e in self.validate_plan(value, self.data)))

    def test_druid_cannot_equip_polearm_in_tbc(self):
        polearm = next(i for i in self.data.items.values() if i["class"] == 2 and i["subclass"] == 6)
        self.assertFalse(self.data.legal(polearm, 11, "feral", 15, 154))

    def test_shadow_only_damage_does_not_count_as_arcane(self):
        item = self.data.items[21869]  # Frozen Shadoweave: frost/shadow, no arcane.
        stats = self.data.item_stats(item, "arcane", 2)
        self.assertEqual(stats.get("splpwr", 0), 0)
        self.assertFalse(self.data.legal(item, 8, "arcane", 2, 154))


if __name__ == "__main__":
    unittest.main()
