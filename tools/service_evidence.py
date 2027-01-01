#!/usr/bin/env python3
"""Record exact platform-service coverage and clean input/binary identities."""
import argparse
import json
from pathlib import Path
from hosted_evidence import artifact, build_configuration, command, junit_summary

BINARIES = {f"upstream_{name}_contract": f"{name}_contract" for name in (
    "file_atomic", "file_atomic_failure", "process_service", "process_service_temp_root",
    "clock_conversion",
    "clock_failure", "fs_mutation", "fs_mutation_failure", "path_service", "path_failure",
    "append", "append_failure", "file_map", "file_map_failure")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tests = junit_summary(args.build / "services.xml", BINARIES)
    reference = root / "refs/pc-recomp"
    pin = json.loads((root / "sources.lock.json").read_text())["sources"]["pc-recomp"]["commit"]
    if command("git", "-C", str(reference), "rev-parse", "HEAD") != pin:
        raise ValueError("Unexpected reference revision")
    if command("git", "-C", str(reference), "status", "--porcelain"):
        raise ValueError("Reference modified")
    if command("git", "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Tracked input changed")
    inputs = set((root / "src/platform").glob("*"))
    inputs.update(root / "tests" / f"{name}.c" for name in BINARIES.values())
    inputs.update(root / path for path in (
        "CMakeLists.txt", ".github/workflows/platform-services.yml", "sources.lock.json",
        "tools/service_evidence.py", "tools/hosted_evidence.py", "tools/check_host_cpu.py"))
    inputs.add(reference / "runtime/platform/platform.h")
    report = {
        "schema": 1, "source_commit": command("git", "rev-parse", "HEAD"),
        "reference_commit": pin, "tests": tests,
        "compiler": command("clang", "--version").splitlines()[0],
        "build_configuration": build_configuration(args.build / "CMakeCache.txt"),
        "inputs": [{"path": str(path.relative_to(root)), **artifact(path)} for path in sorted(inputs) if path.is_file()],
        "binaries": [artifact(args.build / name) for name in sorted(BINARIES.values())],
        "repetitions_requested": 20,
        "limitations": "Hosted synthetic contracts, not PS4 execution or power-loss simulation. "
            "JUnit retains final outcomes; LastTest.log retains repetition output.",
    }
    (args.build / "evidence.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"PASS exact {len(tests)} service contracts and clean input/binary hashes")


if __name__ == "__main__":
    main()
