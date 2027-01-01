"""Offline tests. No SSH or server process is used."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import arena_export as export
import arena_sync as sync
from arena_model import build, digest, encode


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(encode(data).encode())


class Local(sync.Server):
    def run(self, command, data=b""):
        return subprocess.run(["bash", "-c", self.cd + command], input=data,
                              stdout=subprocess.PIPE, check=True).stdout


class SyncTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.output = root / "packages"
        self.server = root
        keys = export.KEYS
        weights = {str(i): [0.] * 32 for i in [0, *range(200, 209), 210, 211, 212]}
        bank = dict(version=8, trained=dict.fromkeys(keys, 1), profiles=dict.fromkeys(keys, weights))
        sha = digest(encode(bank).encode())
        self.folders = []
        for n, roles in enumerate([keys[:4], keys[2:]]):
            folder = root / "f9arena" / "phase38" / ("eval%d" % n)
            self.folders.append(folder)
            name = "batch-20270101-21020%d" % n
            logs = root / "pvp-cross-59" / name
            save(folder / "state.json", dict(learn=[], model="bank-00001.json", seeds=[1],
                                             sha=sha, initial=sha, keys=roles))
            save(folder / "bank-00001.json", bank)
            save(folder / "closed.json", dict(offline=True, reset=True))
            save(folder / "training.json", dict(batch=name, profiles=roles, model=sha, version=8, pairs=1))
            save(folder / (folder.name + "123.json"), dict(policy="eval", binary="test", profiles=roles,
                                                         seed=1, count=1, initial=sha, batch=name))
            save(logs / "exit.json", dict(exit=0, online=[], binary="test"))
            grid = ["[NAMAP] 559 169 0 0 0 28561 1"]
            grid.extend("[NAFLOOR] %s" % i + " 0"*169 for i in range(-84, 85))
            (logs / "terrain.txt").write_text("\n".join(grid))
            pair = []
            for side in range(2):
                game = dict(k=side+2, seed=1, source=sha, profiles=roles, ms=5000, swap=side, outcome=1)
                pair.append(game)
                fight = logs / ("fight%04d" % game["k"])
                save(fight / "score.json", dict(game, scope=0, d=side))
                save(fight / "reply.json", dict(ok=True, terminal=True, scopeLevel=0,
                                                winner="A", nativeEnd=True, elapsed=5000))
            save(folder / "pair-1.json", pair)

    def test_export(self):
        with self.assertRaises(ValueError):
            export.export(self.folders[:1], self.output)
        folder = export.export(self.folders, self.output)
        key, shadow = build(folder / "candidate.zip", folder / "terrain.txt", [77], "shadow")
        self.assertEqual(sync.report(shadow)["roles"], export.ROLES)
        active = sync.promote(shadow, key)
        self.assertEqual(sync.report(active)["weights"], sync.report(shadow)["weights"])
        with self.assertRaises(ValueError):
            sync.promote(shadow, "0"*64)
        state = self.folders[0] / "state.json"
        save(state, dict(json.loads(state.read_bytes()), learn=["8.9"]))
        with self.assertRaises(ValueError):
            export.export(self.folders, self.output)

    @unittest.skipUnless(os.name == "posix", "Linux publication commands")
    def test_switch(self):
        folder = export.export(self.folders, self.output)
        key, shadow = build(folder / "candidate.zip", folder / "terrain.txt", [77], "shadow")
        server = Local("unused", str(self.server), None)
        off = b"off\n"
        (self.server / "active.json").write_bytes(off)
        self.assertEqual(server.install(off, shadow)["mode"], "shadow")
        active = sync.promote(shadow, key)
        self.assertEqual(server.install(shadow, active)["mode"], "active")
        with self.assertRaises(subprocess.CalledProcessError) as e:
            server.install(shadow, off)
        self.assertEqual(e.exception.returncode, 21)
        self.assertEqual(server.read(), active)
        server.install(active, server.read(key))
        self.assertEqual(server.read(), shadow)
        server.install(shadow, off)
        self.assertEqual(server.read(), off)


if __name__ == "__main__":
    unittest.main()
