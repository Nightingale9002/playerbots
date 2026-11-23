import unittest

from fixed_gear_spell_stats import damage_bonus_stats, effective_spellpower


def aura(mask, amount=40):
    return {"EffectApplyAuraName1": 13, "EffectMiscValue1": mask,
            "EffectBasePoints1": amount - 1}


class DamageSchoolTests(unittest.TestCase):
    def test_frost_damage_is_not_arcane_or_shadow_damage(self):
        stats = damage_bonus_stats(aura(16), 1)
        self.assertEqual(effective_spellpower(stats, 16), 40)
        self.assertEqual(effective_spellpower(stats, 64), 0)
        self.assertEqual(effective_spellpower(stats, 32), 0)

    def test_general_damage_is_counted_once(self):
        stats = damage_bonus_stats(aura(126), 1)
        self.assertEqual(dict(stats), {"splpwr": 40})
        for school in (2, 4, 8, 16, 32, 64):
            self.assertEqual(effective_spellpower(stats, school), 40)

    def test_multi_school_damage_does_not_double_count(self):
        stats = damage_bonus_stats(aura(4 | 32), 1)
        self.assertEqual(effective_spellpower(stats, 4), 40)
        self.assertEqual(effective_spellpower(stats, 32), 40)
        self.assertEqual(effective_spellpower(stats, 64), 0)

    def test_general_and_school_bonuses_stack(self):
        stats = damage_bonus_stats(aura(126, 20), 1)
        stats.update(damage_bonus_stats(aura(32), 1))
        self.assertEqual(effective_spellpower(stats, 32), 60)
        self.assertEqual(effective_spellpower(stats, 4), 20)

    def test_physical_damage_is_not_spell_damage(self):
        self.assertEqual(dict(damage_bonus_stats(aura(1), 1)), {})
        self.assertEqual(effective_spellpower(damage_bonus_stats(aura(127), 1), 2), 40)

    def test_missing_mask_is_not_treated_as_general_damage(self):
        spell = aura(32)
        del spell["EffectMiscValue1"]
        with self.assertRaises(KeyError):
            damage_bonus_stats(spell, 1)


if __name__ == "__main__":
    unittest.main()
