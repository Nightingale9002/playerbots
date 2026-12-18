"""Offline MILP generator for 28 specializations x 4 TBC fixed-gear stages.

Only snapshot files are read; this tool has no database/network writes. A solve
must satisfy all hard rules. Infeasible/timed-out solves do not emit publishable
SQL. Full JSON, source proofs and input hashes accompany every generation.
"""

import argparse
from collections import Counter, defaultdict
import gzip
import hashlib
import json
import math
from pathlib import Path
import re
import time

import numpy as np
from scipy.optimize import Bounds, LinearConstraint, milp
from scipy.sparse import coo_matrix

from fixed_gear_rules import (CAPS, SPECS, SCHOOLS, RELICS, MAX_ARMOR, CLASS_WEAPONS,
                              RACES, prescribed, weapon_policy, weights_for, curves_for)
from fixed_gear_sources import audit_sources, ring_families, source_inputs
from fixed_gear_spell_stats import damage_bonus_stats, effective_spellpower, has_damage_bonus

SLOT_INV = {0: (1,), 1: (2,), 2: (3,), 4: (5, 20), 5: (6,), 6: (7,), 7: (8,),
            8: (9,), 9: (10,), 10: (11,), 11: (11,), 12: (12,), 13: (12,),
            14: (16,), 15: (13, 17, 21), 16: (13, 14, 22, 23), 17: (15, 25, 26, 28)}
ARMOR_SLOTS = {0, 2, 4, 5, 6, 7, 8, 9}
HUNTER_SPECS = {"bm", "marks", "surv"}
DIRECT = {3: "agi", 4: "str", 5: "int", 6: "spi", 7: "sta", 12: "defrtng", 13: "dodgertng",
          14: "parryrtng", 15: "blockrtng", 16: "hitrtng", 17: "hitrtng", 18: "spellhitrtng",
          19: "critstrkrtng", 20: "critstrkrtng", 21: "spellcritstrkrtng", 28: "hastertng",
          29: "hastertng", 30: "spellhastertng", 31: "hitrtng", 32: "critstrkrtng", 35: "resirtng",
          36: "hastertng", 37: "exprtng", 38: "atkpwr", 39: "rngatkpwr", 40: "feratkpwr",
          41: "splheal", 42: "splpwr", 43: "manargn", 44: "armorpenrtng", 45: "splpwr", 48: "block"}
RATING_BITS = {1: "defrtng", 2: "dodgertng", 3: "parryrtng", 4: "blockrtng",
               5: "hitrtng", 6: "hitrtng", 7: "spellhitrtng", 8: "critstrkrtng",
               9: "critstrkrtng", 10: "spellcritstrkrtng", 17: "hastertng",
               18: "hastertng", 19: "spellhastertng", 23: "exprtng"}
BAD_IDS = {33995, 33997, 34551, 24526, 24529, 24537, 24528, 32954, 32417}
TEST_NAME = re.compile(r"\btest(?:ing)?\b|\bqa\b|indalamar|deprecated|\bgm\b|\bqf\b|^monster\s*-|tom'?s|<unused>|\bunused\b|placeholder|\bdnd\b|\bdummy\b|\bdebug\b|^\d+\s+(?:epic|rare)", re.I)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def load_snapshot(path):
    data = Path(path).read_bytes()
    return json.loads(gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data)


def sql_quote(value):
    return "'" + str(value).replace("\\", "\\\\").replace("'", "''").replace("\x00", "") + "'"


