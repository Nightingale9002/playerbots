"""Recovered GS-first policy; user EP values only break a locked GS optimum.

Historical constraints: generate_gear_gs_20261123.py, gear_plan_lp_report.md,
and subsequent fixed-gear corrections recorded in sql/characters/README.md.
No database writes. Equipment-only estimates are not character-sheet values.
"""

import math

from fixed_gear_rules import CASTERS, PHYSICAL, RELICS, curves_for

MODIFIERS = {1: 1, 2: .5625, 3: .75, 5: 1, 6: .75, 7: 1, 8: .75,
             9: .5625, 10: .75, 11: .5625, 12: .5625, 13: 1, 14: 1,
             15: .3164, 16: .5625, 17: 2, 20: 1, 21: 1, 22: 1,
             23: 1, 25: .3164, 26: .3164, 28: .3164}


def gear_score(item, cls, slot):
    """Historical base GS, in exact 1/10000 GS units (no gem/enchant model)."""
    if not item:
        return 0
    level, quality, inv = (item[k] for k in ('ItemLevel', 'Quality', 'InventoryType'))
    table = {4: (26, 1.2), 3: (.75, 1.8), 2: (8, 2)} if level > 81 else {
        4: (1.3, 1.3), 3: (1.84, 1.6), 2: (4, 2)}
    if quality not in table or inv not in MODIFIERS:
        raise ValueError(f'No established GS coefficient: quality={quality}, inventory={inv}')
    a, b = table[quality]
    base = max(0, math.floor((level-a) / b * MODIFIERS[inv] * 2.97))
    multiplier = 3164 if cls == 3 and slot in (15, 16) else 53224 if cls == 3 and slot == 17 else 10000
    return base * multiplier


def weapon_suits_role(item, stats, name, slot):
    """User-approved physical weapon gate; no arbitrary weapon-DPS cutoff."""
    physical = {'arms', 'fury', 'ret', 'bm', 'marks', 'surv',
                'assassination', 'combat', 'subtlety', 'enhance'}
    if not item or item['class'] != 2 or slot not in (15, 16, 17) or name not in physical:
        return True
    caster = any(stats.get(k, 0) > 0 for k in ('splpwr', 'splheal', 'int', 'spellhitrtng', 'spellcritstrkrtng', 'manargn'))
    physical_bonus = any(stats.get(k, 0) > 0 for k in
                         ('str', 'agi', 'atkpwr', 'rngatkpwr', 'hitrtng', 'critstrkrtng', 'hastertng', 'exprtng', 'armorpenrtng'))
    return not caster or physical_bonus


def requirements(name, phase):
    """Required set counts are minima, with every set still restricted to 0/2/4."""
    pins = {17: RELICS[name]} if name in RELICS else {}
    required = {}
    forbidden = {'arcane': {671}, 'ret': {680}, 'rdruid': {678},
                 'shadow': {674}, 'elemental': {635}, 'bm': {651}}.get(name, set())
    if name == 'feral':
        pins[0] = 8345
    if name == 'arcane' and phase >= 2:
        pins.update({0: 30206, 2: 30210})
        required[649] = 2
    if name == 'bear':
        if phase <= 1:
            pins[15] = 29171
        if phase == 1:
            pins.update({0: 29098, 2: 29100, 9: 29097, 6: 29099, 4: 33579})
            required[640] = 4
    if name == 'balance' and phase >= 2:
        required[643] = 4
    if name == 'bm':
        required[650 if phase <= 1 else 652] = 4 if phase <= 1 else 2
    if name in ('assassination', 'combat', 'subtlety') and phase >= 1:
        required[621 if phase == 1 else 622] = 2 if phase == 1 else 4
    if name == 'destro' and phase == 1:
        required[645] = 2
    if name == 'holy' and phase >= 2:
        required[665] = 4
    tier_six = {'protpal': 679, 'destro': 670, 'elemental': 684, 'balance': 677}
    if phase == 3 and name in tier_six:
        required[tier_six[name]] = 4
    return pins, required, forbidden


