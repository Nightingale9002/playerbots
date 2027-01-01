"""Export a six-role candidate from finished, frozen f9runner42 eval batches."""
import argparse
import io
import json
from pathlib import Path
import re
import zipfile

from arena_model import ROLES, atomic, build, digest, encode, require

KEYS = ("8.9", "4.12", "1.3", "5.3", "11.7", "9.13")


def read(path):
    return json.loads(path.read_bytes())


def export(evaluations, output):
    bank_hash = terrain = binary = None
    games, coverage, batches = [], set(), set()
    for folder in evaluations:
        folder = folder.resolve()
        state = read(folder / "state.json")
        done = read(folder / "closed.json")
        meta = read(folder / "training.json")
        require(done["offline"] is True and done["reset"] is True and state["learn"] == [] and
                state["initial"] == state["sha"] == meta["model"], "need a finished frozen evaluation")
        require(re.fullmatch(r"bank-[0-9]+\.json", state["model"]), "invalid bank path")
        bank = read(folder / state["model"])
        require(digest(encode(bank).encode()) == state["sha"] and bank["version"] == meta["version"],
                "bank checksum or version mismatch")
        require(set(bank["profiles"]) == set(KEYS) and all(bank["trained"][k] > 0 for k in KEYS),
                "untrained or unexpected specialization")
        name = meta["batch"]
        require(re.fullmatch(r"batch-\d{8}-\d{6}", name) and name not in batches, "duplicate or bad batch")
        batches.add(name)
        logs = folder.parents[2] / "pvp-cross-59" / name
        exit_info = read(logs / "exit.json")
        require(exit_info["exit"] == 0 and exit_info["online"] == [], "unclean native exit")
        runs = [read(f) for f in folder.glob(folder.name + "[0-9]*.json")]
        runs = [r for r in runs if r["batch"] == name]
        require(len(runs) == 1 and runs[0]["policy"] == "eval", "missing eval receipt")
        run = runs[0]
        keys = state["keys"]
        require(run["profiles"] == meta["profiles"] == keys and len(keys) == 4 and
                run["binary"] == exit_info["binary"] and run["initial"] == state["sha"] and
                meta["pairs"] == run["count"] > 0 and
                state["seeds"] == list(range(run["seed"], run["seed"] + run["count"])),
                "incomplete eval receipt")
        current = (logs / "terrain.txt").read_bytes()
        if bank_hash is None:
            bank_hash, terrain, binary = state["sha"], current, run["binary"]
        require((state["sha"], current, run["binary"]) == (bank_hash, terrain, binary),
                "cannot mix versions, terrain or native builds")
        coverage.update(keys)
        seen = set()
        for seed in state["seeds"]:
            pair = read(folder / ("pair-%d.json" % seed))
            require(len(pair) == 2, "incomplete side swap")
            for side, game in enumerate(pair):
                require(game["source"] == bank_hash and game["profiles"] == keys and
                        (game["seed"], game["swap"]) == (seed, side) and
                        game["k"] not in seen and game["outcome"] in (-1, 0, 1) and
                        (game["outcome"] or game["ms"] == 300000), "inconsistent game")
                seen.add(game["k"])
                fight = logs / ("fight%04d" % game["k"])
                score = read(fight / "score.json")
                reply = read(fight / "reply.json")
                require(reply["ok"] and reply["terminal"] and reply["scopeLevel"] == score["scope"] == 0
                        and score["d"] == side and
                        all(score[k] == game[k] for k in ("seed", "ms", "outcome")),
                        "invalid or incomplete scope=0 evaluation")
                require({"A": 1, "B": -1, None: 0}[reply["winner"]] == game["outcome"] and
                        bool(game["outcome"]) == reply["nativeEnd"] and
                        reply["elapsed"] == game["ms"] and 0 < game["ms"] <= 300000,
                        "native result mismatch")
                games.append(game)
    require(coverage == set(KEYS), "missing evaluation roles: " + str(sorted(set(KEYS) - coverage)))
    tables = [bank["profiles"][key] for key in KEYS]
    weights = encode(tables).encode()
    manifest = dict(format="nagrand-candidate-2", epoch=bank["version"], roles=ROLES,
                    features=32, scope=0, map_id=559, bracket="2v2", limit_ms=300000,
                    action_ms=500, movement_ms=1000, action_counts=[len(t) for t in tables],
                    bank_sha256=bank_hash, terrain_sha256=digest(terrain), weights_sha256=digest(weights),
                    lab_binary_sha256=binary, records_sha256=digest(encode(games).encode()),
                    games=len(games), timeouts=sum(g["outcome"] == 0 for g in games))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("manifest.json", encode(manifest))
        archive.writestr("frozen.json", weights)
    target = output / bank_hash
    target.mkdir(parents=True, exist_ok=True)
    atomic(target / "terrain.txt", terrain)
    build(io.BytesIO(buf.getvalue()), target / "terrain.txt", [1], "shadow")
    atomic(target / "candidate.zip", buf.getvalue())
    return target


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("evaluations", type=Path, nargs="+")
    args = parser.parse_args()
    print(export(args.evaluations, args.output))
