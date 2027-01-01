"""Publish an evaluated arena candidate to a running server over OpenSSH."""
import argparse
import json
from pathlib import Path, PurePosixPath
import re
import shlex
import subprocess
import sys

from arena_model import build, digest, encode, require


def version(data):
    if data == b"off\n":
        return "off", None
    require(0 < len(data) <= 8 * 1024**2, "invalid policy size")
    envelope = json.loads(data)
    key = digest(envelope["payload"].encode())
    require(key == envelope["sha256"], "corrupt policy")
    info = json.loads(envelope["payload"])
    require(digest(info["weights"].encode()) == info["manifest"]["weights_sha256"],
            "corrupt weights")
    return key, info


def report(data):
    key, info = version(data)
    result = {"file": key, "mode": "off"}
    if info:
        meta = info["manifest"]
        result.update(mode=info["mode"], bots=info["bots"], epoch=meta["epoch"],
                      roles=meta["roles"], weights=meta["weights_sha256"])
    return result


# Only stdin contains model data. The lock protects against another publisher.
# Retain the prior valid version before atomically replacing the active file.
INSTALL = r"""
set -eu
umask 077
exec 9>.publish.lock
flock -x 9
test ! -L active.json && test -f active.json || exit 20
echo "$1  active.json" | sha256sum --check --status || exit 21
mkdir -p versions
tmp=$(mktemp .candidate.XXXXXXXX)
trap 'rm -f -- "$tmp"' EXIT
cat >"$tmp"
echo "$2  $tmp" | sha256sum --check --status || exit 22
save() {
    if [ "$2" = off ]; then return; fi
    dst="versions/$2.json"
    if [ -e "$dst" ]; then
        cmp -s "$1" "$dst" || exit 23
    else
        ln "$1" "$dst"
    fi
}
save active.json "$3"
save "$tmp" "$4"
chmod --reference=active.json "$tmp"
mv -fT "$tmp" active.json
sha256sum active.json
"""


class Server:
    def __init__(self, host, directory, identity):
        require(host and not host.startswith("-"), "invalid SSH destination")
        require(PurePosixPath(directory).is_absolute() and directory != "/", "need a model directory")
        self.cd = "cd " + shlex.quote(directory) + " && "
        self.args = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
                     "-o", "ConnectTimeout=8"]
        if identity:
            self.args.extend(["-o", "IdentitiesOnly=yes", "-i", str(identity)])
        self.args.append(host)

    def run(self, command, data=b""):
        result = subprocess.run(self.args + [self.cd + command], input=data, stdout=subprocess.PIPE,
                                check=True, timeout=120)
        return result.stdout

    def read(self, key=None):
        if key is None:
            name = "active.json"
        else:
            require(re.fullmatch("[0-9a-f]{64}", key), "invalid version digest")
            name = "versions/" + key + ".json"
        data = self.run("head -c 8388609 " + name)
        actual, _ = version(data)
        require(key is None or key == actual, "version mismatch")
        return data

    def install(self, old, new):
        previous, _ = version(old)
        target, _ = version(new)
        if old != new:
            args = [digest(old), digest(new), previous, target]
            command = "bash -c " + shlex.quote(INSTALL) + " publish " + " ".join(args)
            receipt = self.run(command, new)
            require(receipt.split()[0].decode() == digest(new), "remote file hash mismatch")
        require(self.read() == new, "server changed during verification; check status")
        return dict(previous=previous, **report(new))


def promote(current, key):
    actual, policy = version(current)
    require(policy and actual == key and policy["mode"] == "shadow",
            "need the current shadow digest, check status")
    policy["mode"] = "active"
    payload = encode(policy)
    return encode(dict(sha256=digest(payload.encode()), payload=payload)).encode()


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--host", help="SSH alias or user@host")
    cli.add_argument("--directory", help="server directory containing active.json")
    cli.add_argument("--identity", type=Path)
    cmd = cli.add_subparsers(dest="action", required=True)
    for name in ("preview", "shadow"):
        p = cmd.add_parser(name)
        p.add_argument("package", type=Path)
        p.add_argument("terrain", type=Path)
        p.add_argument("--bots", nargs="+", type=int, required=True)
    for name in ("activate", "rollback"):
        cmd.add_parser(name).add_argument("digest")
    cmd.add_parser("off")
    cmd.add_parser("status")
    args = cli.parse_args()
    if args.action in ("preview", "shadow"):
        _, new = build(args.package, args.terrain, args.bots, "shadow")
        if args.action == "preview":
            return report(new)
    require(args.host and args.directory, "specify --host and --directory")
    server = Server(args.host, args.directory, args.identity)
    old = server.read()
    if args.action == "status":
        return report(old)
    if args.action == "activate":
        new = promote(old, args.digest)
    elif args.action == "rollback":
        new = server.read(args.digest)
    elif args.action == "off":
        new = b"off\n"
    return server.install(old, new)


if __name__ == "__main__":
    try:
        print(json.dumps(main(), indent=2))
    except subprocess.CalledProcessError as exc:
        sys.exit("SSH command failed (exit %s), check status before retrying" % exc.returncode)
    except (ValueError, OSError, KeyError, TypeError, subprocess.TimeoutExpired) as exc:
        sys.exit(str(exc))