def talent_profile(snapshot, cls, premade, name):
    """Decode the same row/column ordering used by TalentSpec::ReadTalents()."""
    config = snapshot["talent_config"]
    names = {(int(c), int(n)): value.strip() for c, n, value in re.findall(
        r"^AiPlayerbot\.PremadeSpecName\.(\d+)\.(\d+)\s*=\s*([^\r\n]+)", config, re.M)}
    links = {(int(c), int(n)): value for c, n, value in re.findall(
        r"^AiPlayerbot\.PremadeSpecLink\.(\d+)\.(\d+)\.70\s*=\s*([\d-]+)", config, re.M)}
    candidates = [key for key, value in names.items() if key[0] == cls and value == premade]
    key = min(candidates) if candidates else None
    link = links.get(key, "")
    result = dict(premade=premade, path=key[1] if key else None, link=link,
                  melee_hit_pct=0, spell_hit_pct=0, expertise_points=0,
                  crit_reduction_pct=0, enemy_dodge_reduction_pct=0, spells=[])
    if not link:
        result["warning"] = "No matching level-70 template: conservative zero talent hit/expertise credit"
        return result
    tabs = {row[0]: row for row in snapshot["dbc"]["TalentTab"]["rows"]}
    spells = {row["Id"]: row for row in snapshot["tables"]["spells"]}
    for page, ranks in enumerate(link.split("-")):
        rows = sorted((r for r in snapshot["dbc"]["Talent"]["rows"] if r[1] in tabs and
                       tabs[r[1]][20] & (1 << (cls - 1)) and tabs[r[1]][21] == page),
                      key=lambda r: (r[2], r[3]))
        if len(ranks) > len(rows):
            raise ValueError(f"Template longer than talent tree: {cls}/{premade}")
        for row, rank in zip(rows, ranks):
            if rank == "0":
                continue
            sid = row[3 + int(rank)]
            spell = spells.get(sid)
            if not spell:
                raise ValueError(f"Missing talent spell {sid}")
            spell_name = spell["SpellName"]
            result["spells"].append(dict(id=sid, name=spell_name, rank=int(rank)))
            if spell_name in ("Precision", "Nature's Guidance", "Surefooted"):
                for effect in (1, 2, 3):
                    aura, amount = spell[f"EffectApplyAuraName{effect}"], spell[f"EffectBasePoints{effect}"] + 1
                    if aura == 54:
                        result["melee_hit_pct"] += amount
                    elif aura == 55:
                        result["spell_hit_pct"] += amount
            if (name == "arcane" and spell_name == "Arcane Focus" or
                name in ("fire", "frost") and spell_name == "Elemental Precision" or
                name == "shadow" and spell_name == "Shadow Focus" or
                name == "balance" and spell_name == "Balance of Power" or
                name == "elemental" and spell_name == "Elemental Precision"):
                result["spell_hit_pct"] += max(spell[f"EffectBasePoints{i}"] + 1 for i in (1, 2, 3))
            if name == "elemental" and spell_name == "Totem of Wrath":
                result["spell_hit_pct"] += 3
                result["self_buff"] = "Own Totem of Wrath: +3% spell hit; no other party buffs"
            if spell_name in ("Weapon Expertise", "Combat Expertise", "Defiance"):
                result["expertise_points"] += sum(spell[f"EffectBasePoints{i}"] + 1 for i in (1, 2, 3)
                                                   if spell[f"EffectApplyAuraName{i}"] == 240)
            if spell_name == 'Weapon Mastery':
                result['enemy_dodge_reduction_pct'] += sum(-(spell[f'EffectBasePoints{i}'] + 1)
                    for i in (1, 2, 3) if spell[f'EffectApplyAuraName{i}'] == 248 and spell[f'EffectMiscValue{i}'] == 2)
            if name == "bear" and spell_name == "Survival of the Fittest":
                result["crit_reduction_pct"] += sum(-(spell[f"EffectBasePoints{i}"] + 1) for i in (1, 2, 3)
                                                      if spell[f"EffectApplyAuraName{i}"] == 187)
    return result


