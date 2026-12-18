"""Offline gem inputs for fixed loadouts, using the server's actual DBC links.

Item -> GemProperties -> enchant -> GemID must round-trip. The exported item
and full spell tables override the older gear snapshot; source closure and
school/stat interpretation reuse the existing fixed-gear tools. Percent and
proc effects remain explicit meta policy, rather than invented static EP.
"""
from collections import Counter
import hashlib
from pathlib import Path
import struct

from fixed_gear_optimizer import DIRECT, GearData
from fixed_gear_rules import SPECS


CONDITION_FORMAT = "nbbbbbxxxxxbbbbbbbbbbiiiiiXXXXX"
HUNTER_SPECS = {"bm", "marks", "surv"}
LEGACY_STAT_LINK = {3: "agi", 4: "str", 5: "int", 6: "spi", 7: "sta",
                    12: "defrtng", 13: "dodgertng", 14: "parryrtng", 15: "blockrtng",
                    18: "spellhitrtng", 21: "spellcritstrkrtng", 30: "spellhastertng",
                    31: "hitrtng", 32: "critstrkrtng", 36: "hastertng", 37: "exprtng"}

# All IDs below are verified against the local GemProperties/enchantment/spell
# data, not item names. These ordered functional choices are not proc/DPS EP.
# Relentless: +12 agility and +3% critical damage. Chaotic: +12 spell critical
# rating and +3% critical damage. Both use aura 163 on spell 39957/44797.
# Insightful: +12 intellect, spell 27521 -> 32848 restores 300 mana (5% base
# proc chance; spell_proc_event supplies 15s cooldown in the source snapshot).
# Powerful: +18 stamina. Eternal is +12 defense/+10% shield block VALUE, not
# armor; stamina is the default tank policy without a block/encounter model.
# Ember: +14 spell power/+2% total intellect. It is the intellect/mana choice
# for arcane, and a fallback for spell damage; no local meta gives 2% armor.
# One ordinary socket cannot satisfy the primary physical or spell metas.
# Enigmatic's red > yellow and Mystical's blue > yellow provide legal sparse-
# socket fallbacks. Mystical is a haste proc ONLY, with no flat spell power.
# Potent Unstable has AP/stun resistance but no normal source in this snapshot;
# keeping it in policy never bypasses allowed()'s source requirement.
# The current warlock loop uses Shadow Bolt, so its critical damage is useful
# even for affliction. A rotation comparison would require combat evidence.
META_POLICY = {}
for _name in ("arms", "fury", "ret", "bm", "marks", "surv", "assassination",
              "combat", "subtlety", "enhance", "feral"):
    META_POLICY[_name] = (32409, 25894, 32640, 25895)
for _name in ("fire", "frost", "elemental", "balance", "affliction",
              "demonology", "destro"):
    META_POLICY[_name] = (34220, 35503, 25893)
for _name in ("hpal", "discipline", "holy", "rsham", "rdruid"):
    META_POLICY[_name] = (25901, 25897)
META_POLICY.update(arcane=(35503, 25901, 34220, 25893), protwar=(25896, 35501),
                   protpal=(25896, 35501), bear=(25896,), shadow=(35503, 34220, 25893))


def read_dbc(path, fmt=None):
    """Read WDBC, retaining field positions including unused x/X fields.

    DBC field count is not a count of uint32s: the enchantment-condition file
    has 31 fields in a 64-byte packed record. Lowercase b and uppercase X
    occupy one byte; all other supported fields occupy four. Strings remain
    offsets into ``strings`` and f fields decode as IEEE floats.
    """
    path = Path(path)
    blob = path.read_bytes()
    if len(blob) < 20:
        raise ValueError(f"Truncated DBC header: {path}")
    magic, count, fields, size, string_size = struct.unpack_from("<4s4I", blob)
    if magic != b"WDBC" or len(blob) != 20 + count * size + string_size:
        raise ValueError(f"Invalid WDBC size/header: {path}")
    if fmt is None:
        if fields * 4 != size:
            raise ValueError(f"Packed DBC requires its native format: {path}")
        fmt = "i" * fields
    if len(fmt) != fields or set(fmt) - set("nidsfxbX"):
        raise ValueError(f"Invalid DBC format for {path}: {fmt}")
    decoder = struct.Struct("<" + "".join("B" if c in "bX" else "f" if c == "f" else "I" for c in fmt))
    if decoder.size != size:
        raise ValueError(f"DBC record size disagrees with format: {path}")
    return dict(rows=[decoder.unpack_from(blob, 20 + i * size) for i in range(count)],
                field_count=fields, record_size=size, string_size=string_size,
                strings=blob[20 + count * size:], format=fmt,
                sha256=hashlib.sha256(blob).hexdigest())


