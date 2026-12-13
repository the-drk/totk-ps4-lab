#!/usr/bin/env python3
"""Bounded real hostfn fatal paths, never accept sanitizer exits as proof."""
import argparse
import json
from pathlib import Path
import subprocess

CASES = {
    "null-name": "hostfn_register: empty entry",
    "null-function": "hostfn_register: empty entry",
    "late-register": "after hostfn_seal",
    "late-override": "after ldr_load",
    "override-full": "hostfn_add_override: more than 64",
    "negative-args": "rt_call: -1 arguments",
    "excess-args": "rt_call: 9 arguments",
    "original-outside": "not inside an observer with a guest definition",
    "original-unaligned": "not inside an observer with a guest definition",
    "original-plain": "not inside an observer with a guest definition",
    "sentinel": "guest code jumped to the host return address",
    "bad-entry": "no host function registered there",
    "slots-full": "hostfn_register: more than 4096 host functions",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    # Positive control for the weak ELF bounds when no linker sections exist.
    empty = subprocess.run([str(args.executable.resolve()), "empty-linker-tables"],
                           capture_output=True, text=True, timeout=15)
    if empty.returncode != 0:
        raise SystemExit(f"FAIL absent ELF section bounds: {empty.returncode}\n{empty.stderr}")
    results = []
    for name, diagnostic in CASES.items():
        process = subprocess.run([str(args.executable.resolve()), name], capture_output=True, text=True, timeout=15)
        (args.output / f"{name}.log").write_text(process.stdout + process.stderr)
        if process.returncode != 70 or "FATAL: " not in process.stderr or diagnostic not in process.stderr:
            raise SystemExit(f"FAIL {name}: exit {process.returncode}, expected {diagnostic!r}\n{process.stderr}")
        results.append({"case": name, "exit": 70, "diagnostic": diagnostic})
    (args.output / "fatal-controls.json").write_text(json.dumps(results, indent=2) + "\n")
    print(f"PASS {len(results)} real host registry fatal controls")


if __name__ == "__main__":
    main()