class GearData:
    def __init__(self, snapshot):
        self.snapshot = snapshot
        inputs = source_inputs(snapshot)
        self.items, self.sources, _, self.source_info = audit_sources(inputs)
        self.families, self.family_edges = ring_families(inputs, self.items)
        self.spells = {row["Id"]: row for row in snapshot["tables"]["spells"]}
        self.current = {(r["phase"], r["class"], r["tab"], r["slot"]): r["item_entry"]
                        for r in snapshot["tables"]["fixed_gear"]}
        self.sets = {}
        for row in snapshot["dbc"]["ItemSet"]["rows"]:
            self.sets[row[0]] = dict(items=set(row[18:35]) - {0}, bonuses=[(n, spell) for n, spell in
                                      zip(row[43:51], row[35:43]) if n and spell])
        self.stats_cache = {}

    def source_for(self, item, cls):
        """Normal obtainable source, shared loadout usable by all class races.

        Random bots bypass reputation requirements in the existing equip path.
        Profession-bound BoP crafting remains excluded by the core loader.
        """
        for source in self.sources.get(item["entry"], ()):
            if source["kind"] == "craft_or_create" and item["bonding"] == 1:
                continue
            if source["kind"] == "quest":
                required_cls, races = source["required_classes"], source["required_races"]
                if source["min_level"] > 70 or required_cls > 0 and not required_cls & (1 << (cls - 1)):
                    continue
                if races > 0 and races & RACES[cls] != RACES[cls]:
                    continue
            return source
        return None

    def plausible(self, item, cls, cap):
        if not item or item["entry"] in BAD_IDS or TEST_NAME.search(item["name"]):
            return False
        if item["ItemLevel"] > cap or item["RequiredLevel"] > 70 or item["Duration"] or item["Flags"] & 16:
            return False
        if any(item[f] for f in ("RequiredSkill", "RequiredSpell", "RequiredHonorRank", "RequiredCityRank")):
            return False
        if item["AllowableClass"] not in (0, -1) and not item["AllowableClass"] & (1 << (cls - 1)):
            return False
        races = item["AllowableRace"]
        if races > 0 and races & RACES[cls] != RACES[cls]:
            return False
        if item["RandomProperty"] or item["RandomSuffix"]:
            return False  # A fixed item must not reroll its stat suffix on recreation.
        return self.source_for(item, cls) is not None

    def legal(self, item, cls, name, slot, cap):
        if not self.plausible(item, cls, cap) or item["InventoryType"] not in SLOT_INV[slot]:
            return False
        inv, iclass, sub = item["InventoryType"], item["class"], item["subclass"]
        if name in SCHOOLS and self.item_stats(item, name, slot).get("__offschool_only"):
            return False
        if slot in ARMOR_SLOTS:
            return iclass == 4 and sub == MAX_ARMOR[cls]
        if slot in (1, 10, 11, 12, 13):
            return iclass == 4 and sub == 0
        if slot == 14:
            return iclass == 4 and sub == 1
        policy = weapon_policy(name, cls)
        if slot == 15:
            if iclass != 2 or sub not in CLASS_WEAPONS[cls] or sub in (2, 3, 16, 18, 19):
                return False
            if policy == "twohand" and inv != 17 or policy in ("dual", "shield") and inv == 17:
                return False
            if name == "assassination" and sub != 15:
                return False
            if name in ("feral", "bear") and inv != 17:
                return False
            if name == 'bear' and item['Armor'] <= 0:
                return False
            stats = self.item_stats(item, name, slot)
            if name == "protpal" and stats.get("splpwr", 0) <= 0:
                return False
            if name in SCHOOLS and name not in ("ret", "enhance") and stats.get("splpwr", 0) <= 0:
                return False
            if name in ("hpal", "discipline", "holy", "rsham", "rdruid") and stats.get("splheal", 0) <= 0:
                return False
            return True
        if slot == 16:
            if policy == "twohand":
                return False
            if policy in ("dual", "hunter"):
                return iclass == 2 and sub in CLASS_WEAPONS[cls] and sub in (0, 4, 7, 13, 15) and inv in (13, 22) and (name != "assassination" or sub == 15)
            if policy in ("shield", "staff_or_shield"):
                return iclass == 4 and sub == 6 and inv == 14
            return iclass == 4 and sub == 0 and inv == 23
        if slot == 17:
            if cls in (2, 7, 11):
                return iclass == 4 and inv == 28 and sub == {2: 7, 7: 9, 11: 8}[cls]
            if cls in (5, 8, 9):
                return iclass == 2 and sub == 19 and inv == 26
            return iclass == 2 and sub in CLASS_WEAPONS[cls] and sub in (2, 3, 16, 18)
        return False

    def spell_stats(self, sid, name, seen=None):
        spell = self.spells.get(sid)
        if not spell:
            raise ValueError(f"Missing effect spell {sid}")
        stats = Counter()
        # The same feral set has separate cat/bear bonuses; form-inactive auras
        # must not inflate the other form's equipment score or armor estimate.
        if sid in ({37299} if name == "bear" else {37298} if name == "feral" else set()):
            return stats
        for i in (1, 2, 3):
            if spell[f"Effect{i}"] != 6:
                continue
            aura, value, misc = (spell[f"EffectApplyAuraName{i}"], spell[f"EffectBasePoints{i}"] + 1,
                                  spell[f"EffectMiscValue{i}"])
            if aura == 13:
                gains = damage_bonus_stats(spell, i)
                school = SCHOOLS.get(name)
                stats["splpwr"] += effective_spellpower(gains, school) if school else gains.get("splpwr", 0)
            elif aura == 135:
                stats["splheal"] += value
            elif aura == 99 and name not in HUNTER_SPECS:
                # TBC encodes feral AP as an attack-power aura, like ordinary AP.
                if "Attack Power - Feral" not in spell["SpellName"] or name in ("feral", "bear"):
                    stats["atkpwr"] += value
            elif aura == 124:
                # Paired AP auras grant melee and ranged AP separately.
                stats["rngatkpwr"] += value
            elif aura == 85:
                stats["manargn"] += value
            elif aura == 22 and misc & 1:
                stats["armor_flat"] += value
            elif aura == 29:
                for stat_index, field in enumerate(("str", "agi", "sta", "int", "spi")):
                    if misc in (-1, stat_index):
                        stats[field] += value
            elif aura == 189:
                for field in {field for bit, field in RATING_BITS.items() if misc & (1 << bit)}:
                    stats[field] += value
            elif aura == 158:
                stats["block"] += value
            elif aura == 123 and misc == 1:
                # Physical resistance reduction is armor penetration in this core.
                stats["armorpenrtng"] += -value
        return stats

    def item_stats(self, item, name, slot):
        key = item["entry"], name, slot
        if key in self.stats_cache:
            return self.stats_cache[key]
        stats = Counter(armor=item["Armor"], block=item["block"])
        for i in range(1, 11):
            field = DIRECT.get(item[f"stat_type{i}"])
            if field:
                stats[field] += item[f"stat_value{i}"]
        for i in range(1, 6):
            sid = item[f"spellid_{i}"]
            if sid and item[f"spelltrigger_{i}"] == 1:
                stats.update(self.spell_stats(sid, name))
        school = SCHOOLS.get(name)
        if school:
            actual, applicable = Counter(), 0
            for i in range(1, 6):
                sid = item[f"spellid_{i}"]
                if sid and item[f"spelltrigger_{i}"] == 1:
                    spell = self.spells.get(sid)
                    if not spell:
                        raise ValueError(f"Missing passive spell {sid}")
                    for effect in (1, 2, 3):
                        gains = damage_bonus_stats(spell, effect)
                        actual.update(gains)
                        applicable += effective_spellpower(gains, school)
            if has_damage_bonus(actual) and applicable <= 0 and not stats.get("splpwr", 0):
                stats["__offschool_only"] = 1
        if name in HUNTER_SPECS:
            stats["atkpwr"] += stats.pop("rngatkpwr", 0)
        else:
            stats.pop("rngatkpwr", None)
        if name in ("feral", "bear"):
            # Direct feral AP stats share the attack-power weight in these forms.
            stats["atkpwr"] += stats.pop("feratkpwr", 0)
        if item["class"] == 2 and item["delay"]:
            dps = sum(item[f"dmg_{kind}{i}"] for i in (1, 2) for kind in ("min", "max")) / 2 / (item["delay"] / 1000)
            if slot == 17 and name in HUNTER_SPECS:
                stats["rngdps"] += dps
            elif slot in (15, 16) and name not in HUNTER_SPECS and name not in ("feral", "bear"):
                stats["mledps"] += dps * (.5 if slot == 16 else 1)
        self.stats_cache[key] = stats
        return stats


