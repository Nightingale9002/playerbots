"""Reviewable TBC fixed-gear policy; scores are directional EP, not measured BiS.

The optimizer uses item/passive equipment stats, no gems/enchants/raid buffs.
Hit curves are derived from the selected local talent template, documented in
each output. Survival/throughput models have separate units; tank/healer scores
must never be compared with damage EP.
"""

from copy import deepcopy
from fractions import Fraction
import math

CAPS = (115, 128, 141, 154)
SPECS = (
    (1, 0, "arms", 1, "damage", "pve arms"),
    (1, 1, "fury", 2, "damage", "pve fury"),
    (1, 2, "protwar", 3, "tank", "pve prot"),
    (2, 0, "hpal", 4, "healer", "pve holy"),
    (2, 1, "protpal", 5, "tank", "pve prot"),
    (2, 2, "ret", 6, "damage", "pve dps ret"),
    (3, 0, "bm", 7, "damage", "pve dps bm"),
    (3, 1, "marks", 8, "damage", "pve dps mm"),
    (3, 2, "surv", 9, "damage", "pve survival"),
    (4, 0, "assassination", 10, "damage", "pve assassination"),
    (4, 1, "combat", 11, "damage", "pve dps combat"),
    (4, 2, "subtlety", 12, "damage", "pvp dps sub (hemorrhage preparation expose armor)"),
    (5, 0, "discipline", 13, "healer", "pve heal disc"),
    (5, 1, "holy", 14, "healer", "pve heal holy"),
    (5, 2, "shadow", 15, "damage", "pve dps shadow"),
    (7, 0, "elemental", 20, "damage", "pve dps elem"),
    (7, 1, "enhance", 21, "damage", "pve dps enh"),
    (7, 2, "rsham", 22, "healer", "pve resto"),
    (8, 0, "arcane", 23, "damage", "pve dps arcane"),
    (8, 1, "fire", 24, "damage", "pve dps fire"),
    (8, 2, "frost", 25, "damage", "pve dps frost"),
    (9, 0, "affliction", 26, "damage", "pve dps affli"),
    (9, 1, "demonology", 27, "damage", "pvp dps demo"),
    (9, 2, "destro", 28, "damage", "pve dps destro"),
    (11, 0, "balance", 29, "damage", "pve dps balance"),
    (11, 1, "feral", 32, "damage", "pve dps feral cat"),
    (11, 2, "rdruid", 31, "healer", "pve resto"),
    (11, 3, "bear", 30, "tank", "pve dps feral tank"),
)
SCHOOLS = {"protpal": 2, "ret": 2, "shadow": 32, "elemental": 8, "enhance": 8,
           "arcane": 64, "fire": 4, "frost": 16, "affliction": 32,
           "demonology": 32, "destro": 32, "balance": 64}
RELICS = {"hpal": 23201, "protpal": 29388, "ret": 27484,
          "elemental": 28248, "enhance": 27815, "rsham": 28523,
          "balance": 27518, "feral": 29390, "bear": 23198, "rdruid": 27886}
MAX_ARMOR = {1: 4, 2: 4, 3: 3, 4: 2, 5: 1, 7: 3, 8: 1, 9: 1, 11: 2}
CLASS_WEAPONS = {1: {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 13, 15, 16, 18},
                 2: {0, 1, 4, 5, 6, 7, 8}, 3: {0, 1, 2, 3, 6, 7, 8, 10, 13, 15, 18},
                 4: {2, 3, 4, 7, 13, 15, 16, 18}, 5: {4, 10, 15, 19},
                 7: {0, 1, 4, 5, 10, 13, 15}, 8: {7, 10, 15, 19},
                 9: {7, 10, 15, 19}, 11: {4, 5, 10, 15}}
RACES = {1: 0x6FF, 2: (1 | 4 | 1024 | 512), 3: (2 | 4 | 8 | 32 | 128 | 512 | 1024),
         4: (1 | 2 | 4 | 8 | 16 | 64 | 128 | 512), 5: (1 | 4 | 8 | 16 | 512 | 1024),
         7: (2 | 32 | 128 | 1024), 8: (1 | 16 | 64 | 128 | 512),
         9: (1 | 2 | 16 | 64 | 512), 11: (8 | 32)}


def weapon_policy(name, cls):
    if name in ("arms", "ret", "feral", "bear"):
        return "twohand"
    if name in ("fury", "assassination", "combat", "subtlety", "enhance"):
        return "dual"
    if name in ("protwar", "protpal", "hpal"):
        return "shield"
    if cls == 3:
        return "hunter"
    if cls == 7:
        return "staff_or_shield"
    return "staff_or_holdable"


