#!/usr/bin/env python3
"""Exercise real save publication and startup recovery in separate processes."""

import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def run(executable, profile, command, argument, status=0):
    result = subprocess.run(
        [executable, profile, command, argument],
        capture_output=True, text=True, timeout=8, check=False,
    )
    if result.returncode != status:
        raise RuntimeError(
            f"{command} {argument} exited {result.returncode}, expected {status}\n"
            f"{result.stdout}{result.stderr}"
        )


def check(executable):
    cases = (
        ("before ready publication", "old"),
        ("after ready publication", "new"),
        ("after moving out the previous save", "new"),
        ("after installing the new save", "new"),
        ("after rotating the backup", "new"),
    )
    for phase, (label, generation) in enumerate(cases, 1):
        with TemporaryDirectory(prefix="lab-save-recovery-") as directory:
            run(executable, directory, "seed", "-")
            run(executable, directory, "interrupt", str(phase), 80 + phase)
            profile = Path(directory) / "profile"
            for _ in range(2):
                run(executable, directory, "verify", generation)
                tx = profile / "save-tx"
                if any(tx.iterdir()):
                    raise RuntimeError(f"{label} left transaction entries in {tx}")
                if generation == "new":
                    backups = (profile / "save-backup").glob("*/slot_00")
                    pairs = [(slot.joinpath("a.bin").read_bytes(),
                              slot.joinpath("b.bin").read_bytes()) for slot in backups]
                    if pairs != [(b"old-a", b"old-b")]:
                        raise RuntimeError(f"{label} did not retain exactly one complete previous save")
            print(f"PASS {label}, recovered {generation} generation twice")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    check(parser.parse_args().executable.resolve())


if __name__ == "__main__":
    main()
