#!/usr/bin/env python3
"""Check hosted data-module startup, rejection and cold restart."""
import argparse
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from check_runtime_kernel16_restart import run, verify_files, verify_runtime


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--zstd", action="store_true")
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    environment = dict(os.environ, LAB_KERNEL_PS4_STORAGE="0", LAB_KERNEL_PS4_INTERRUPT="",
                       LAB_KERNEL_PS4_EXPECT_FIRST="0")
    with TemporaryDirectory(prefix="lab-loader-reject-") as directory:
        faults = {name: name for name in ("version", "build", "stale", "hash", "relr",
                                          "bounds", "missing", "type")}
        if args.zstd:
            faults.update(truncated="decode", length="decode")
        for fault, reason in faults.items():
            output = run(executable, "0", "seed", directory,
                         dict(environment, LAB_KERNEL_MODULE=fault), 64)
            if output.strip() != f"REJECT module {reason}" or any(Path(directory).iterdir()):
                raise RuntimeError(f"Unexpected startup or profile write for {fault}")

    for fixture, shift in (("default", 8), ("alternate", 7)):
        expected = bytes((i ^ (i >> shift)) & 255 for i in range(16384 + 53))
        with TemporaryDirectory(prefix="lab-loader-") as directory:
            profile = Path(directory) / "profile"
            for mode, phase in (("0", "seed"), ("2", "restore"), ("1", "restore")):
                output = run(executable, mode, phase, directory,
                             dict(environment, LAB_KERNEL_MODULE=fixture))
                verify_runtime(output, phase, False)
                if f"PASS kernel16 mode={mode} threads=39 cores=3 " not in output:
                    raise RuntimeError(f"Missing kernel teardown for {fixture} in mode {mode}")
                verify_files(profile / "save", {"synthetic.bin": expected})
                if any((profile / "save-tx").iterdir()):
                    raise RuntimeError(f"Pending save transaction for {fixture} in mode {mode}")
    print(f"PASS module-controlled saves across three dispatch modes and {len(faults)} rejected inputs")


if __name__ == "__main__":
    main()
