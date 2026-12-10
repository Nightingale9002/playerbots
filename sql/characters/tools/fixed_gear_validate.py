"""Validate a complete offline fixed-gear plan without executing SQL or a game.

This checks the result, independently of solver status/objective. The report
distinguishes equipment feasibility from actual in-game equip/combat validation.
"""

import argparse
from collections import Counter
import json
from pathlib import Path

from fixed_gear_optimizer import GearData, load_snapshot, talent_profile, digest
from fixed_gear_migration import read_baseline
from fixed_gear_rules import CAPS, SPECS, prescribed, weapon_policy, curves_for


def validate_loadout(row, data):
    errors = []
    phase, cls, tab, name = row["phase"], row["cls"], row["tab"], row["spec"]
    key = f"P{phase}/{cls}/{tab}/{name}"
    gear = {int(s): e for s, e in row["items"].items()}
    if set(gear) != set(range(19)):
        return [key + ": incomplete 19-slot definition"]
    if row["role"] == "preserved":
        expected = {s: e for (p, c, t, s), e in data.current.items() if (p, c, t) == (0, 8, 3)}
        if (phase, cls, tab) != (0, 8, 3) or gear != expected:
            errors.append(key + ": extra mage-tank differs from current baseline")
    for slot, entry in gear.items():
        if slot in (3, 18):
            if entry:
                errors.append(key + f": cosmetic slot {slot} must be empty")
            continue
        if not entry:
            if slot != 16:
                errors.append(key + f": required slot {slot} is empty")
            continue
        item = data.items.get(entry)
        if row["role"] == "preserved":
            if not data.plausible(item, cls, CAPS[phase]):
                errors.append(key + f": preserved slot {slot} fails source/cap/loader check ({entry})")
        elif not data.legal(item, cls, name, slot, CAPS[phase]):
            errors.append(key + f": illegal/source-less/over-cap slot {slot} ({entry})")
    main = data.items.get(gear.get(15))
    if main and (main["InventoryType"] == 17) != (gear[16] == 0):
        errors.append(key + ": invalid twohand/offhand pairing")
    counts = Counter(gear.values())
    for entry, n in counts.items():
        if not entry:
            continue
        item = data.items.get(entry)
        if item and n > 1 and (item["Flags"] & 0x80000 or item["MaxCount"]):
            errors.append(key + f": unique/max-count item repeated ({entry})")
    for a, b in ((10, 11), (12, 13)):
        if gear[a] == gear[b] or (a == 10 and data.families.get(gear[a]) and
                                data.families.get(gear[a]) == data.families.get(gear[b])):
            errors.append(key + f": duplicate or mutually-exclusive paired slot {a}/{b}")
    if row["role"] == "preserved":
        return errors
    pins, requirements, forbidden = prescribed(name, phase)
    for slot, entry in pins.items():
        if gear[slot] != entry:
            errors.append(key + f": prescribed slot {slot} must be {entry}, got {gear[slot]}")
    sets = Counter(data.items[e]["ItemSet"] for e in gear.values() if e and e in data.items)
    sets.pop(0, None)
    for sid, count in sets.items():
        if count not in (2, 4):
            errors.append(key + f": set {sid} has {count} pieces, expected 0/2/4")
        thresholds = {n for n, _ in data.sets.get(sid, {}).get("bonuses", ())}
        if count not in thresholds:
            errors.append(key + f": set {sid} has no {count}-piece bonus")
        if sid in forbidden or name in ("arms", "fury") and sid == 672 and count == 4:
            errors.append(key + f": forbidden set {sid}/{count}")
    for sid, count in requirements.items():
        if sets[sid] != count:
            errors.append(key + f": required set {sid}={count}, got {sets[sid]}")
    totals = Counter()
    for slot, entry in gear.items():
        if entry in data.items:
            totals.update(data.item_stats(data.items[entry], name, slot))
    for sid, count in sets.items():
        for threshold, spell in data.sets[sid]["bonuses"]:
            if threshold <= count:
                totals.update(data.spell_stats(spell, name))
    if row["role"] == "tank":
        need = 5.6 - row["talents"].get("crit_reduction_pct", 0) if name == "bear" else 5.6
        reduction = totals["defrtng"] / 59.25 + totals["resirtng"] / 39.42
        if reduction + 1e-7 < need:
            errors.append(key + f": mixed defense/resilience crit reduction {reduction:.4f}% < {need}%")
        if totals["sta"] < (350 if phase == 0 else 418):
            errors.append(key + ": tank stamina below hard floor")
    for field, value in totals.items():
        if abs(row["totals"].get(field, 0) - value) > .001:
            errors.append(key + f": reported {field} does not equal independently summed equipment/set effects")
    spec = next(s for s in SPECS if s[:2] == (cls, tab))
    talents = talent_profile(data.snapshot, cls, spec[5], name)
    if row["curves"] != {k: list(v) for k, v in curves_for(name, talents).items()} and row["curves"] != curves_for(name, talents):
        errors.append(key + ": hit/expertise curves do not match bound talent configuration")
    if row["solver"]["status"] != 0 or row["solver"]["gap"] > .0001 + 1e-8:
        errors.append(key + ": solver did not meet declared optimality tolerance")
    return errors


