#!/usr/bin/env python3
"""Retain exact synchronization/lifecycle sanitizer coverage and identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary

RACES = {"experimental_vm_epoch_contract", "upstream_thread_identity_contract"}
LIFECYCLE = {"experimental_vm_epoch_failure_contract"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--races", type=Path, required=True)
    parser.add_argument("--lifecycle", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    pin = json.loads((root / "sources.lock.json").read_text())["sources"]["pc-recomp"]["commit"]
    reference = root / "refs/pc-recomp"
    if command("git", "-C", str(reference), "rev-parse", "HEAD") != pin:
        raise ValueError("Unexpected reference revision")
    if command("git", "-C", str(reference), "status", "--porcelain"):
        raise ValueError("Reference modified")
    if command("git", "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Tracked input changed")
    paths = ["src/experimental/vm_epoch.c", "src/experimental/vm_epoch.h",
             "src/platform/thread_identity_posix.c", "tests/vm_epoch_contract.c",
             "tests/vm_epoch_failure_contract.c", "tests/thread_identity_contract.c",
             "CMakeLists.txt", ".github/workflows/core-races.yml", "sources.lock.json",
             "tools/race_evidence.py", "tools/hosted_evidence.py", "refs/pc-recomp/runtime/platform/platform.h"]
    report = {
        "schema": 1, "source_commit": command("git", "rev-parse", "HEAD"), "reference_commit": pin,
        "races": junit_summary(args.races / "races.xml", RACES),
        "lifecycle": junit_summary(args.lifecycle / "lifecycle.xml", LIFECYCLE),
        "race_configuration": build_configuration(args.races / "CMakeCache.txt"),
        "lifecycle_configuration": build_configuration(args.lifecycle / "CMakeCache.txt"),
        "inputs": [{"path": path, **artifact(root / path)} for path in paths],
        "binaries": [artifact(args.races / name) for name in ("vm_epoch_contract", "thread_identity_contract")]
            + [artifact(args.lifecycle / "vm_epoch_failure_contract")],
        "repetitions_requested": 20,
        "limitations": "TSan covers ordinary synchronization and clock lifetime only; "
            "no VM faults, fiber annotations, signal handlers, PS4 execution or game performance. "
            "JUnit retains final outcomes, not each repetition.",
    }
    (args.races / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS exact race/lifecycle coverage with clean source and binary identities")


if __name__ == "__main__":
    main()
