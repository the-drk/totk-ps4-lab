#!/usr/bin/env python3
"""Retain exact synchronization/lifecycle sanitizer coverage and identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary

RACES = {
    "experimental_vm_epoch_contract",
    "upstream_thread_identity_contract",
    "experimental_fiber_tsan_contract",
    "experimental_native_dispatch16_contract",
    "experimental_native_patch16_contract",
    "experimental_native_io_queue16_contract",
}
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
             "src/experimental/fiber_posix.c", "src/experimental/fiber_switch_x86_64.S",
             "src/experimental/native_dispatch16.c", "src/experimental/native_dispatch16.h",
             "src/experimental/native_patch16.c", "src/experimental/native_patch16.h",
             "src/experimental/native_io_queue16.c", "src/experimental/native_io_queue16.h",
             "src/experimental/native_image16.c", "src/experimental/native_image16.h",
             "src/experimental/native_layout16.c", "src/experimental/native_layout16.h",
             "src/experimental/native_dirty16.c", "src/experimental/native_dirty16.h",
             "src/experimental/native_invalidate16.c", "src/experimental/native_invalidate16.h",
             "src/experimental/native_vm16.c", "src/experimental/native_vm16.h",
             "src/platform/thread_identity_posix.c", "src/platform/file_posix.c",
             "src/platform/time_posix.c", "tests/vm_epoch_contract.c",
             "tests/vm_epoch_failure_contract.c", "tests/thread_identity_contract.c",
             "tests/fiber_tsan_contract.c", "tests/fiber_abi_x86_64.S",
             "tests/native_dispatch16_contract.c", "tests/native_patch16_contract.c",
             "tests/native_io_queue16_contract.c",
             "CMakeLists.txt", ".github/workflows/core-races.yml", "sources.lock.json",
             "tools/race_evidence.py", "tools/hosted_evidence.py", "refs/pc-recomp/runtime/platform/platform.h"]
    report = {
        "schema": 1, "source_commit": command("git", "rev-parse", "HEAD"), "reference_commit": pin,
        "races": junit_summary(args.races / "races.xml", RACES),
        "lifecycle": junit_summary(args.lifecycle / "lifecycle.xml", LIFECYCLE),
        "race_configuration": build_configuration(args.races / "CMakeCache.txt"),
        "lifecycle_configuration": build_configuration(args.lifecycle / "CMakeCache.txt"),
        "inputs": [{"path": path, **artifact(root / path)} for path in paths],
        "binaries": [artifact(args.races / name) for name in (
                "vm_epoch_contract", "thread_identity_contract", "fiber_tsan_contract",
                "native_dispatch16_contract", "native_patch16_contract", "native_io_queue16_contract")]
            + [artifact(args.lifecycle / "vm_epoch_failure_contract")],
        "repetitions_requested": 20,
        "limitations": "TSan covers ordinary synchronization, clock lifetime, annotated SysV fiber "
            "migrations, native dispatch and patch transactions, and queued native IO without intentional SIGSEGV/SIGUSR2; "
            "no VM fault handlers, signal interruption handlers, PS4 execution or game performance. "
            "JUnit retains final outcomes, not each repetition.",
    }
    (args.races / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS exact race/lifecycle coverage with clean source and binary identities")


if __name__ == "__main__":
    main()
