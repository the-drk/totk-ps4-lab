#!/usr/bin/env python3
"""Show that the pinned close accepts a racing double close and the backport rejects it."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def run(executable, directory, command):
    return subprocess.run([executable, directory, command, "-"],
                          capture_output=True, text=True, timeout=8, check=False)


def double_close(executable):
    with TemporaryDirectory(prefix="lab-close-race-") as directory:
        seed = run(executable, directory, "seed")
        if seed.returncode:
            raise RuntimeError(f"seed failed: {seed.stderr}")
        return run(executable, directory, "double-close")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    args = parser.parse_args()
    baseline = double_close(args.baseline.resolve())
    if baseline.returncode or "double close accepted null_closes=1" not in baseline.stdout:
        raise RuntimeError(f"baseline did not show the race: {baseline.returncode} {baseline.stderr}")
    candidate = double_close(args.candidate.resolve())
    if candidate.returncode <= 0 or "close of invalid file handle" not in candidate.stderr:
        raise RuntimeError(f"candidate did not reject: {candidate.returncode} {candidate.stderr}")
    print("PASS pinned close accepts a double close; backport stops on the second")


if __name__ == "__main__":
    main()