class Model:
    def __init__(self):
        self.lower, self.upper, self.integer, self.objective = [], [], [], []
        self.rows, self.lows, self.highs = [], [], []

    def variable(self, score=0, upper=1, integer=1):
        index = len(self.upper)
        self.lower.append(0); self.upper.append(upper); self.integer.append(integer); self.objective.append(score)
        return index

    def add(self, values, low=-np.inf, high=np.inf):
        self.rows.append({i: value for i, value in values.items() if value})
        self.lows.append(low); self.highs.append(high)

    def solve(self, seconds, gap=.0001):
        rows, cols, values = [], [], []
        for r, coefficients in enumerate(self.rows):
            for c, value in coefficients.items():
                rows.append(r); cols.append(c); values.append(value)
        matrix = coo_matrix((values, (rows, cols)), shape=(len(self.rows), len(self.upper))).tocsc()
        return milp(-np.array(self.objective), integrality=self.integer,
                    bounds=Bounds(self.lower, self.upper),
                    constraints=LinearConstraint(matrix, self.lows, self.highs),
                    options={"time_limit": seconds, "mip_rel_gap": gap, "presolve": True})


def lock_optimum(model, objective, seconds, label, integral=False):
    """Solve one lexicographic objective and constrain every later solve to it."""
    model.objective = [objective.get(i, 0) for i in range(len(model.upper))]
    result = model.solve(seconds, gap=0)
    if result.status != 0 or result.x is None:
        raise RuntimeError(f"{label}: optimum not proved: status={result.status}: {result.message}")
    value = sum(coef * result.x[i] for i, coef in objective.items())
    if integral:
        value = int(round(value))
        model.add(objective, value, value)
    else:
        model.add(objective, value - 1e-6, value + 1e-6)
    return result, value


