#!/usr/bin/env python3
"""Validate exact dispatcher coverage and retain original/pinned input identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary
from check_runtime_dispatch import CASES
from check_runtime_hostfn import CASES as HOST_CASES

REQUIRED = {f"upstream_runtime_{unit}_{profile}_{mode}"
            for unit in ("dispatch", "hostfn") for profile in ("mode", "native_page") for mode in range(3)} | {
    "upstream_runtime_dispatch_reject", "upstream_runtime_hostfn_reject",
    "upstream_memory_alloc_contract", "upstream_memory_alloc_failure_contract"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tests = junit_summary(args.build / "dispatch.xml", REQUIRED)
    reference = root / "refs/pc-recomp"
    lock = json.loads((root / "sources.lock.json").read_text())["sources"]["pc-recomp"]["commit"]
    actual = command("git", "-C", str(reference), "rev-parse", "HEAD")
    if actual != lock or command("git", "-C", str(reference), "status", "--porcelain"):
        raise ValueError("Reference differs from clean pinned source")
    if command("git", "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Tracked laboratory inputs changed")
    controls = json.loads((args.build / "dispatch-fatal-controls/fatal-controls.json").read_text())
    expected = [{"case": name, "exit": 70, "diagnostic": diagnostic} for name, diagnostic in CASES.items()]
    if controls != expected:
        raise ValueError("Incomplete fatal controls")
    host_controls = json.loads((args.build / "hostfn-fatal-controls/fatal-controls.json").read_text())
    if host_controls != [{"case": name, "exit": 70, "diagnostic": text} for name, text in HOST_CASES.items()]:
        raise ValueError("Incomplete host registry fatal controls")
    inputs = [reference / "runtime/dispatch.c", root / "src/platform/memory_alloc_posix.c",
              root / "tests/runtime_native_page_support.c",
              reference / "runtime/hostfn.c", *sorted((root / "tests").glob("runtime_hostfn*.c")),
              *sorted((root / "tests").glob("runtime_dispatch*.c")),
              *sorted((root / "tests").glob("memory_alloc*.c"))]
    binaries = [args.build / name for name in ("runtime_dispatch_contract", "runtime_dispatch_reject",
                                              "memory_alloc_contract", "memory_alloc_failure_contract",
                                              "runtime_hostfn_contract", "runtime_hostfn_reject",
                                              "runtime_dispatch_native_page", "runtime_hostfn_native_page")]
    report = {"schema": 1, "source_commit": command("git", "rev-parse", "HEAD"),
              "reference_commit": actual, "tests": tests, "fatal_controls": controls,
              "hostfn_fatal_controls": host_controls,
              "build_configuration": build_configuration(args.build / "CMakeCache.txt"),
              "compiler": command("clang", "--version").splitlines()[0],
              "inputs": [artifact(path) for path in inputs], "binaries": [artifact(path) for path in binaries],
              "repetitions_requested": 10,
              "limitations": "Hosted synthetic functions; scheduler/log/loading fixtures are test-only. "
                  "JUnit retains final outcomes, not each repetition. No SDK, console or game boot proof."}
    (args.build / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS exact executable coverage, fatal controls and clean pinned identities")


if __name__ == "__main__":
    main()
