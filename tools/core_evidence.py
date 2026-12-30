#!/usr/bin/env python3
"""Retain exact experimental runtime coverage, clean inputs and binary identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary

BINARIES = {
    "experimental_native_image16_contract": "native_image16_contract",
    "experimental_native_image16_failure_contract": "native_image16_failure_contract",
    "experimental_native_dispatch16_contract": "native_dispatch16_contract",
    "experimental_native_dispatch16_failure_contract": "native_dispatch16_failure_contract",
    "experimental_native_patch16_contract": "native_patch16_contract",
    "experimental_native_patch16_failure_contract": "native_patch16_failure_contract",
    "experimental_native_vm16_dispatch_contract": "native_vm16_dispatch_contract",
    "experimental_native_dirty16_contract": "native_dirty16_contract",
    "experimental_native_layout16_contract": "native_layout16_contract",
    "experimental_native_vm16_contract": "native_vm16_contract",
    "experimental_native_vm16_epoch_contract": "native_vm16_epoch_contract",
    "experimental_native_vm16_io_contract": "native_vm16_io_contract",
    "experimental_native_io_queue16_contract": "native_io_queue16_contract",
    "experimental_native_vm16_fault_control": "native_vm16_fault_control",
    "experimental_native_vm16_failure_contract": "native_vm16_failure_contract",
    "experimental_fiber_contract": "fiber_contract",
    "experimental_fiber_tsan_contract": "fiber_tsan_contract",
    "experimental_fiber_guard_contract": "fiber_guard_contract",
    "experimental_intr_contract": "intr_contract",
    "experimental_signal_context_contract": "signal_context_contract",
    "upstream_thread_identity_contract": "thread_identity_contract",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tests = junit_summary(args.build / "core.xml", BINARIES)
    reference = root / "refs/pc-recomp"
    pin = json.loads((root / "sources.lock.json").read_text())["sources"]["pc-recomp"]["commit"]
    if command("git", "-C", str(reference), "rev-parse", "HEAD") != pin:
        raise ValueError("Unexpected reference revision")
    if command("git", "-C", str(reference), "status", "--porcelain"):
        raise ValueError("Reference modified")
    if command("git", "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Tracked input changed")
    inputs = set((root / "src/experimental").glob("*"))
    for pattern in ("native_image16*", "native_dispatch16*", "native_patch16*", "native_dirty16*", "native_layout16*", "native_vm16*", "native_io_queue16*", "fiber*", "intr*", "signal_context*", "thread_identity*"):
        inputs.update((root / "tests").glob(pattern))
    inputs.update(root / path for path in (
        "src/platform/thread_identity_posix.c", "src/platform/time_posix.c", "src/platform/file_posix.c",
        "CMakeLists.txt", ".github/workflows/core-runtime.yml", "tools/core_evidence.py",
        "tools/hosted_evidence.py", "sources.lock.json"))
    inputs.add(reference / "runtime/platform/platform.h")
    report = {
        "schema": 1, "source_commit": command("git", "rev-parse", "HEAD"),
        "reference_commit": pin, "tests": tests,
        "build_configuration": build_configuration(args.build / "CMakeCache.txt"),
        "compiler": command("clang", "--version").splitlines()[0],
        "inputs": [{"path": str(path.relative_to(root)), **artifact(path)} for path in sorted(inputs) if path.is_file()],
        "binaries": [artifact(args.build / name) for name in sorted(BINARIES.values())],
        "repetitions_requested": 20,
        "limitations": "Hosted original synthetic contracts; JUnit retains final outcomes, not each repetition. "
            "Native-page API is not pinned 4 KiB compatibility. No PS4 execution, game boot or FPS evidence.",
    }
    (args.build / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"PASS exact {len(tests)}-contract core coverage and clean input/binary hashes")


if __name__ == "__main__":
    main()