def prescribed(name, phase):
    pins = {17: RELICS[name]} if name in RELICS else {}
    required, forbidden = {}, set()
    if name == "feral":
        pins[0] = 8345
    if name == "bear":
        # Explicit server requirements override numeric optimization.
        if phase <= 1:
            pins[15] = 29171
        if phase == 0:
            pins.update({10: 29276, 11: 34706, 12: 34473, 13: 32658})
        if phase == 1:
            pins.update({0: 29098, 2: 29100, 9: 29097, 6: 29099, 4: 33579})
            required[640] = 4
    if name == "arcane" and phase >= 2:
        pins.update({0: 30206, 2: 30210})
        required[649] = 4 if phase == 2 else 2
        forbidden.add(671)
    if name == "balance" and phase >= 2:
        required[643] = 4
        if phase == 3:
            required[677] = 4
    if name in ("assassination", "combat", "subtlety") and phase >= 1:
        required[621 if phase == 1 else 622] = 2 if phase == 1 else 4
    if name == "bm":
        required[650 if phase <= 1 else 652 if phase == 2 else 669] = 4 if phase != 2 else 2
        forbidden.add(651)
    if name == "destro":
        if phase in (1, 2):
            required[645] = 2  # No measured corruption coverage: no conditional 4T5 claim.
        if phase == 3:
            required[670] = 4
    if name == "elemental":
        forbidden.add(635)
        if phase == 3:
            required[684] = 4
    if name == "holy" and phase >= 2:
        required[665] = 4
    if name == "protpal" and phase == 3:
        required[679] = 4
    if name in ("ret", "rdruid", "shadow"):
        forbidden.update({"ret": {680}, "rdruid": {678}, "shadow": {674}}[name])
    return pins, required, forbidden


# AP=1 for physical damage; spellpower=1 for caster damage; independent units
# for healers/tanks. Weapon DPS is an explicit approximation, not a proc sim.
PHYSICAL = {
    "arms": dict(str=2.2, agi=1.54, atkpwr=1, critstrkrtng=2.3, hastertng=1.7,
                 hitrtng=3.1, exprtng=3.72, armorpenrtng=.41, mledps=10, sta=.1),
    "fury": dict(str=2.2, agi=1.54, atkpwr=1, critstrkrtng=2.3, hastertng=2.05,
                 hitrtng=3.1, exprtng=3.72, armorpenrtng=.41, mledps=9, sta=.1),
    "assassination": dict(str=1.1, agi=2.21, atkpwr=1, hitrtng=2.31, exprtng=2.55,
                          hastertng=2.15, critstrkrtng=1.76, armorpenrtng=.29, mledps=12, sta=.1),
    "combat": dict(str=1.1, agi=2.21, atkpwr=1, hitrtng=2.31, exprtng=2.55,
                   hastertng=2.15, critstrkrtng=1.76, armorpenrtng=.29, mledps=12, sta=.1),
    "subtlety": dict(str=1.1, agi=2.21, atkpwr=1, hitrtng=2.31, exprtng=2.55,
                    hastertng=2.15, critstrkrtng=1.76, armorpenrtng=.29, mledps=12, sta=.1),
    "bm": dict(str=.1, agi=2.26, atkpwr=1, hitrtng=2.1, critstrkrtng=1.92,
               hastertng=1.5, armorpenrtng=.3, rngdps=12, int=.2, sta=.1),
    "marks": dict(str=.1, agi=2.26, atkpwr=1, hitrtng=2.1, critstrkrtng=1.92,
                  hastertng=1.5, armorpenrtng=.3, rngdps=12, int=.2, sta=.1),
    "surv": dict(str=.1, agi=3, atkpwr=1, hitrtng=2.1, critstrkrtng=1.92,
                 hastertng=1.5, armorpenrtng=.3, rngdps=12, int=.2, sta=.1),
    "feral": dict(str=2.266, agi=3.14, atkpwr=1, feratkpwr=1, hitrtng=3.01, exprtng=3.01,
                  critstrkrtng=2, hastertng=1.21, armorpenrtng=.41, sta=.1),
    "enhance": dict(str=1.1, agi=1.7, atkpwr=1, hitrtng=3.1, spellhitrtng=3.1,
                    exprtng=2.6, critstrkrtng=1.7, hastertng=1.3, armorpenrtng=.8,
                    mledps=10, splpwr=.35, sta=.1),
    "ret": dict(str=2.2, agi=1.1, atkpwr=1, hitrtng=3, exprtng=2.6,
                critstrkrtng=1.6, hastertng=1.2, armorpenrtng=.3, mledps=12, splpwr=.2, sta=.1),
}
CASTERS = {
    "fire": dict(splpwr=1, spellhitrtng=1.49, spellcritstrkrtng=.65, spellhastertng=1,
                 int=.2, spi=.1, manargn=1, sta=.1),
    "frost": dict(splpwr=1, spellhitrtng=1.3, spellcritstrkrtng=.65, spellhastertng=1,
                  int=.2, spi=.1, manargn=1, sta=.1),
    "arcane": dict(splpwr=1, spellhitrtng=1.4, spellcritstrkrtng=.55, spellhastertng=.9,
                   int=.9, spi=.65, manargn=2, sta=.1),
    "shadow": dict(splpwr=1, spellhitrtng=1.334, spellhastertng=1,
                   spellcritstrkrtng=.15, int=.2, spi=.25, manargn=1, sta=.1),
    "elemental": dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1.15,
                      spellcritstrkrtng=.95, int=.3, manargn=1, sta=.1),
    "balance": dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1,
                    spellcritstrkrtng=.8, int=.5, spi=.2, manargn=1, sta=.1),
    "affliction": dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1,
                       spellcritstrkrtng=.3, int=.25, spi=.15, manargn=.5, sta=.1),
    "demonology": dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1,
                       spellcritstrkrtng=.6, int=.25, spi=.15, manargn=.5, sta=.1),
    "destro": dict(splpwr=1, spellhitrtng=1.3, spellhastertng=1,
                   spellcritstrkrtng=.8, int=.25, spi=.15, manargn=.5, sta=.1),
}
HEALERS = {
    "hpal": dict(splheal=1, int=.7, manargn=2, spellcritstrkrtng=.5,
                 spellhastertng=.4, spi=.05, sta=.15),
    "discipline": dict(splheal=1, spi=.7, int=.6, manargn=2,
                       spellcritstrkrtng=.25, spellhastertng=.5, sta=.15),
    "holy": dict(splheal=1, spi=.8, int=.5, manargn=2,
                 spellcritstrkrtng=.2, spellhastertng=.5, sta=.15),
    "rsham": dict(splheal=1, manargn=2.5, int=.6, spellcritstrkrtng=.4,
                  spellhastertng=.6, spi=.05, sta=.15),
    "rdruid": dict(splheal=1, spi=.8, int=.5, manargn=2,
                   spellhastertng=.4, sta=.15),
}
TANKS = {
    "protwar": dict(sta=3, armor=.13, agi=1.3, dodgertng=1.6, parryrtng=1.2,
                    blockrtng=1, block=.25, str=.5, atkpwr=.25, hitrtng=.8,
                    exprtng=.8, mledps=1.5),
    "protpal": dict(sta=3, armor=.13, agi=1, dodgertng=1.5, parryrtng=1.1,
                    blockrtng=1.2, block=.25, splpwr=1, int=.2, manargn=.5,
                    spellhitrtng=.5, hitrtng=.3, exprtng=.3),
    "bear": dict(sta=3.5, armor=.15, agi=2.5, dodgertng=1.5, str=.5,
                 atkpwr=.25, feratkpwr=.25, hitrtng=.7, exprtng=.7),
}


