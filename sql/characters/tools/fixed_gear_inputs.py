"""Export reproducible LOCAL, read-only inputs for fixed_gear_optimizer.py.

No database credentials are embedded. Call export_inputs(connection, dbc, config)
with an already opened LOCAL connection, or use --defaults-file (a MySQL option
file). The optimizer itself only reads the resulting JSON.gz snapshot.
"""

import argparse
from collections import defaultdict
from datetime import datetime, timezone
import gzip
import hashlib
import json
from pathlib import Path
import struct


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def canonical(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True,
                      separators=(",", ":"), default=float).encode("utf-8")


def read_dbc(path):
    data = Path(path).read_bytes()
    magic, count, fields, size, strings = struct.unpack_from("<4s4I", data)
    if magic != b"WDBC" or size != fields * 4 or len(data) != 20 + count * size + strings:
        raise ValueError(f"Invalid DBC: {path}")
    rows = [list(struct.unpack_from(f"<{fields}I", data, 20 + i * size))
            for i in range(count)]
    return dict(rows=rows, sha256=sha256(data), fields=fields,
                string_block=data[20 + count * size:].hex())


def export_inputs(connection, dbc, config):
    """SELECT-only transaction; no connection information enters the snapshot."""
    tables = {}
    manifest = []
    cursor = connection.cursor()
    cursor.execute("SET SESSION TRANSACTION READ ONLY")
    cursor.execute("START TRANSACTION WITH CONSISTENT SNAPSHOT")

    def read(tag, table, columns, order=None):
        sql = "SELECT " + ",".join(f"`{c}`" for c in columns) + " FROM " + table
        sql += " ORDER BY " + ",".join(f"`{c}`" for c in (order or columns[:2]))
        cursor.execute(sql)
        rows = [dict(zip(columns, row)) for row in cursor.fetchall()]
        # Normalize Decimal values and make hashing independent of a DB driver.
        rows = json.loads(canonical(rows))
        tables[tag] = rows
        manifest.append(dict(dataset=tag, table=table, rows=len(rows),
                             query=sql, sha256=sha256(canonical(rows))))

    try:
        item_columns = ["entry", "name", "ItemLevel", "Quality", "InventoryType", "class", "subclass",
                        "Flags", "MaxCount", "RequiredLevel", "AllowableClass", "AllowableRace",
                        "RequiredSkill", "RequiredSpell", "RequiredHonorRank", "RequiredCityRank",
                        "RequiredReputationFaction", "ItemSet", "Armor", "Duration", "bonding",
                        "startquest", "DisenchantID", "delay", "dmg_min1", "dmg_max1",
                        "dmg_min2", "dmg_max2", "block", "RandomProperty", "RandomSuffix"]
        item_columns += [f"{field}_{i}" for i in range(1, 6) for field in
                         ("spellid", "spelltrigger", "spellcooldown", "spellcategorycooldown")]
        item_columns += [f"{field}{i}" for i in range(1, 11) for field in ("stat_type", "stat_value")]
        item_columns += [f"socketColor_{i}" for i in range(1, 4)] + ["socketBonus"]
        read("items", "tbcmangos.item_template", item_columns, ["entry"])
        for kind in ("creature", "gameobject", "item", "pickpocketing", "skinning", "fishing",
                     "disenchant", "prospecting", "mail", "reference"):
            read(kind + "_loot", "tbcmangos." + kind + "_loot_template",
                 ["entry", "item", "ChanceOrQuestChance", "groupid", "mincountOrRef", "maxcount", "condition_id"])
        read("creatures", "tbcmangos.creature_template",
             ["Entry", "Name", "HeroicEntry", "LootId", "PickpocketLootId", "SkinningLootId",
              "VendorTemplateId", "TrainerTemplateId", "NpcFlags"])
        for kind in ("creature", "gameobject"):
            read(kind + "_spawns", "tbcmangos." + kind, ["guid", "id", "map", "spawnMask"])
            read(kind + "_random_entries", "tbcmangos." + kind + "_spawn_entry", ["guid", "entry"])
        read("objects", "tbcmangos.gameobject_template", ["entry", "name", "type", "data0", "data1"])
        for table in ("npc_vendor", "npc_vendor_template"):
            read(table, "tbcmangos." + table,
                 ["entry", "item", "maxcount", "incrtime", "ExtendedCost", "condition_id"])
        for table in ("npc_trainer", "npc_trainer_template"):
            read(table, "tbcmangos." + table,
                 ["entry", "spell", "reqskill", "reqskillvalue", "reqlevel", "condition_id"])
        for kind in ("creature", "gameobject"):
            for suffix in ("questrelation", "involvedrelation"):
                table = kind + "_" + suffix
                read(table, "tbcmangos." + table, ["id", "quest"])
        read("quests", "tbcmangos.quest_template",
             ["entry", "Title", "MinLevel", "RequiredClasses", "RequiredRaces", "RewMailTemplateId",
              "RewSpell", "RewSpellCast", "PrevQuestId", "ExclusiveGroup"] +
             [f"ReqItemId{i}" for i in range(1, 5)] + [f"ReqItemCount{i}" for i in range(1, 5)] +
             [f"RewChoiceItemId{i}" for i in range(1, 7)] + [f"RewItemId{i}" for i in range(1, 5)])
        spell_columns = ["Id", "SpellName", "DurationIndex", "ProcChance", "ProcFlags", "SpellFamilyName",
                         "SpellFamilyFlags", "SchoolMask"]
        spell_columns += [field + str(i) for i in range(1, 4) for field in
                          ("Effect", "EffectItemType", "EffectTriggerSpell", "EffectApplyAuraName",
                           "EffectBasePoints", "EffectMiscValue", "EffectMiscValueB")]
        spell_columns += [f"Reagent{i}" for i in range(1, 9)] + [f"ReagentCount{i}" for i in range(1, 9)]
        read("spells", "tbcmangos.spell_template", spell_columns, ["Id"])
        read("learn", "tbcmangos.spell_learn_spell", ["entry", "SpellID", "Active"])
        read("proc_events", "tbcmangos.spell_proc_event", ["entry", "ppmRate", "CustomChance", "Cooldown"])
        read("conditions", "tbcmangos.conditions",
             ["condition_entry", "type", "value1", "value2", "value3", "value4", "flags"])
        read("fixed_gear", "tbccharacters.ai_playerbot_fixed_gear",
             ["phase", "class", "tab", "slot", "item_entry", "item_name"])
        read("weightscales", "tbccharacters.ai_playerbot_weightscales", ["id", "name", "class"])
        read("weight_data", "tbccharacters.ai_playerbot_weightscale_data", ["id", "field", "val"])
        read("weight_caps", "tbccharacters.ai_playerbot_weightscale_caps",
             ["id", "field", "cap", "capped", "alt_field", "alt_cap", "cap2", "capped2"])
    finally:
        connection.rollback()
    dbcs = {name: read_dbc(Path(dbc) / (name + ".dbc")) for name in
            ("ItemSet", "ItemExtendedCost", "SpellDuration", "Talent", "TalentTab")}
    config_data = Path(config).read_bytes()
    return dict(version=1, exported_utc=datetime.now(timezone.utc).isoformat(),
                tables=tables, dbc=dbcs, talent_config=config_data.decode("utf-8-sig"),
                manifest=manifest + [dict(dataset="dbc/" + name, rows=len(value["rows"]),
                                          sha256=value["sha256"]) for name, value in dbcs.items()] +
                [dict(dataset="talent_config", sha256=sha256(config_data))])


def save_snapshot(value, destination):
    data = canonical(value)
    destination = Path(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with destination.open("wb") as output:
        with gzip.GzipFile(fileobj=output, mode="wb", mtime=0) as compressed:
            compressed.write(data)
    manifest = dict(snapshot=str(destination), sha256=sha256(destination.read_bytes()),
                    content_sha256=sha256(data), datasets=value["manifest"])
    destination.with_suffix(".manifest.json").write_bytes(canonical(manifest))
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--defaults-file", required=True, type=Path)
    parser.add_argument("--dbc", required=True, type=Path)
    parser.add_argument("--talent-config", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    import pymysql
    connection = pymysql.connect(host="127.0.0.1", read_default_file=str(args.defaults_file),
                                 read_default_group="client", charset="utf8mb4")
    if connection.host not in ("127.0.0.1", "localhost", "::1"):
        raise ValueError("Input export is local-only")
    try:
        result = save_snapshot(export_inputs(connection, args.dbc, args.talent_config), args.output)
        print(json.dumps({"snapshot": result["snapshot"], "sha256": result["sha256"],
                          "datasets": len(result["datasets"])}, ensure_ascii=False))
    finally:
        connection.close()


if __name__ == "__main__":
    main()