def validate_plan(payload, data):
    rows = payload["plan"]
    expected = {(phase, s[0], s[1]) for phase in range(4) for s in SPECS} | {(0, 8, 3)}
    found = [(r["phase"], r["cls"], r["tab"]) for r in rows]
    errors = []
    if set(found) != expected or len(found) != len(expected):
        errors.append("Expected exactly 112 specialization/stage rows plus one preserved mage-tank role")
    if payload["failures"]:
        errors.append("Generator recorded failures")
    for row in rows:
        errors.extend(validate_loadout(row, data))
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--plan", required=True, type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--talent-config", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    snapshot = load_snapshot(args.input)
    if args.talent_config:
        snapshot["talent_config"] = args.talent_config.read_text(encoding="utf-8-sig")
    data = GearData(snapshot)
    if args.baseline:
        data.current = {key: value[0] for key, value in read_baseline(args.baseline).items()}
    payload = json.loads(args.plan.read_text(encoding="utf-8"))
    errors = validate_plan(payload, data)
    if payload["input_sha256"] != digest(args.input):
        errors.append("Input snapshot hash mismatch")
    if args.baseline and payload["baseline_sha256"] != digest(args.baseline):
        errors.append("Current baseline hash mismatch")
    if args.talent_config and payload["talent_config_sha256"] != digest(args.talent_config):
        errors.append("Current talent configuration hash mismatch")
    for key, filename in (("policy_sha256", "fixed_gear_rules.py"),
                          ("optimizer_sha256", "fixed_gear_optimizer.py")):
        if payload.get(key) != digest(Path(__file__).with_name(filename)):
            errors.append("Generation source hash mismatch: " + filename)
    report = dict(ok=not errors, loadouts=len(payload["plan"]), slots=sum(len(r["items"]) for r in payload["plan"]),
                  errors=errors, input_sha256=digest(args.input), plan_sha256=digest(args.plan),
                  validation="offline result checks only; no database application or in-game equip/combat test")
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    # Keep a complete reviewable receipt; one row covers each explicit slot,
    # including empty cosmetic slots and the offhand of a two-handed weapon.
    slot_lines = ["phase\tclass\ttab\tspec\tslot\titem_entry\titem_name\tloadout_valid\tvalidation"]
    for row in payload["plan"]:
        row_errors = validate_loadout(row, data)
        for slot, entry in sorted(row["items"].items(), key=lambda pair: int(pair[0])):
            name = data.items[entry]["name"] if entry else ""
            fields = [row["phase"], row["cls"], row["tab"], row["spec"], slot, entry,
                      name.replace("\t", " ").replace("\n", " "), not row_errors,
                      "; ".join(row_errors) if row_errors else "all slot and whole-loadout constraints pass"]
            slot_lines.append("\t".join(map(str, fields)))
    args.output.with_name("slot_checks.tsv").write_text("\n".join(slot_lines) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False))
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())