def weights_for(name, phase):
    weights = deepcopy({**PHYSICAL, **CASTERS, **HEALERS, **TANKS}[name])
    if name == "arms":
        weights["armorpenrtng"] *= 1 + .2 * phase
    if name in TANKS and phase <= 1:
        weights["sta"] *= 1.4 if phase == 0 else 1.2
        weights["armor"] *= 1.4 if phase == 0 else 1.2
        for stat in ("hitrtng", "spellhitrtng", "exprtng"):
            if stat in weights:
                weights[stat] *= .65 if phase == 0 else .8
    return weights


def curves_for(name, talents):
    """70 vs 73: 9% special-melee miss / 16% useful spell hit / 6.5% dodge.

    Gear hit is a marginal-value breakpoint, not a requirement to sacrifice
    survival or all other EP. No Draenei, raid debuff, food, gems or enchants.
    """
    melee_bonus = talents.get("melee_hit_pct", 0)
    spell_bonus = talents.get("spell_hit_pct", 0)
    expertise = talents.get("expertise_points", 0)
    curves = {}
    if name in PHYSICAL or name == "protwar" or name == "bear":
        curves["hitrtng"] = (max(0, math.ceil((9 - melee_bonus) * 15.7692)),
                             .86 if name == "fury" else .5 if name in ("combat", "assassination", "subtlety", "enhance") else 0)
        if name not in ("bm", "marks", "surv"):
            dodge_points = talents.get('enemy_dodge_reduction_pct', 0) * 4
            curves["exprtng"] = (max(0, math.ceil((26 - expertise - dodge_points) * 3.9423)), 0)
    if name in CASTERS or name in ("protpal", "enhance"):
        # Exact ratio avoids rounded 12.6154 turning a 13% budget of 164 into 165.
        curves["spellhitrtng"] = (max(0, math.ceil(Fraction(164, 13) * (16 - spell_bonus))), 0)
    if name == "shadow":
        curves["spellhastertng"] = (320, .8)
    return curves
