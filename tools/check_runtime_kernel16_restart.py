#!/usr/bin/env python3
"""Check committed storage across two launches of the combined hosted runtime."""
import argparse
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--ps4-storage", action="store_true")
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    environment = dict(os.environ, LAB_KERNEL_PS4_STORAGE="1" if args.ps4_storage else "0")
    with TemporaryDirectory(prefix="lab-kernel-restart-") as directory:
        for mode, phase in (("0", "seed"), ("2", "restore")):
            result = subprocess.run([executable, mode, phase, directory], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20,
                                    env=environment)
            print(result.stdout, end="")
            result.check_returncode()
            if "PASS save readback with IPC progress" not in result.stdout:
                raise RuntimeError(f"Missing combined storage and IPC result in {phase}")
            if phase == "restore" and "PASS fresh runtime read the committed profile" not in result.stdout:
                raise RuntimeError("Missing fresh-process save verification")
            if args.ps4_storage:
                fault = re.search(
                    r"^PASS PS4 storage fault profile fstat=([1-9]\d*) "
                    r"fstatat=([1-9]\d*) link_enosys=(\d+)$", result.stdout, re.MULTILINE)
                if not fault or (phase == "seed" and int(fault[3]) == 0):
                    raise RuntimeError(f"Missing PS4 storage fault coverage in {phase}")
        if any((Path(directory) / "profile" / "save-tx").iterdir()):
            raise RuntimeError("Combined runtime left transaction state in the profile")
        if args.ps4_storage:
            profile = Path(directory) / "profile"
            original = bytes((i ^ (i >> 8)) & 255 for i in range(16384 + 53))
            added = b"\xff" + original[1:]
            committed = {name: [path.read_bytes() for path in (profile / "save").rglob(name)]
                         for name in ("synthetic.bin", "added.bin")}
            if committed != {"synthetic.bin": [original], "added.bin": [added]}:
                raise RuntimeError("Committed save did not preserve both files")
            backup = list((profile / "save-backup").rglob("synthetic.bin"))
            if len(backup) != 1 or backup[0].read_bytes() != original or any(
                    (profile / "save-backup").rglob("added.bin")):
                raise RuntimeError("Previous save generation was not preserved")
            print("PASS copied unchanged save after ENOSYS, retained prior generation, reopened both files")


if __name__ == "__main__":
    main()