def gs_window(model, objective, seconds, label, loss_pct=0):
    """Prove maximum GS, then permit an explicitly bounded EP tradeoff."""
    if not 0 <= loss_pct <= 100:
        raise ValueError('GS loss percentage must be between 0 and 100')
    model.objective = [objective.get(i, 0) for i in range(len(model.upper))]
    result = model.solve(seconds, gap=0)
    if result.status != 0 or result.x is None:
        raise RuntimeError(f'{label}: maximum GS not proved: {result.message}')
    maximum = int(round(sum(coef * result.x[i] for i, coef in objective.items())))
    from decimal import Decimal, ROUND_CEILING
    minimum = int((Decimal(maximum) * (100 - Decimal(str(loss_pct))) / 100).to_integral_value(rounding=ROUND_CEILING))
    model.add(objective, minimum, maximum)
    return maximum, minimum


def solve_loadout(data, spec, phase, seconds=45, gs_first=False, gs_loss_pct=0):
    cls, tab, name, wid, role, premade = spec
    cap = CAPS[phase]
    pins, required_sets, forbidden_sets = prescribed(name, phase)
    talents = talent_profile(data.snapshot, cls, premade, name)
    weights, curves = weights_for(name, phase), curves_for(name, talents)
    weight_provenance = {}
    if gs_first:
        from fixed_gear_gs_policy import requirements, scoring, hard_floors, gear_score, weapon_suits_role
        pins, required_sets, forbidden_sets = requirements(name, phase)
        weights, curves, weight_provenance = scoring(data.snapshot, name, wid, talents)
    weights["armor_flat"] = weights.get("armor", 0) / (5.5 if name == "bear" else 1)
    # Feral AP is normalized to atkpwr by item_stats().
    weights.pop("feratkpwr", None)
    model = Model()
    options, byslot, byset, byentry, byfamily = {}, defaultdict(list), defaultdict(list), defaultdict(list), defaultdict(list)
    stats_by_var, gs_objective = {}, {}
    for slot in range(19):
        if slot in (3, 18):
            candidates = [0]
        elif slot == 16:
            candidates = [0] + [e for e, item in data.items.items() if data.legal(item, cls, name, slot, cap)]
        else:
            candidates = [e for e, item in data.items.items() if data.legal(item, cls, name, slot, cap)]
        if slot in pins:
            candidates = [e for e in candidates if e == pins[slot]]
        if gs_first:
            candidates = [e for e in candidates if not e or 2 <= data.items[e]['Quality'] <= 4]
            candidates = [e for e in candidates if not e or weapon_suits_role(
                data.items[e], data.item_stats(data.items[e], name, slot), name, slot)]
        if not candidates:
            raise ValueError(f"{phase}/{name} slot {slot}: no legal source-backed candidate, pin={pins.get(slot)}")
        # No arbitrary top-N pruning: hard set/unique/threshold combinations stay available.
        for entry in sorted(candidates):
            item = data.items.get(entry)
            stats = data.item_stats(item, name, slot) if item else Counter()
            score = sum(value * weights.get(field, 0) for field, value in stats.items() if field not in curves)
            for field, (_, after) in curves.items():
                score += stats.get(field, 0) * after
            # Stable tie-break only; never offsets an EP difference of practical size.
            if not gs_first:
                score += (1e-8 / (entry + 1)) if entry else 0
            i = model.variable(score=score)
            options[i] = (slot, entry); stats_by_var[i] = stats; byslot[slot].append(i)
            if gs_first:
                gs_objective[i] = gear_score(item, cls, slot)
            if item:
                byentry[entry].append(i)
                if item["ItemSet"]:
                    byset[item["ItemSet"]].append(i)
                if slot in (10, 11) and data.families.get(entry):
                    byfamily[data.families[entry]].append(i)
    for indices in byslot.values():
        model.add(dict.fromkeys(indices, 1), 1, 1)
    twohand = [i for i in byslot[15] if data.items[options[i][1]]["InventoryType"] == 17]
    empty = next(i for i in byslot[16] if options[i][1] == 0)
    model.add({**dict.fromkeys(twohand, 1), empty: -1}, 0, 0)
    for entry, indices in byentry.items():
        if len(indices) > 1 and (data.items[entry]["Flags"] & 0x80000 or data.items[entry]["MaxCount"] or
                                any(options[i][0] in (10, 11, 12, 13) for i in indices)):
            model.add(dict.fromkeys(indices, 1), 0, 1)
    for indices in byfamily.values():
        model.add(dict.fromkeys(indices, 1), 0, 1)
    set_vars = {}
    for sid, indices in byset.items():
        if sid not in data.sets:
            raise ValueError(f"ItemSet {sid} is missing from DBC")
        bonuses = data.sets[sid]["bonuses"]
        counts = sorted({n for n, _ in bonuses} & {2, 4})
        count_vars = {}
        for count in counts:
            gains = Counter()
            for threshold, spell in bonuses:
                if threshold <= count:
                    gains.update(data.spell_stats(spell, name))
            score = sum(v * weights.get(k, 0) for k, v in gains.items() if k not in curves)
            count_vars[count] = model.variable(score=score)
            stats_by_var[count_vars[count]] = gains
        model.add({**dict.fromkeys(indices, 1), **{i: -n for n, i in count_vars.items()}}, 0, 0)
        model.add(dict.fromkeys(count_vars.values(), 1), 0, 1)
        if sid in forbidden_sets or name in ("arms", "fury") and sid == 672:
            if sid == 672 and name in ("arms", "fury"):
                if 4 in count_vars:
                    model.add({count_vars[4]: 1}, 0, 0)
            else:
                model.add(dict.fromkeys(count_vars.values(), 1), 0, 0)
        if sid in required_sets:
            count = required_sets[sid]
            if count not in count_vars:
                raise ValueError(f"{phase}/{name}: ItemSet {sid} has no requested {count}-piece threshold")
            if gs_first:
                model.add({i: 1 for n, i in count_vars.items() if n >= count}, 1, 1)
            else:
                model.add({count_vars[count]: 1}, 1, 1)
        set_vars[sid] = count_vars
    if set(required_sets) - set(byset):
        raise ValueError(f"{phase}/{name}: required sets have no candidates: {set(required_sets)-set(byset)}")
    for field, (cap_value, after) in curves.items():
        if field not in weights:
            continue
        b = model.variable(score=weights[field] - after, upper=cap_value, integer=0)
        model.add({**{i: -stats.get(field, 0) for i, stats in stats_by_var.items() if stats.get(field, 0)}, b: 1}, high=0)
    floors = hard_floors(name, talents, phase) if gs_first else {}
    armor_floor = None
    if gs_first:
        for field, floor in floors.items():
            model.add({i: stats.get(field, 0) for i, stats in stats_by_var.items()}, floor, np.inf)
        if name == 'bear':
            # Keep the recovered OR rule, not the rejected combined-only model.
            defense = {i: stats.get('defrtng', 0) for i, stats in stats_by_var.items()}
            resilience = {i: stats.get('resirtng', 0) for i, stats in stats_by_var.items()}
            branch = model.variable()
            model.add({**defense, branch: -156}, 0, np.inf)
            model.add({**resilience, branch: 102}, 102, np.inf)
            need = 5.6 - talents.get('crit_reduction_pct', 0)
            model.add({i: stats.get('defrtng', 0) / 59.25 + stats.get('resirtng', 0) / 39.42
                       for i, stats in stats_by_var.items()}, need, np.inf)
            armor = {i: 5.5 * stats.get('armor', 0) + stats.get('armor_flat', 0) + 2.96 * stats.get('agi', 0)
                     for i, stats in stats_by_var.items()}
            armor_floor = 27500 - 2.96 * 75
            if phase == 0:
                # Original rule proves the attainable starter armor first.
                saved_ep = list(model.objective)
                model.objective = [armor.get(i, 0) for i in range(len(model.upper))]
                attainable = model.solve(seconds, gap=0)
                if attainable.status != 0 or attainable.x is None:
                    raise RuntimeError(f'{phase}/{name}: cannot prove starter armor: {attainable.message}')
                armor_floor = min(armor_floor, -attainable.fun)
                model.objective = saved_ep
            model.add(armor, armor_floor - 1e-4, np.inf)
    elif role == "tank":
        # Combined reduction is valid: neither Defense-only nor Resilience-only is required.
        need = 5.6 - talents.get("crit_reduction_pct", 0) if name == "bear" else 5.6
        crit = {i: stats.get("defrtng", 0) / 59.25 + stats.get("resirtng", 0) / 39.42
                for i, stats in stats_by_var.items()}
        model.add(crit, need, np.inf)
        model.add({i: stats.get("sta", 0) for i, stats in stats_by_var.items()}, 350 if phase == 0 else 418, np.inf)
    start = time.monotonic()
    stages = []
    if gs_first:
        ep_objective = {i: value for i, value in enumerate(model.objective) if value}
        # Zero-value excess has zero marginal EP, not an overriding objective:
        # no tiny overcap reduction may displace valuable damage or survival.
        excess_objective = {}
        for field, (threshold, after) in curves.items():
            if after or field not in ('hitrtng', 'spellhitrtng', 'exprtng'):
                continue
            excess = model.variable(upper=np.inf, integer=0)
            model.add({**{i: stats.get(field, 0) for i, stats in stats_by_var.items()}, excess: -1}, high=threshold)
            excess_objective[excess] = -1
        best_gs, min_gs = gs_window(model, gs_objective, seconds, f'{phase}/{name} GS', gs_loss_pct)
        stages.append(dict(objective='max_base_gs_units', optimum=best_gs))
        result, ep = lock_optimum(model, ep_objective, seconds, f'{phase}/{name} EP')
        stages.append(dict(objective='max_EP_at_locked_GS', optimum=round(ep, 6)))
        if excess_objective:
            _, excess = lock_optimum(model, excess_objective, seconds, f'{phase}/{name} excess', integral=True)
            stages.append(dict(objective='min_zero_value_excess', optimum=-excess))
        if gs_loss_pct:
            _, final_gs = lock_optimum(model, gs_objective, seconds, f'{phase}/{name} GS after EP', integral=True)
            stages.append(dict(objective='max_GS_at_locked_EP', optimum=final_gs))
        unchanged = {i: 1 for i, (slot, entry) in options.items()
                     if data.current.get((phase, cls, tab, slot)) == entry}
        result, kept = lock_optimum(model, unchanged, seconds, f'{phase}/{name} keep original', integral=True)
        stages.append(dict(objective='keep_original_at_locked_GS_and_EP', optimum=kept))
    else:
        result = model.solve(seconds)
    if result.status != 0 or result.x is None:
        raise RuntimeError(f"{phase}/{name}: hard constraints not solved optimally: status={result.status}: {result.message}")
    picks = {slot: entry for i, (slot, entry) in options.items() if result.x[i] > .5}
    if set(picks) != set(range(19)):
        raise RuntimeError(f"{phase}/{name}: incomplete selected slots")
    selected_sets = {sid: n for sid, count_vars in set_vars.items() for n, i in count_vars.items() if result.x[i] > .5}
    totals = Counter()
    for i, stats in stats_by_var.items():
        if result.x[i] > .5:
            totals.update(stats)
    if name == "bear":
        totals["estimated_unbuffed_armor"] = (totals.get("armor", 0) * 5.5 +
            totals.get("armor_flat", 0) + 2.96 * (75 + totals.get("agi", 0)))
    else:
        totals["equipment_armor"] = totals.get("armor", 0) + totals.get("armor_flat", 0)
    policy_info = dict(policy='recovered_gs_first', hard_floors=floors, stages=stages,
                       gs_loss_pct=gs_loss_pct, minimum_base_gs_units=min_gs,
                       weight_provenance=weight_provenance, required_sets_are_minimum=True,
                       low_tank_hit_expertise_soft=role == 'tank' and phase <= 1,
                       hit_requirement_source='user_20261211_actual_template_with_low_tank_survival_exception',
                       estimated_bear_armor_floor=armor_floor + 2.96 * 75 if armor_floor is not None else None,
                       base_gs_units=sum(gs_objective[i] for i in gs_objective if result.x[i] > .5)) if gs_first else {}
    return dict(phase=phase, cls=cls, tab=tab, spec=name, role=role, wid=wid,
                cap=cap, items=picks, weights=weights, curves=curves, pins=pins,
                required_sets=required_sets, forbidden_sets=sorted(forbidden_sets), sets=selected_sets,
                talents=talents, totals=dict(totals), objective=round(ep if gs_first else -result.fun, 6),
                solver=dict(status=result.status, gap=float(result.mip_gap), seconds=round(time.monotonic()-start, 3),
                            variables=len(model.upper), candidates=len(options)), **policy_info)


