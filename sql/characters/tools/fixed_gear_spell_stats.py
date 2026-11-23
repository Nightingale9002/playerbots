"""Spell-school handling for the offline fixed-gear optimizer.

Input fields come from spell_template, including EffectMiscValue1..3.
Keep generic spell damage separate from school bonuses until scoring a spec.
"""

from collections import Counter

MAGIC_SCHOOLS = 126
SCHOOL_STATS = {
    2: "holsplpwr", 4: "firsplpwr", 8: "natsplpwr",
    16: "frosplpwr", 32: "shasplpwr", 64: "arcsplpwr",
}

# Main damage spells in DpsFsm: Starfire, Lightning Bolt/Earth Shock,
# Shadow Bolt/DoTs, and the three mage specializations. Filler spells do
# not make an unrelated school's damage equivalent to general spellpower.
MAIN_DAMAGE_SCHOOL = {
    "hpal": 2, "protpal": 2, "ret": 2,
    "discipline": 2, "holy": 2, "shadow": 32,
    "elemental": 8, "enhance": 8, "rsham": 8,
    "arcane": 64, "fire": 4, "frost": 16,
    "affliction": 32, "demonology": 32, "destro": 32,
    "balance": 64, "rdruid": 8,
}


def damage_bonus_stats(spell, effect):
    """Return a damage aura's actual schools; missing masks are an error."""
    if spell[f"EffectApplyAuraName{effect}"] != 13:
        return Counter()
    mask = int(spell[f"EffectMiscValue{effect}"])
    amount = spell[f"EffectBasePoints{effect}"] + 1
    if mask & MAGIC_SCHOOLS == MAGIC_SCHOOLS:
        return Counter(splpwr=amount)
    return Counter({stat: amount for bit, stat in SCHOOL_STATS.items() if mask & bit})


def effective_spellpower(stats, school):
    """One school's total, with general damage counted exactly once."""
    return stats.get("splpwr", 0) + stats.get(SCHOOL_STATS[school], 0)


def has_damage_bonus(stats):
    return any(stats.get(stat, 0) > 0 for stat in ("splpwr", *SCHOOL_STATS.values()))
