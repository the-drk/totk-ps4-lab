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


def verify(executable, directory, label, generation, backup_lost=False):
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
            expected = [] if backup_lost else [(b"old-a", b"old-b")]
            if pairs != expected:
                raise RuntimeError(f"{label}: previous-save backups {pairs}, expected {expected}")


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
            verify(executable, directory, label, generation)
            print(f"PASS {label}, recovered {generation} generation twice")

    # A returned error rather than process death. The guest still sees success.
    failures = (
        (2, "staging rename error", "old"),
        (3, "move-aside rename error", "new"),
        (4, "install rename error", "new"),
        (5, "backup rename error", "new"),
        (9, "every rename failing, as on the current PS4 adapter", "old"),
    )
    for point, label, generation in failures:
        with TemporaryDirectory(prefix="lab-save-failure-") as directory:
            run(executable, directory, "seed", "-")
            run(executable, directory, "fail", str(point))
            # Upstream deletes the replaced save when it cannot move it to backup.
            verify(executable, directory, label, generation, backup_lost=point == 5)
            print(f"PASS {label}, restart loads {generation} generation twice")
    # Published renames that report failure: the second commit cannot reuse the
    # first one's ready-<n> name, so only the first survives.
    with TemporaryDirectory(prefix="lab-save-unsynced-") as directory:
        run(executable, directory, "seed", "-")
        run(executable, directory, "unsynced", "-")
        for _ in range(2):
            run(executable, directory, "verify", "new")
        print("PASS renames published but reported failed, the later commit is lost")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    check(parser.parse_args().executable.resolve())


if __name__ == "__main__":
    main()
