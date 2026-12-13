#!/usr/bin/env python3
"""Run real dispatcher fatal paths in separate bounded asset-free processes."""
import argparse
import json
from pathlib import Path
import subprocess

CASES = {
    "zero-modules": "rt_dispatch_init: 0 modules",
    "too-many-modules": "rt_dispatch_init: 17 modules",
    "empty": "no functions in any module",
    "duplicate": "not strictly ascending",
    "unsorted": "misaligned or outside the module",
    "misaligned": "misaligned or outside the module",
    "outside": "misaligned or outside the module",
    "null-function": "is NULL",
    "overlap": "modules synthetic and overlap overlap",
    "huge-span": "flat table allows",
    "host-inside": "lies inside module synthetic",
    "host-zero": "bad entry",
    "host-misaligned": "bad entry",
    "host-null": "bad entry",
    "host-duplicate": "registered twice",
    "host-full": "more than 4096 host functions",
    "before-init": "before rt_dispatch_init",
    "double-init": "rt_dispatch_init called twice",
    "register-late": "after rt_dispatch_init",
    "missing-misaligned": "misaligned address",
    "missing-hole": "not a function start",
    "missing-outside": "outside every module, no host function registered",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    results = []
    for name, expected in CASES.items():
        process = subprocess.run([str(args.executable.resolve()), name],
                                 capture_output=True, text=True, timeout=15)
        (args.output / f"{name}.log").write_text(process.stdout + process.stderr)
        if process.returncode != 70 or f"FATAL: " not in process.stderr or expected not in process.stderr:
            raise SystemExit(f"FAIL {name}: exit={process.returncode}, expected diagnostic={expected!r}\n{process.stderr}")
        results.append({"case": name, "exit": process.returncode, "diagnostic": expected})
    (args.output / "fatal-controls.json").write_text(json.dumps(results, indent=2) + "\n")
    print(f"PASS {len(results)} real runtime dispatcher fatal controls")


if __name__ == "__main__":
    main()
