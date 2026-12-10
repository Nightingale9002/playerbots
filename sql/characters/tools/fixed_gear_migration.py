"""Generate an idempotent, old-value guarded fixed-gear migration offline.

Baseline TSV columns: phase,class,tab,slot,item_entry,HEX(item_name), no header.
No SQL is executed. A change in any expected row gates the entire patch off;
the SQL emits a compact conflict count for the release receipt.
"""

import argparse
import hashlib
import json
from pathlib import Path


def read_baseline(path):
    rows = {}
    for line in Path(path).read_text(encoding="utf-8-sig").splitlines():
        if not line.strip():
            continue
        values = line.split("\t")
        if len(values) != 6:
            raise ValueError("Expected 6 TSV columns, including HEX(item_name)")
        key = tuple(map(int, values[:4]))
        if key in rows:
            raise ValueError(f"Duplicate baseline primary key: {key}")
        rows[key] = (int(values[4]), bytes.fromhex(values[5]).decode("utf-8"))
    return rows


def hex_sql(text):
    return "CONVERT(0x" + text.encode("utf-8").hex() + " USING utf8mb4)" if text else "''"


def guarded_patch(before, desired):
    """Return the semantic patch, independently testable without any database."""
    return {key: (before.get(key), after) for key, after in desired.items() if before.get(key) != after}


def apply_patch_model(current, patch):
    """Reference for the SQL's all-or-nothing drift guard and idempotence."""
    conflicts = [key for key, (old, new) in patch.items() if current.get(key) not in (old, new)]
    if conflicts:
        return dict(current), conflicts
    result = dict(current)
    for key, (old, new) in patch.items():
        if result.get(key) == old:
            result[key] = new
    return result, []


