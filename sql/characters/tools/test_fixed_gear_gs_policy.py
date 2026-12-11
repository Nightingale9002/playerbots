"""Checks that hard constraints and the GS optimum cannot be traded for EP."""

import unittest

from fixed_gear_gs_policy import gear_score, hard_floors, requirements, weapon_suits_role, scoring
from fixed_gear_optimizer import Model, lock_optimum, talent_profile, gs_window


class GsPolicyTests(unittest.TestCase):
    def test_bounded_gs_tradeoff_cannot_choose_below_the_window(self):
        model = Model()
        maximum, useful, too_low = (model.variable() for _ in range(3))
        model.add({maximum: 1, useful: 1, too_low: 1}, 1, 1)
        high, low = gs_window(model, {maximum: 10000, useful: 9700, too_low: 9699}, 5, 'GS', 3)
        result, _ = lock_optimum(model, {useful: 100, too_low: 100000}, 5, 'EP')
        self.assertEqual((high, low), (10000, 9700))
        self.assertGreater(result.x[useful], .5)

    def test_ep_cannot_buy_lower_gs(self):
        model = Model()
        high = model.variable()
        lower = model.variable()
        model.add({high: 1, lower: 1}, 1, 1)
        _, optimum = lock_optimum(model, {high: 101, lower: 100}, 5, 'GS', integral=True)
        result, _ = lock_optimum(model, {lower: 1000000}, 5, 'EP')
        self.assertEqual(optimum, 101)
        self.assertGreater(result.x[high], .5)

    def test_hard_floor_can_require_a_lower_gs(self):
        model = Model()
        high = model.variable()
        lower = model.variable()
        model.add({high: 1, lower: 1}, 1, 1)
        model.add({lower: 142}, 142, 200)
        result, optimum = lock_optimum(model, {high: 101, lower: 100}, 5, 'GS', integral=True)
        self.assertEqual(optimum, 100)
        self.assertGreater(result.x[lower], .5)

    def test_same_gs_uses_ep(self):
        model = Model()
        first = model.variable()
        second = model.variable()
        model.add({first: 1, second: 1}, 1, 1)
        lock_optimum(model, {first: 100, second: 100}, 5, 'GS', integral=True)
        result, _ = lock_optimum(model, {first: 5, second: 6}, 5, 'EP')
        self.assertGreater(result.x[second], .5)

    def test_tiny_overcap_reduction_cannot_displace_useful_ep(self):
        model = Model()
        useful = model.variable()
        less_excess = model.variable()
        model.add({useful: 1, less_excess: 1}, 1, 1)
        lock_optimum(model, {useful: 100, less_excess: 100}, 5, 'GS', integral=True)
        lock_optimum(model, {useful: 200, less_excess: 50}, 5, 'EP')
        result, _ = lock_optimum(model, {useful: -1}, 5, 'excess', integral=True)
        self.assertGreater(result.x[useful], .5)

    def test_recovered_fixed_items_and_set_minima(self):
        pins, sets, _ = requirements('bear', 1)
        self.assertEqual({k: pins[k] for k in (0, 2, 9, 6, 4, 15)},
                         {0: 29098, 2: 29100, 9: 29097, 6: 29099, 4: 33579, 15: 29171})
        self.assertEqual(sets[640], 4)
        self.assertEqual(requirements('arcane', 2)[1][649], 2)
        self.assertEqual(requirements('bm', 3)[1][652], 2)
        self.assertEqual(requirements('feral', 0)[0][0], 8345)

    def test_hunter_gs_is_not_rounded_before_tie_breaking(self):
        item = dict(ItemLevel=115, Quality=4, InventoryType=26)
        units = gear_score(item, 3, 17)
        self.assertNotEqual(units % 10000, 0)
        self.assertEqual(units, 69 * 53224)

    def test_tank_historical_floors_and_actual_caster_talent(self):
        self.assertEqual(hard_floors('protwar', {})['hitrtng'], 95)
        self.assertEqual(hard_floors('protpal', {})['defrtng'], 332)
        self.assertEqual(hard_floors('fire', {'spell_hit_pct': 3})['spellhitrtng'], 164)
        self.assertNotIn('hitrtng', hard_floors('protwar', {}, 0))
        self.assertNotIn('hitrtng', hard_floors('bear', {}, 1))
        self.assertEqual(hard_floors('protwar', {}, 2)['hitrtng'], 95)

    def test_caster_weapon_cannot_fill_physical_mainhand(self):
        item = {'class': 2}
        caster = dict(splpwr=199, int=22, spellhitrtng=22, mledps=41.3)
        self.assertFalse(weapon_suits_role(item, caster, 'enhance', 15))
        self.assertTrue(weapon_suits_role(item, dict(atkpwr=30, critstrkrtng=12), 'enhance', 15))
        self.assertTrue(weapon_suits_role(item, caster, 'elemental', 15))

    def test_weapon_mastery_is_an_actual_dodge_reduction(self):
        from fixed_gear_rules import curves_for
        self.assertEqual(curves_for('fury', {'enemy_dodge_reduction_pct': 2})['exprtng'][0], 71)

    def test_tank_inherited_cap_uses_the_same_normalization(self):
        snapshot = {'tables': {'weight_data': [dict(id=5, field='defrtng', val=400)],
                                'weight_caps': [dict(id=5, field='defrtng', cap=332, capped=10)]}}
        weights, curves, _ = scoring(snapshot, 'protpal', 5, {})
        self.assertEqual(weights['defrtng'], 4)
        self.assertEqual(curves['defrtng'], (332, .1))

    def test_missing_weapon_weight_has_an_explicit_white_damage_baseline(self):
        snapshot = {'tables': {'weight_data': [dict(id=21, field='atkpwr', val=35)], 'weight_caps': []}}
        weights, _, provenance = scoring(snapshot, 'enhance', 21, {})
        self.assertAlmostEqual(weights['mledps'], 14 / 1.5)
        self.assertIn('approximation_not_user_EP', provenance['mledps'])
        snapshot['tables']['weight_data'].append(dict(id=21, field='mledps', val=70))
        self.assertEqual(scoring(snapshot, 'enhance', 21, {})[0]['mledps'], 2)

    def test_runtime_ranged_weapon_key_maps_to_local_field(self):
        snapshot = {'tables': {'weight_data': [dict(id=7, field='atkpwr', val=100),
                                               dict(id=7, field='rgddps', val=500)], 'weight_caps': []}}
        weights, _, provenance = scoring(snapshot, 'bm', 7, {})
        self.assertEqual(weights['rngdps'], 5)
        self.assertEqual(provenance['rngdps'], 'original_weight_scale')

    def test_survival_surefooted_reduces_ranged_hit_budget(self):
        tab = [0] * 22
        tab[0], tab[20], tab[21] = 1, 1 << 2, 0
        talent = [0] * 10
        talent[1], talent[2], talent[3], talent[6] = 1, 0, 0, 24283
        spell = dict(Id=24283, SpellName='Surefooted')
        for effect in (1, 2, 3):
            spell.update({f'EffectApplyAuraName{effect}': 54 if effect == 3 else 117,
                          f'EffectBasePoints{effect}': 2 if effect == 3 else 14})
        snapshot = dict(talent_config='AiPlayerbot.PremadeSpecName.3.1 = pve survival\n'
                                      'AiPlayerbot.PremadeSpecLink.3.1.70 = 3\n',
                        dbc={'TalentTab': {'rows': [tab]}, 'Talent': {'rows': [talent]}},
                        tables={'spells': [spell]})
        actual = talent_profile(snapshot, 3, 'pve survival', 'surv')
        self.assertEqual(actual['melee_hit_pct'], 3)
        self.assertEqual(hard_floors('surv', actual)['hitrtng'], 95)


if __name__ == '__main__':
    unittest.main()
