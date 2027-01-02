"""Build or roll back an arena policy locally. Never contacts a server."""
import argparse
import hashlib
import json
import math
import os
import tempfile
import zipfile
from pathlib import Path

ROLES = ["frost_mage", "subtlety_rogue", "arms_warrior", "discipline_priest",
         "restoration_druid", "sl_sl_warlock"]
JOINT = ROLES + ["holy_paladin", "retribution_paladin", "restoration_shaman",
                 "enhancement_shaman", "marksmanship_hunter", "shadow_priest"]
FORMATS = {"arena-candidate-3": JOINT, "nagrand-candidate-1": ROLES[:2], "nagrand-candidate-2": ROLES}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require(value, reason):
    if not value:
        raise ValueError(reason)


def encode(value):
    return json.dumps(value, separators=(",", ":"), sort_keys=True, allow_nan=False)


def atomic(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
        tmp.flush()
        os.fsync(tmp.fileno())
    try:
        os.replace(tmp.name, path)
    finally:
        Path(tmp.name).unlink(missing_ok=True)


def load_floor(terrain, mid, checksum):
    raw = terrain.read_bytes()
    if checksum is not None:
        require(digest(raw) == checksum, "terrain checksum mismatch")
    lines = raw.decode("utf-8").splitlines()
    head = lines[0].split()
    require(head[:3] == ["[NAMAP]", str(mid), "169"] and len(head) == 8 and
            head[-1] == "1" and len(lines) == 170, "wrong terrain")
    grid = []
    for index, line in enumerate(lines[1:], -84):
        row = line.split()
        require(row[:2] == ["[NAFLOOR]", str(index)] and len(row) == 171, "wrong grid row")
        grid.extend(map(int, row[2:]))
    valid = sum(h != -32768 for h in grid)
    require(valid == int(head[-2]) and valid > 1500 and all(-32768 <= h <= 32767 for h in grid),
            "invalid heights")
    return dict(center=list(map(float, head[3:6])), terrain=grid, walkable=valid)


def build(package, terrain, bots, mode):
    require(bots and len(set(bots)) == len(bots) <= 1024 and
            all(0 < i < 2**32 for i in bots), "need distinct bot GUIDs")
    with zipfile.ZipFile(package) as zipper:
        require(sorted(zipper.namelist()) == ["frozen.json", "manifest.json"] and
                all(i.file_size <= 7 * 1024**2 for i in zipper.infolist()), "bad package")
        meta = json.loads(zipper.read("manifest.json"))
        weights = zipper.read("frozen.json")
    joint = meta["format"] == "arena-candidate-3"
    require(meta["format"] in FORMATS and meta["scope"] == 0 and
            meta["map_id"] == 559 and meta["bracket"] == "2v2" and meta["features"] == 32 and
            meta["roles"] == FORMATS[meta["format"]] and meta["limit_ms"] == (900000 if joint else 300000) and
            meta["action_ms"] == (200 if joint else 500) and meta["movement_ms"] == (200 if joint else 1000) and
            type(meta["epoch"]) is int and 0 < meta["epoch"] < 2**32 and
            meta["weights_sha256"] == digest(weights), "wrong candidate or checksum")
    tables = json.loads(weights)
    require(isinstance(tables, list) and len(tables) == len(meta["roles"]) and
            [len(t) for t in tables] == meta["action_counts"], "incomplete role tables")
    for table in tables:
        require(isinstance(table, dict) and len(table) <= 4096 and
                all(str(i) in table for i in (0, *range(200, 209), 210, 211, 212)), "missing actions")
        for key, row in table.items():
            require(key.isascii() and key.isdigit() and str(int(key)) == key and int(key) < 2**32 and
                    isinstance(row, list) and len(row) == 32 and
                    all(type(x) in (float, int) and math.isfinite(x) and abs(x) <= 3.4028234e38
                        for x in row), "invalid action weights")
    layout = load_floor(terrain, 559, meta["terrain_sha256"] if joint else meta.get("terrain_sha256"))
    if joint:
        layout["extra"] = {str(mid): load_floor(terrain.with_name(f"mapref{mid}.txt"), mid,
                                                meta["map_hashes"][str(mid)]) for mid in (562, 572)}
    payload = encode(dict(manifest=meta, bots=sorted(bots), weights=weights.decode("utf-8"), mode=mode, **layout))
    key = digest(payload.encode())
    data = encode(dict(sha256=key, payload=payload)).encode()
    require(len(data) <= 8 * 1024**2, "oversized policy")
    return key, data


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("directory", type=Path)
    cmd = cli.add_subparsers(dest="command", required=True)
    make = cmd.add_parser("publish")
    make.add_argument("package", type=Path)
    make.add_argument("terrain", type=Path)
    make.add_argument("--bots", nargs="+", type=int, required=True)
    make.add_argument("--mode", choices=("shadow", "active"), default="shadow")
    cmd.add_parser("rollback").add_argument("digest")
    cmd.add_parser("off")
    args = cli.parse_args()
    versions = args.directory / "versions"
    versions.mkdir(parents=True, exist_ok=True)
    if args.command == "publish":
        key, data = build(args.package, args.terrain, args.bots, args.mode)
        atomic(versions / (key + ".json"), data)
    elif args.command == "rollback":
        key = args.digest
        require(len(key) == 64 and all(c in "0123456789abcdef" for c in key), "bad digest")
        data = (versions / (key + ".json")).read_bytes()
        saved = json.loads(data)
        require(saved["sha256"] == key == digest(saved["payload"].encode()), "corrupt version")
    else:
        key, data = "off", b"off\n"
    atomic(args.directory / "active.json", data)
    print(key)


if __name__ == "__main__":
    main()