def _item_aliases(row):
    """Normalize the few item_template names used by the existing gear tool."""
    result = dict(row)
    for canonical, actual in (("Armor", "armor"), ("MaxCount", "maxcount"),
                              ("ItemSet", "itemset"), ("RequiredSpell", "requiredspell"),
                              ("RequiredHonorRank", "requiredhonorrank")):
        if canonical not in result and actual in result:
            result[canonical] = result[actual]
    return result


class GemData:
    def __init__(self, snapshot, current, dbc_dir):
        merged = {**snapshot, "tables": dict(snapshot["tables"])}
        items = {row["entry"]: dict(row) for row in snapshot["tables"]["items"]}
        current_items = [_item_aliases(row) for row in current["tables"]["gems"]]
        items.update({row["entry"]: row for row in current_items})
        merged["tables"].update(items=list(items.values()),
                                  spells=current["tables"]["spells"],
                                  fixed_gear=current["tables"]["fixed_gear"])
        self.gear = GearData(merged)
        self.items = self.gear.items
        self.spells = self.gear.spells
        dbc_dir = Path(dbc_dir)
        self.dbc = {name: read_dbc(dbc_dir / (name + ".dbc"), fmt) for name, fmt in
                    (("GemProperties", None), ("SpellItemEnchantment", None),
                     ("SpellItemEnchantmentCondition", CONDITION_FORMAT))}
        self.properties = {row[0]: row for row in self.dbc["GemProperties"]["rows"]}
        self.enchants = {row[0]: row for row in self.dbc["SpellItemEnchantment"]["rows"]}
        self.conditions = {row[0]: dict(color=list(row[1:6]), comparator=list(row[11:16]),
                                       compare_color=list(row[16:21]), value=list(row[21:26]))
                           for row in self.dbc["SpellItemEnchantmentCondition"]["rows"]}
        for condition in self.conditions.values():
            for color, op, other in zip(condition["color"], condition["comparator"], condition["compare_color"]):
                if color and (color not in (1, 2, 3, 4) or other not in (0, 1, 2, 3, 4) or op not in (2, 3, 5)):
                    raise ValueError(f"Unsupported native gem condition: {condition}")
        self.gems, self.excluded = {}, []
        for item in current_items:
            reason = None
            prop = self.properties.get(item["GemProperties"])
            enchant = self.enchants.get(prop[1]) if prop else None
            if item["class"] != 3 or item["subclass"] == 7:
                reason = "not_socket_gem"
            elif not prop or not prop[1] or not prop[4]:
                reason = "no_usable_gem_property"
            elif not enchant:
                reason = "missing_enchantment"
            elif enchant[32] != item["entry"]:
                reason = "enchant_GemID_roundtrip_mismatch"
            elif enchant[33] and enchant[33] not in self.conditions:
                reason = "missing_activation_condition"
            if reason:
                self.excluded.append(dict(item=item["entry"], name=item["name"], reason=reason,
                                          property=item["GemProperties"], enchant=prop[1] if prop else 0,
                                          reverse_item=enchant[32] if enchant else 0))
                continue
            self.gems[item["entry"]] = dict(item=item["entry"], enchant=prop[1], color=prop[4],
                                            condition=enchant[33], ilvl=item["ItemLevel"],
                                            quality=item["Quality"], unique=bool(item["Flags"] & 0x80000),
                                            proto=item, source=self.gear.sources.get(item["entry"], []))
        self._stats_cache, self._allowed_cache = {}, {}
        self._legacy_weights, self._legacy_weight_cache = {}, {}
        for row in snapshot["tables"]["weight_data"]:
            self._legacy_weights.setdefault(row["id"], {})[row["field"]] = int(row["val"])
        expected = {spec[2] for spec in SPECS}
        if expected != set(META_POLICY):
            raise ValueError(f"Meta policy/spec mismatch: {expected ^ set(META_POLICY)}")

    def enchant_stats(self, enchant_id, spec_name):
        """Flat stats supported by gear weights, using gear's spell schools.

        General AP enchants often grant both melee and ranged AP through two
        aura effects. A hunter uses the ranged channel once, other roles use
        melee once. Bonus armor is armor_flat so bear's item-armor multiplier
        does not multiply it. Percent/proc effects are deliberately not EP.
        """
        key = enchant_id, spec_name
        if key in self._stats_cache:
            return self._stats_cache[key].copy()
        enchant = self.enchants.get(enchant_id)
        if not enchant:
            raise ValueError(f"Missing enchantment {enchant_id}")
        stats = Counter()
        # Split ratings appear as separate enchant effects. The role uses one
        # physical channel, while combined rating IDs apply to either channel.
        other_physical_ratings = (16, 19, 28) if spec_name in HUNTER_SPECS else (17, 20, 29)
        for typ, amount, spell in zip(enchant[1:4], enchant[4:7], enchant[10:13]):
            if typ == 5 and spell in DIRECT and spell not in other_physical_ratings:
                stats[DIRECT[spell]] += amount
            elif typ == 3 and spell:
                stats.update(self.gear.spell_stats(spell, spec_name))
            elif typ == 4 and spell == 0:
                # Native ApplyEnchantment uses this field as a resistance
                # school index. Only physical (0) is armor; fire/etc are not.
                stats["armor_flat"] += amount
            elif typ == 2:
                stats["mledps"] += amount
        ranged_ap = stats.pop("rngatkpwr", 0)
        if spec_name in HUNTER_SPECS and ranged_ap:
            stats["atkpwr"] = ranged_ap
        feral_ap = stats.pop("feratkpwr", 0)
        if spec_name in ("feral", "bear"):
            stats["atkpwr"] += feral_ap
        self._stats_cache[key] = stats.copy()
        return stats

    def legacy_weight(self, enchant_id, cls, wid):
        """Exact static TBC CalculateEnchantWeight, for native selection only.

        Fixed gear passes no player context, so cls only affects native logs.
        Preserve its narrow type-5 map, school fields, per-spell AP dedup and
        omitted all-stat/rating/proc/percent effects. It also calls every type-4
        amount armor. These are selection semantics, not actual granted stats;
        use enchant_stats() after selecting the native template enchant.
        """
        key = enchant_id, wid
        if key in self._legacy_weight_cache:
            return self._legacy_weight_cache[key]
        enchant = self.enchants.get(enchant_id)
        if not enchant:
            return 0
        stats = Counter()
        schools = ((64, "arcsplpwr"), (16, "frosplpwr"), (4, "firsplpwr"),
                   (32, "shasplpwr"), (8, "natsplpwr"))
        for typ, amount, sid in zip(enchant[1:4], enchant[4:7], enchant[10:13]):
            if typ == 5 and sid in LEGACY_STAT_LINK:
                stats[LEGACY_STAT_LINK[sid]] += amount
            elif typ in (2, 4):
                stats["mledps" if typ == 2 else "armor"] += amount
            elif typ == 3:
                spell = self.spells.get(sid)
                if not spell:
                    continue
                ap_counted = False
                for i in (1, 2, 3):
                    if spell[f"Effect{i}"] != 6:
                        continue
                    aura, value, misc = (spell[f"EffectApplyAuraName{i}"],
                                         spell[f"EffectBasePoints{i}"] + 1, spell[f"EffectMiscValue{i}"])
                    if aura == 29 and misc in range(5):
                        stats[("str", "agi", "sta", "int", "spi")[misc]] += value
                    elif aura == 13:
                        if misc == 126:
                            stats["splpwr"] += value
                        else:
                            for mask, field in schools:
                                if misc & mask:
                                    stats[field] += value
                    elif aura == 135:
                        stats["splheal"] += value
                    elif aura in (99, 124) and not ap_counted:
                        stats["atkpwr"] += value
                        ap_counted = True
                    elif aura == 85:
                        stats["manargn"] += value
        weights = self._legacy_weights.get(wid, {})
        result = sum(weights.get(field, 0) * value for field, value in stats.items()) & 0xFFFFFFFF
        self._legacy_weight_cache[key] = result
        return result

    def allowed(self, gem, cls, phase):
        """Normal usable blue/purple gems, across each fixed-gear phase.

        No reviewed source establishes a rare/epic phase split. Existing bot
        config permits epic gems in phase 0. Equipment ilvl caps (115/128/...)
        therefore never constrain gem ilvl; source, use requirements and the
        native GemProperties round-trip do. Meta gems are all rare ilvl 70.
        """
        key = gem["item"], cls, phase
        if key not in self._allowed_cache:
            self._allowed_cache[key] = (phase in (0, 1, 2, 3) and gem["quality"] in (3, 4)
                                        and self.gear.plausible(gem["proto"], cls, float("inf")))
        return self._allowed_cache[key]

    def meta_candidates(self, spec_name):
        """Ordered functional choices; caller checks source/colors/uniqueness."""
        if spec_name not in META_POLICY:
            raise ValueError(f"No reviewed meta policy for {spec_name}")
        return [entry for entry in META_POLICY[spec_name] if entry in self.gems]
