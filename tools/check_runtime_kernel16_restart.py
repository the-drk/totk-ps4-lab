#!/usr/bin/env python3
"""Check committed storage across two launches of the combined hosted runtime."""
import argparse
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


def run(executable, mode, phase, directory, environment, expected=0):
    result = subprocess.run([executable, mode, phase, directory], text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20,
                            env=environment)
    print(result.stdout, end="")
    if result.returncode != expected:
        raise RuntimeError(f"{phase} exited {result.returncode}, expected {expected}")
    return result.stdout


def verify_runtime(output, phase, ps4_storage):
    if "PASS save readback with IPC progress" not in output:
        raise RuntimeError(f"Missing combined storage and IPC result in {phase}")
    if phase == "restore" and "PASS fresh runtime read the committed profile" not in output:
        raise RuntimeError("Missing fresh-process save verification")
    if ps4_storage:
        fault = re.search(r"^PASS PS4 storage fault profile fstat=([1-9]\d*) "
                          r"fstatat=([1-9]\d*) link_enosys=(\d+)$", output, re.MULTILINE)
        if not fault or (phase == "seed" and int(fault[3]) == 0):
            raise RuntimeError(f"Missing PS4 storage fault coverage in {phase}")


def verify_files(root, expected):
    files = sorted((path for path in root.rglob("*") if path.is_file()), key=lambda path: path.name)
    if [path.name for path in files] != sorted(expected) or any(
            path.read_bytes() != expected[path.name] for path in files):
        raise RuntimeError(f"Unexpected files or payload in {root}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--ps4-storage", action="store_true")
    parser.add_argument("--interrupt", choices=("before-ready", "after-ready"))
    args = parser.parse_args()
    if args.interrupt and not args.ps4_storage:
        parser.error("--interrupt requires --ps4-storage")
    executable = args.executable.resolve(strict=True)
    environment = dict(os.environ, LAB_KERNEL_PS4_STORAGE="1" if args.ps4_storage else "0",
                       LAB_KERNEL_PS4_INTERRUPT="", LAB_KERNEL_PS4_EXPECT_FIRST="0")
    before = args.interrupt == "before-ready"
    original = bytes((i ^ (i >> 8)) & 255 for i in range(16384 + 53))
    first = {"synthetic.bin": original}
    second = {**first, "added.bin": b"\xff" + original[1:]}
    with TemporaryDirectory(prefix="lab-kernel-restart-") as directory:
        profile = Path(directory) / "profile"
        tx = profile / "save-tx"
        if args.interrupt:
            position = "before" if before else "after"
            output = run(executable, "0", "seed", directory,
                         dict(environment, LAB_KERNEL_PS4_INTERRUPT=args.interrupt), 81 if before else 82)
            if f"PASS interrupted {position} ready publication\n" not in output:
                raise RuntimeError("Missing publication interruption marker")
            verify_files(profile / "save", first)
            to_publish, = [entry for entry in tx.iterdir() if entry.name != "work"]
            pattern = "new" if before else r"ready-\d{10}"
            if not to_publish.is_dir() or not re.fullmatch(pattern, to_publish.name):
                raise RuntimeError(f"Unexpected transaction state at interruption: {to_publish.name}")
            verify_files(to_publish, second)
        else:
            verify_runtime(run(executable, "0", "seed", directory, environment), "seed", args.ps4_storage)

        restore_env = dict(environment, LAB_KERNEL_PS4_EXPECT_FIRST="1" if before else "0")
        for mode in ("2", "1") if args.interrupt else ("2",):
            verify_runtime(run(executable, mode, "restore", directory, restore_env),
                           "restore", args.ps4_storage)
            if any(tx.iterdir()):
                raise RuntimeError("Combined runtime left transaction state in the profile")
            if args.ps4_storage:
                verify_files(profile / "save", first if before else second)
                verify_files(profile / "save-backup", {} if before else first)
        if args.interrupt:
            print(f"PASS {args.interrupt} recovery preserved the expected generation across two restarts")
        elif args.ps4_storage:
            print("PASS copied unchanged save after ENOSYS, retained prior generation, reopened both files")


if __name__ == "__main__":
    main()