# Only numerical values actually supplied by the user override the old scales.
# Unspecified values retain the original scale and are labelled as such.
USER_EP = {
    'fury': dict(str=2.2, exprtng=3.72, critstrkrtng=2.3, hastertng=2.05, agi=1.54, armorpenrtng=.41),
    'combat': dict(hitrtng=2.31, exprtng=2.55, agi=2.21, hastertng=2.15, critstrkrtng=1.76, str=1.1, armorpenrtng=.29),
    'bm': dict(agi=2.26, hitrtng=2.1, critstrkrtng=1.92),
    'marks': dict(agi=2.26, hitrtng=2.1, critstrkrtng=1.92),
    'surv': dict(agi=3, hitrtng=2.1, critstrkrtng=1.92),
    'feral': dict(agi=3.14, hitrtng=3.01, exprtng=3.01, str=2.266, critstrkrtng=2, hastertng=1.21, armorpenrtng=.41),
    'enhance': dict(hitrtng=3.1, spellhitrtng=3.1, exprtng=2.6, critstrkrtng=1.7, agi=1.7, hastertng=1.3, str=1.1, armorpenrtng=.8),
    'fire': dict(splpwr=1, spellhitrtng=1.49, spellcritstrkrtng=.65, int=.2),
    'arcane': dict(splpwr=1, int=.9, spi=.65),
    'shadow': dict(splpwr=1, spellhitrtng=1.334, spellhastertng=1),
    'elemental': dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1.15, spellcritstrkrtng=.95, int=.3),
}


def scoring(snapshot, name, wid, talents):
    inherited = {r['field']: r['val'] for r in snapshot['tables']['weight_data'] if r['id'] == wid}
    normalizer = inherited.get('splpwr', 0) if name in CASTERS else inherited.get('atkpwr', 0) if name in PHYSICAL else 100
    normalizer = normalizer or 100
    weights = {('rngdps' if k == 'rgddps' else k): v / normalizer for k, v in inherited.items()}
    supplied = USER_EP.get(name, USER_EP['combat'] if name in ('assassination', 'subtlety') else {})
    weights.update(supplied)
    curves = curves_for(name, talents)
    # Preserve established, directly additive soft curves. The alternate fields
    # describe the separately retained bear OR safety rule. cap=0 avoidance
    # gates need actual character avoidance and must not be applied unconditionally.
    for row in snapshot['tables']['weight_caps']:
        field = row['field']
        if row['id'] != wid or field in curves or field not in weights or row['cap'] <= 0:
            continue
        after = row['capped'] / normalizer
        if after < weights[field]:
            curves[field] = (row['cap'], after)
    # Original scales, not an invented universal tank/healer AP model.
    provenance = {k: 'user_reference' if k in supplied else 'original_weight_scale' for k in weights}
    # Missing weapon damage must not silently be worth zero. The core adds
    # AP/14 to auto-attack DPS. This is a disclosed white-damage approximation,
    # without talent AP multipliers, Windfury, specials, or pet simulation.
    # mledps already aggregates main hand + 0.5 * off hand; AP affects both.
    weapon_baseline = {'enhance': ('mledps', 14 / 1.5),
                       'bm': ('rngdps', 14), 'marks': ('rngdps', 14), 'surv': ('rngdps', 14)}
    if name in weapon_baseline:
        field, coefficient = weapon_baseline[name]
        if field not in weights:
            weights[field] = coefficient
            provenance[field] = 'core_AP14_white_damage_approximation_not_user_EP'
    return weights, curves, provenance


def hard_floors(name, talents, phase=3):
    """Actual talent-adjusted hit floors; tank exceptions keep their old targets."""
    curves = curves_for(name, talents)
    floors = {}
    if name in PHYSICAL:
        floors['hitrtng'] = curves['hitrtng'][0]
    if name in CASTERS or name == 'enhance':
        floors['spellhitrtng'] = curves['spellhitrtng'][0]
    if name in ('protwar', 'bear') and phase >= 2:
        floors['hitrtng'] = 95
    if name in ('protwar', 'protpal'):
        floors['defrtng'] = 332
    if name == 'bear':
        floors['sta'] = 418
    return floors