def migration_sql(before, desired, baseline_hash):
    patch = guarded_patch(before, desired)
    lines = ["-- Offline generated fixed-gear migration; character database only.",
             "-- Baseline SHA-256: " + baseline_hash,
             "-- Existing changed operator values cause the entire patch to skip.",
             "-- Does not read or write bot ignore/prio, weight tables, or mage-tank role rows.",
             "CREATE TEMPORARY TABLE `fixed_gear_patch_20261211` (",
             " `phase` TINYINT UNSIGNED NOT NULL, `class` TINYINT UNSIGNED NOT NULL,",
             " `tab` TINYINT UNSIGNED NOT NULL, `slot` TINYINT UNSIGNED NOT NULL,",
             " `old_entry` INT NULL, `old_name` VARCHAR(255) NULL,",
             " `new_entry` INT NOT NULL, `new_name` VARCHAR(255) NOT NULL,",
             " PRIMARY KEY (`phase`,`class`,`tab`,`slot`)", ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;"]
    if patch:
        lines.append("INSERT INTO `fixed_gear_patch_20261211` VALUES")
        values = []
        for key, (old, new) in sorted(patch.items()):
            old_value = "NULL,NULL" if old is None else f"{old[0]},{hex_sql(old[1])}"
            values.append("(%s,%s,%d,%s)" % (",".join(map(str, key)), old_value, new[0], hex_sql(new[1])))
        lines.append(",\n".join(values) + ";")
    join = "g.phase=p.phase AND g.class=p.class AND g.tab=p.tab AND g.slot=p.slot"
    old = "g.item_entry <=> p.old_entry AND BINARY g.item_name <=> BINARY p.old_name"
    new = "g.item_entry <=> p.new_entry AND BINARY g.item_name <=> BINARY p.new_name"
    lines += ["START TRANSACTION;",
              "-- Lock all existing target rows before the drift check; bot readers stay unblocked.",
              "SELECT COUNT(g.phase) INTO @fixed_gear_guard_rows FROM `fixed_gear_patch_20261211` p",
              "LEFT JOIN `ai_playerbot_fixed_gear` g ON " + join + " FOR UPDATE;",
              "SELECT COUNT(*) INTO @fixed_gear_conflicts FROM `fixed_gear_patch_20261211` p",
              "LEFT JOIN `ai_playerbot_fixed_gear` g ON " + join,
              "WHERE NOT ((p.old_entry IS NULL AND g.phase IS NULL) OR (" + old + ") OR (" + new + "));",
              "UPDATE `ai_playerbot_fixed_gear` g JOIN `fixed_gear_patch_20261211` p ON " + join,
              "SET g.item_entry=p.new_entry,g.item_name=p.new_name",
              "WHERE @fixed_gear_conflicts=0 AND (" + old + ");",
              "SET @fixed_gear_updated=ROW_COUNT();",
              "INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`)",
              "SELECT phase,class,tab,slot,new_entry,new_name FROM `fixed_gear_patch_20261211`",
              "WHERE @fixed_gear_conflicts=0 AND old_entry IS NULL;",
              "SET @fixed_gear_inserted=ROW_COUNT();", "COMMIT;",
              "SELECT @fixed_gear_conflicts AS conflicts,@fixed_gear_updated AS updated,@fixed_gear_inserted AS inserted;",
              "DROP TEMPORARY TABLE `fixed_gear_patch_20261211`;"]
    return "\n".join(lines) + "\n", patch


def static_migration_sql(before, desired, baseline_hash):
    """Literal writes for cloud use; caller checks drift under a row lock first.

    The aggregate/temporary-table migration above is for local validation only.
    The release client must compare locked rows with old/new values locally and
    commit these writes in the same transaction. It must abort on any conflict.
    """
    lines = ["-- Literal fixed-gear writes; execute inside the release client's transaction.",
             "-- Baseline SHA-256: " + baseline_hash,
             "-- Required: local old/new comparison of locked target rows; abort on any drift.",
             "-- No temporary tables, joins, aggregate queries, ignore/prio or weight changes."]
    for key, (old, new) in sorted(guarded_patch(before, desired).items()):
        pk = " AND ".join(f"`{field}`={value}" for field, value in zip(("phase", "class", "tab", "slot"), key))
        if old is None:
            lines.append("INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES (" +
                         ",".join(map(str, key)) + f",{new[0]},{hex_sql(new[1])});")
        else:
            lines.append(f"UPDATE `ai_playerbot_fixed_gear` SET `item_entry`={new[0]},`item_name`={hex_sql(new[1])} " +
                         f"WHERE {pk} AND `item_entry`={old[0]} AND BINARY `item_name`={hex_sql(old[1])};")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", required=True, type=Path)
    parser.add_argument("--plan", required=True, type=Path)
    parser.add_argument("--source-proofs", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--static-output", type=Path, help="Literal cloud writes; requires a client-side locked drift check")
    args = parser.parse_args()
    plan = json.loads(args.plan.read_text(encoding="utf-8"))
    if plan["failures"]:
        raise ValueError("Refusing migration from a failed plan")
    names = json.loads(args.source_proofs.read_text(encoding="utf-8"))
    before = read_baseline(args.baseline)
    desired = {}
    for r in plan["plan"]:
        if (r["cls"], r["tab"]) == (8, 3):
            continue
        for slot, entry in r["items"].items():
            desired[r["phase"], r["cls"], r["tab"], int(slot)] = (entry, names[str(entry)]["name"] if entry else "")
    baseline_hash = hashlib.sha256(args.baseline.read_bytes()).hexdigest()
    if plan.get("baseline_sha256") != baseline_hash:
        raise ValueError("Plan baseline hash differs from the migration baseline")
    text, patch = migration_sql(before, desired, baseline_hash)
    args.output.write_text(text, encoding="utf-8")
    if args.static_output:
        args.static_output.write_text(static_migration_sql(before, desired, baseline_hash), encoding="utf-8")
    after, conflicts = apply_patch_model(before, patch)
    again, repeated = apply_patch_model(after, patch)
    assert not conflicts and not repeated and after == again
    summary = dict(baseline_sha256=baseline_hash, baseline_rows=len(before), changed_rows=len(patch),
                   desired_rows=len(desired), preserved_mage_tank_rows=sum(k[1:3] == (8, 3) for k in before),
                   model_first_apply="pass", model_repeat="zero changes", database_execution="not performed")
    args.output.with_suffix(".receipt.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
