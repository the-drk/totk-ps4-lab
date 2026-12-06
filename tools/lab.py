#!/usr/bin/env python3
"""Standard-library-only workspace checks. Never reads keys or game data."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
LOCK = ROOT / "sources.lock.json"
BLOCKED_DIRS = {"refs", "build", "out", "private", "generated"}
BLOCKED_SUFFIXES = {".keys", ".nsp", ".xci", ".nsz", ".xcz", ".nca", ".nso",
                    ".pkg", ".oelf", ".elf", ".bin", ".sav", ".spv"}


def run(args, cwd=None):
    return subprocess.check_output(args, cwd=cwd, text=True, stderr=subprocess.PIPE).strip()


def lock_sources():
    data = json.loads(LOCK.read_text(encoding="utf-8"))
    if data["schema"] != 1:
        raise ValueError("Unsupported lock schema")
    for name, source in data["sources"].items():
        if not re.fullmatch(r"[a-z0-9-]+", name):
            raise ValueError("Invalid source name")
        if not re.fullmatch(r"[0-9a-f]{40}", source["commit"]):
            raise ValueError("Sources must use full commit IDs")
        if not source["url"].startswith("https://github.com/"):
            raise ValueError("Only reviewed GitHub sources are supported")
    return data["sources"]


def blocked_path(name):
    path = PurePosixPath(name.replace("\\", "/"))
    return (bool(BLOCKED_DIRS.intersection(path.parts))
            or path.suffix.lower() in BLOCKED_SUFFIXES
            or path.name == "config.local.json")


def guard():
    # Index only: ignored private directories are never opened or scanned.
    names = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
    rejected = [name for name in names if name and blocked_path(name)]
    if rejected:
        raise ValueError("Forbidden tracked paths: " + ", ".join(rejected))
    lock_sources()
    print("PASS tracked-path guard and source lock (not a complete content/license audit)")


def fetch_source(name):
    source = lock_sources()[name]
    target = ROOT / "refs" / name
    if target.exists():
        # Never checkout, reset, patch, fetch into, or otherwise alter an existing reference.
        if not (target / ".git").exists():
            raise ValueError(f"Existing non-repository path: {target}")
        if run(["git", "rev-parse", "HEAD"], target) != source["commit"]:
            raise ValueError(f"Existing reference revision differs: {target}")
        if run(["git", "status", "--porcelain"], target):
            raise ValueError(f"Existing reference has modifications: {target}")
        print(f"Already pinned: {name}")
        return
    target.mkdir(parents=True)
    subprocess.run(["git", "init", str(target)], check=True)
    subprocess.run(["git", "remote", "add", "origin", source["url"]], cwd=target, check=True)
    subprocess.run(["git", "fetch", "--depth=1", "origin", source["commit"]], cwd=target, check=True)
    subprocess.run(["git", "checkout", "--detach", "FETCH_HEAD"], cwd=target, check=True)
    if run(["git", "rev-parse", "HEAD"], target) != source["commit"]:
        raise ValueError("Fetched revision mismatch")
    print(f"Pinned reference: {name}; no upstream scripts executed")


def git_state(path):
    head = subprocess.run(["git", "rev-parse", "--verify", "HEAD"], cwd=path,
                          text=True, capture_output=True)
    return {"head": head.stdout.strip() if head.returncode == 0 else None,
            "status": run(["git", "status", "--porcelain", "--untracked-files=normal"], path)}


def doctor(kit, require_ps4=False):
    checks = {tool: shutil.which(tool) for tool in ("git", "python3", "cmake", "ninja", "clang-21", "ld.lld-21")}
    sdk = Path(os.environ.get("OPENORBIS", "/opt/pacbrew/ps4/openorbis"))
    sysroot = Path(os.environ.get("PS4_SYSROOT", str(Path.home() / "ps4kit-build/sysroot")))
    required = [kit / "ps4-kit.cmake", kit / "toolchain/env.sh", sdk / "include",
                sdk / "bin/create-fself", sysroot / "include/c++/v1", sysroot / "lib/libc++.a"]
    missing = [str(p) for p in required if not p.exists()]
    report = {"tools": checks, "kit": str(kit), "missing_ps4_paths": missing,
              "kit_state": git_state(kit) if (kit / ".git").exists() else None,
              "note": "Mesa is not required by this CPU probe. No game build is implemented."}
    print(json.dumps(report, indent=2))
    if require_ps4:
        if missing or any(value is None for value in checks.values()):
            raise ValueError("PS4 probe prerequisites are incomplete")
        expected = lock_sources()["ps4-kit"]["commit"]
        if not report["kit_state"] or report["kit_state"]["head"] != expected:
            raise ValueError("PS4 kit revision does not match sources.lock.json")


def provenance(kit, output):
    state = git_state(kit)
    diff = subprocess.check_output(["git", "diff", "HEAD", "--binary"], cwd=kit)
    # Record hashes, not contents, of untracked kit inputs. No private game directories scanned.
    untracked = subprocess.check_output(["git", "ls-files", "--others", "--exclude-standard", "-z"], cwd=kit)
    untracked_hashes = {}
    for raw in untracked.decode().split("\0"):
        if raw:
            p = kit / raw
            if p.is_file():
                untracked_hashes[raw] = hashlib.sha256(p.read_bytes()).hexdigest()
    report = {"schema": 1, "source_lock_sha256": hashlib.sha256(LOCK.read_bytes()).hexdigest(),
              "kit": state, "kit_diff_sha256": hashlib.sha256(diff).hexdigest(),
              "kit_untracked_sha256": untracked_hashes,
              "compiler": run(["clang-21", "--version"]),
              "workspace": git_state(ROOT),
              "limitations": "SDK/sysroot binaries are not pinned or hashed; not a reproducible build attestation."}
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote build provenance to {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("guard")
    fetch = commands.add_parser("fetch")
    fetch.add_argument("source", choices=sorted(lock_sources()))
    for name in ("doctor", "provenance"):
        command = commands.add_parser(name)
        default_kit = os.environ.get("PS4_KIT", str(Path.home() / "ps4-kit"))
        command.add_argument("--kit", type=Path, default=Path(default_kit))
        if name == "doctor":
            command.add_argument("--require-ps4", action="store_true")
        else:
            command.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "guard":
            guard()
        elif args.command == "fetch":
            fetch_source(args.source)
        elif args.command == "doctor":
            doctor(args.kit.resolve(), args.require_ps4)
        else:
            provenance(args.kit.resolve(), args.output.resolve())
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
