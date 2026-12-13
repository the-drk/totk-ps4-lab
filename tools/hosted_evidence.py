#!/usr/bin/env python3
"""Record bounded asset-free hosted build/test evidence, never game contents."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

IO_TESTS = {f"upstream_{name}_contract" for name in (
    "file", "file_metadata", "file_failure", "stream", "scatter", "io_queue", "io_queue_failure", "rmutex", "rmutex_failure", "once", "vector_atomic")}
QUERY_TESTS = {f"upstream_fs_{name}_contract" for name in ("query", "query_failure", "directory")}


def junit_summary(path, required):
    root = ET.parse(path).getroot()
    cases = list(root.iter("testcase"))
    names = [case.get("name") for case in cases]
    if len(names) != len(set(names)):
        raise ValueError("Duplicate test names in JUnit evidence")
    if set(names) != set(required):
        raise ValueError(f"Unexpected test coverage: missing={sorted(set(required) - set(names))}, "
                         f"extra={sorted(set(names) - set(required))}")
    for case in cases:
        if any(case.find(tag) is not None for tag in ("failure", "error", "skipped")):
            raise ValueError(f"Non-passing test: {case.get('name')}")
        # CTest emits status=run; unknown status must not imply a pass.
        if case.get("status", "run") not in ("run", "passed"):
            raise ValueError("Unexpected test status")
    summary = []
    for case in cases:
        seconds = float(case.get("time", "0"))
        if not math.isfinite(seconds) or seconds < 0:
            raise ValueError("Invalid elapsed time in evidence")
        summary.append({"name": case.get("name"), "seconds": seconds})
    return summary


def artifact(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return {"name": path.name, "bytes": path.stat().st_size, "sha256": digest.hexdigest()}


def command(*args):
    return subprocess.check_output(args, text=True).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--optimization", choices=("0", "2", "3"), required=True)
    parser.add_argument("--repetitions", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--profile", choices=("io", "fs-query"), default="io")
    args = parser.parse_args()
    if not 1 <= args.repetitions <= 1000:
        parser.error("Repetitions must be bounded")
    required = IO_TESTS if args.profile == "io" else QUERY_TESTS
    tests = junit_summary(args.build / "stress.xml", required)
    root = Path(__file__).resolve().parents[1]
    binaries = [artifact(args.build / name.removeprefix("upstream_")) for name in sorted(required)]
    lock = json.loads((root / "sources.lock.json").read_text())
    report = {
        "schema": 1, "profile": args.profile, "source_commit": command("git", "rev-parse", "HEAD"),
        "source_dirty": bool(command("git", "status", "--porcelain", "--untracked-files=no")),
        "reference_commit": lock["sources"]["pc-recomp"]["commit"],
        "compiler": command(args.compiler, "--version").splitlines()[0],
        "optimization": f"-O{args.optimization}", "isa": "btver2, no AVX2/FMA",
        "repetitions_requested": args.repetitions, "tests": tests, "artifacts": binaries,
        "limitations": "Hosted synthetic I/O only; repetition count is a workflow assertion, "
                        "JUnit records final outcomes, not every repetition. No SDK or console validation."
    }
    if report["source_dirty"]:
        raise ValueError("Tracked sources changed during hosted validation")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"Recorded {len(tests)} passing hosted contracts and binary hashes")


if __name__ == "__main__":
    main()
