#!/usr/bin/env python3
"""Recover the exact legacy runtime into a NEW private directory; no game inputs.

Never invokes upstream scripts, SDK installation, packaging or deployment.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASE = "f44d1424442a80d35c0a04f30ec15a71efa55796"
MIRROR = "https://github.com/BluetufieBugado/SuperMarioWonderRecomp.git"


def run(*args, cwd=None):
    return subprocess.check_output(args, cwd=cwd, text=True, stderr=subprocess.STDOUT).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--destination", type=Path, required=True)
    args = parser.parse_args()
    destination = args.destination.resolve()
    if destination.exists():
        raise ValueError("Destination must not exist; existing work is never reset or patched")
    port = ROOT / "refs/ps4-port"
    lock = json.loads((ROOT / "sources.lock.json").read_text())["sources"]["ps4-port"]
    if run("git", "rev-parse", "HEAD", cwd=port) != lock["commit"] or run("git", "status", "--porcelain", cwd=port):
        raise ValueError("PS4 reference must match its clean pinned revision")
    patch = port / "patches/totk-ps4.patch"
    if (port / "patches/BASE.txt").read_text().strip() != BASE:
        raise ValueError("Unexpected legacy base")
    destination.mkdir(parents=True)
    run("git", "init", str(destination))
    run("git", "remote", "add", "origin", MIRROR, cwd=destination)
    run("git", "fetch", "--depth=1", "origin", BASE, cwd=destination)
    run("git", "checkout", "--detach", "FETCH_HEAD", cwd=destination)
    if run("git", "rev-parse", "HEAD", cwd=destination) != BASE:
        raise ValueError("Fetched base mismatch")
    run("git", "apply", "--check", str(patch), cwd=destination)
    run("git", "apply", str(patch), cwd=destination)
    report = {"schema": 1, "base": BASE, "mirror": MIRROR,
              "port_commit": lock["commit"], "patch_sha256": hashlib.sha256(patch.read_bytes()).hexdigest(),
              "base_tree": run("git", "rev-parse", "HEAD^{tree}", cwd=destination),
              "status": run("git", "status", "--porcelain", cwd=destination),
              "limitations": "Exact-base patch application only. No SDK build, game boot, regression safety or performance claim. Read CONTRIBUTING.md before further changes."}
    (destination / "recovery-evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"PASS exact-base recovery: {BASE}; patch {report['patch_sha256']}")


if __name__ == "__main__":
    main()
