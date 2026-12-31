#!/usr/bin/env python3
"""Check committed storage across two launches of the combined hosted runtime."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    executable = parser.parse_args().executable.resolve(strict=True)
    with TemporaryDirectory(prefix="lab-kernel-restart-") as directory:
        for mode, phase in (("0", "seed"), ("2", "restore")):
            result = subprocess.run([executable, mode, phase, directory], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
            print(result.stdout, end="")
            result.check_returncode()
            if "PASS save readback with IPC progress" not in result.stdout:
                raise RuntimeError(f"Missing combined storage and IPC result in {phase}")
            if phase == "restore" and "PASS fresh runtime read the committed profile" not in result.stdout:
                raise RuntimeError("Missing fresh-process save verification")
        if any((Path(directory) / "profile" / "save-tx").iterdir()):
            raise RuntimeError("Combined runtime left transaction state in the profile")


if __name__ == "__main__":
    main()