def write_seed(rows, data, path):
    text = ["-- New-install seed; preserves every existing primary-key row.",
            "-- 28 specializations x 4 stages x 19 slots plus preserved mage-tank 19 slots.",
            "-- Generated offline. Existing realms must use the reviewed guarded migration.",
            "CREATE TABLE IF NOT EXISTS `ai_playerbot_fixed_gear` (",
            "  `phase` TINYINT UNSIGNED NOT NULL, `class` TINYINT UNSIGNED NOT NULL,",
            "  `tab` TINYINT UNSIGNED NOT NULL, `slot` TINYINT UNSIGNED NOT NULL,",
            "  `item_entry` INT NOT NULL, `item_name` VARCHAR(255) NOT NULL DEFAULT '',",
            "  PRIMARY KEY (`phase`,`class`,`tab`,`slot`)", ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;", ""]
    for r in rows:
        text.append("INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES")
        text.append(",\n".join("(%d,%d,%d,%d,%d,%s)" % (r["phase"], r["cls"], r["tab"], int(slot), entry,
                              sql_quote(data.items[entry]["name"] if entry else ""))
                              for slot, entry in sorted(r["items"].items(), key=lambda p:int(p[0]))) + ";")
    Path(path).write_text("\n".join(text) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--seconds", type=int, default=45)
    parser.add_argument("--only", help="Optional debug selection: name:phase (no publish SQL)")
    parser.add_argument("--talent-config", type=Path, help="Optional exported current PremadeSpecName/Link config")
    parser.add_argument("--baseline", type=Path, help="Current fixed-gear TSV; preserves its extra mage-tank set")
    parser.add_argument('--gs-first', action='store_true', default=True, help='Recovered hard rules, then maximum GS, then EP (default); local comparison only')
    parser.add_argument('--legacy-ep', action='store_true', help='Analyze the withdrawn EP objective only; never emits SQL')
    parser.add_argument('--gs-loss-pct', type=float, default=0, help='Optional maximum GS loss from the proved feasible optimum before EP selection')
    args = parser.parse_args()
    args.gs_first = not args.legacy_ep
    args.output_dir.mkdir(parents=True, exist_ok=True)
    snapshot = load_snapshot(args.input)
    if args.talent_config:
        snapshot["talent_config"] = args.talent_config.read_text(encoding="utf-8-sig")
    data = GearData(snapshot)
    if args.baseline:
        from fixed_gear_migration import read_baseline
        data.current = {key: value[0] for key, value in read_baseline(args.baseline).items()}
    plan, failures = [], []
    for phase in range(4):
        for spec in SPECS:
            if args.only and args.only != f"{spec[2]}:{phase}":
                continue
            try:
                row = solve_loadout(data, spec, phase, args.seconds, gs_first=args.gs_first, gs_loss_pct=args.gs_loss_pct)
                plan.append(row)
                print(f"OK P{phase} {spec[2]} candidates={row['solver']['candidates']} time={row['solver']['seconds']} score={row['objective']}", flush=True)
            except (ValueError, RuntimeError) as error:
                failures.append(str(error))
                print("FAILED", error, flush=True)
    extra = {(s): e for (phase, cls, tab, s), e in data.current.items() if (phase, cls, tab) == (0, 8, 3)}
    if not args.only:
        if set(extra) != set(range(19)):
            failures.append("Mage-tank extra row is not complete; refusing to invent it")
        else:
            plan.append(dict(phase=0, cls=8, tab=3, spec="mage_tank", role="preserved", cap=115,
                             items=extra, note="Preserved complete extra role from input; no talent changes"))
    payload = dict(format_version=1, input_sha256=digest(args.input),
                   talent_config_sha256=digest(args.talent_config) if args.talent_config else None,
                   baseline_sha256=digest(args.baseline) if args.baseline else None,
                   policy_sha256=digest(Path(__file__).with_name("fixed_gear_rules.py")),
                   gs_policy_sha256=digest(Path(__file__).with_name('fixed_gear_gs_policy.py')) if args.gs_first else None,
                   policy='recovered_gs_first' if args.gs_first else 'withdrawn_EP_analysis',
                   gs_loss_pct=args.gs_loss_pct,
                   optimizer_sha256=digest(__file__), plan=plan, failures=failures,
                   model_notes=["Hard rules, exact maximum base GS, EP, then avoidable zero-value excess at equal GS/EP; no combat simulation" if args.gs_first else "Withdrawn directional EP objective; analysis only",
                                "Base items and passive equipment/set auras only; no proc/on-use uptime guesses",
                                "No gems, enchants, external buffs, racial hit or raid debuffs",
                                "Actual-template hit hard floors; expertise remains a soft curve unless previously specified" if args.gs_first else "Hit/expertise are soft breakpoints",
                                "Recovered plate defense 332 and bear defense 156 OR resilience 102; bear historic stamina/armor model" if args.gs_first else "Withdrawn mixed-immunity model",
                                "Full candidate pool, exact 0/2/4 set counts, source-backed and deterministic items"],
                   source_info=data.source_info)
    (args.output_dir / "plan.json").write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    used = {int(e) for r in plan for e in r["items"].values() if e}
    proofs = {str(e): dict(name=data.items[e]["name"], sources=data.sources[e]) for e in sorted(used)}
    (args.output_dir / "source_proofs.json").write_text(json.dumps(proofs, ensure_ascii=False, indent=2), encoding="utf-8")
    # Reviewable local comparisons only. A new publication needs a separate,
    # explicitly reviewed migration against the current original-cloud baseline.
    print(f"complete={len(plan)} failures={len(failures)}", flush=True)
    return bool(failures)


if __name__ == "__main__":
    raise SystemExit(main())
