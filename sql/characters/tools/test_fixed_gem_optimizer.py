"""Counterexamples for capped ratings, socket rewards and unique/meta constraints."""
from collections import Counter
from copy import deepcopy
import unittest

from fixed_gem_data import GemData
from fixed_gem_optimizer import solve_gems, validate, socket_policy


class Data:
    def __init__(self, bonus=0, meta=False):
        self.items = {100: dict(socketColor_1=1 if meta else 4, socketColor_2=8 if meta else 4,
                               socketColor_3=8 if meta else 0, socketBonus=9 if bonus else 0)}
        self.stats = {1: Counter(str=12), 2: Counter(str=6, hitrtng=6),
                      3: Counter(hitrtng=12), 4: Counter(str=6, sta=6),
                      5: Counter(str=40), 8: Counter(spellcritstrkrtng=12), 9: Counter(str=bonus)}
        self.gems = {i: dict(item=i, enchant=i, color=color, condition=1 if i==8 else 0,
                              unique=i==5) for i, color in ((1,2),(2,6),(3,4),(4,10),(5,2),(8,1))}
        self.conditions = {1: dict(color=[4,0,0,0,0], comparator=[5,0,0,0,0],
                                   compare_color=[0]*5, value=[2,0,0,0,0])}
    def enchant_stats(self, eid, name):
        return self.stats[eid].copy()
    def allowed(self, gem, cls, phase):
        return True
    def meta_candidates(self, name):
        return [8]


def gear(base_hit=0, meta=False):
    return dict(phase=0, cls=1, tab=1, spec='fury', items={'0':100},
                totals={'hitrtng':base_hit}, weights={'str':2,'hitrtng':3,'sta':0},
                curves={'hitrtng':(12,0)}, hard_floors={})


class GemOptimizerTest(unittest.TestCase):
    def test_paired_physical_crit_is_scored_for_one_attack_type(self):
        data = GemData.__new__(GemData)
        data._stats_cache = {}
        # Separate +10 melee and +10 ranged critical rating effects.
        data.enchants = {3127: [3127, 5, 5, 0, 10, 10, 0, 0, 0, 0, 19, 20, 0]}
        for spec in ('fury', 'bm', 'combat'):
            with self.subTest(spec=spec):
                self.assertEqual(data.enchant_stats(3127, spec), Counter(critstrkrtng=10))

    def solve(self, d, g):
        return solve_gems(g,d,{'tables':{}},{'tables':{}},seconds=10)
    def test_capped_hit_does_not_beat_strength(self):
        d,g=Data(),gear(12)
        p=self.solve(d,g)
        self.assertEqual(p['totals']['hitrtng'],12)
        self.assertEqual(sorted(r['gem'] for r in p['gems']),[1,5])
    def test_actual_bonus_can_make_matching_worthwhile(self):
        d,g=Data(60),gear(12)
        p=self.solve(d,g)
        self.assertEqual(p['bonus_slots'],[0])
        self.assertEqual([r['gem'] for r in p['gems']],[2,2])
        self.assertEqual(p['totals']['str'],72)
    def test_meta_requires_colors_across_all_sockets(self):
        d,g=Data(meta=True),gear(12,True)
        p=self.solve(d,g)
        self.assertEqual([r['gem'] for r in p['gems']],[8,4,4])
        broken=deepcopy(p);broken['gems'][1]['gem']=1;broken['gems'][1]['enchant']=1
        with self.assertRaises(AssertionError):validate(broken,g,d)
    def test_unique_gem_cannot_repeat(self):
        d,g=Data(),gear(0)
        p=self.solve(d,g)
        self.assertEqual(sum(r['gem']==5 for r in p['gems']),1)
        broken=deepcopy(p)
        for r in broken['gems']:r.update(gem=5,enchant=5)
        with self.assertRaises(AssertionError):validate(broken,g,d)
    def test_insufficient_colors_is_infeasible(self):
        d,g=Data(meta=True),gear(0,True)
        d.items[100]['socketColor_3']=0
        with self.assertRaises(ValueError):self.solve(d,g)
    def test_bear_resilience_alternative_stops_preimmune_defense_scoring(self):
        g=gear();g.update(spec='bear',weights={'defrtng':4,'resirtng':1.2},
                          curves={'defrtng':(156,.08),'resirtng':(102,.08)})
        weights,curves=socket_policy(g,{'defrtng':65,'resirtng':104})
        self.assertEqual(weights,{'defrtng':.08,'resirtng':.08})
        self.assertFalse(curves)
    def test_protection_defense_keeps_small_avoidance_value_after_safety(self):
        g=gear();g.update(spec='protwar',weights={'defrtng':4},curves={})
        weights,curves=socket_policy(g,{'defrtng':400})
        self.assertEqual(weights['defrtng'],4)
        self.assertEqual(curves['defrtng'],(332,.1))


if __name__=='__main__':unittest.main()
