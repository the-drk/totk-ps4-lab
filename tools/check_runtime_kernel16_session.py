#!/usr/bin/env python3
"""Independently replay the hosted session and compare every committed byte."""
import argparse
import os
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from check_runtime_kernel16_restart import run, verify_files, verify_runtime


def seal(data):
    digest = 1469598103934665603
    for byte in data:
        digest = ((digest ^ byte) * 1099511628211) % (1 << 64)
    return data + struct.pack("<Q", digest)


def snapshots(shift):
    visits = [0] * 4096
    period = 1 << shift
    for tick in range(108000):
        # Closed-form triangular path, plus one row per button press.
        ticks = tick + 1
        presses = len(range(12, ticks, 97))
        cursor = (period - abs(ticks % (2 * period) - period) + 64 * presses) % 4096
        visits[cursor] += 1
        if ticks % 36000 == 0:
            held = 2 if tick % 97 in (12, 13) else 0
            yield seal(struct.pack("<4sB4096I5Q", b"LAB1", shift, *visits, ticks,
                                   ticks * 1600, cursor, presses, held))


def exercise(executable, faults, fixture, shift, interruption):
    env = dict(os.environ, LAB_KERNEL_PS4_STORAGE=str(int(faults)), LAB_KERNEL_MODULE=fixture,
               LAB_KERNEL_PS4_INTERRUPT="", LAB_KERNEL_PS4_EXPECT_FIRST="0")
    original = bytes((i ^ (i >> shift)) & 255 for i in range(16384 + 53))
    expected = {"synthetic.bin": original}
    if faults:
        expected["added.bin"] = b"\xff" + original[1:]
    states = list(snapshots(shift))
    with TemporaryDirectory(prefix="lab-session-") as directory:
        profile = Path(directory) / "profile"
        save, tx = profile / "save", profile / "save-tx"

        def launch(mode, start):
            phase = "session-resume" if start else "session-seed"
            output = run(executable, mode, phase, directory, env)
            verify_runtime(output, "restore" if start else "seed", faults)
            marker = (f"PASS session resumed={start} committed={start + 1}" if start < 3
                      else "PASS session complete read-only")
            if marker not in output.splitlines() or f"PASS kernel16 mode={mode} threads=39 cores=3 " not in output:
                raise RuntimeError("Unexpected session generation or missing teardown")
            audio = "PASS session audio blocks=240000 grains=225000 max_lag=192"
            if output.splitlines().count(audio) != int(start < 3):
                raise RuntimeError("Unexpected device retirement or read-only replay")
            if start < 3:
                expected[f"session{start + 1}.bin"] = states[start]
            verify_files(save, expected)
            if any(tx.iterdir()):
                raise RuntimeError("Unfinished session transaction")

        launch("0", 0)
        if interruption:
            before = interruption == "before-ready"
            output = run(executable, "1", "session-resume", directory,
                         dict(env, LAB_KERNEL_PS4_INTERRUPT=interruption), 81 if before else 82)
            if f"PASS interrupted {interruption.split('-')[0]} ready publication" not in output:
                raise RuntimeError("Missing interruption")
            verify_files(save, expected)
            pending, = [path for path in tx.iterdir() if path.name != "work"]
            if not (pending.name == "new" if before else pending.name.startswith("ready-")):
                raise RuntimeError("Wrong publication phase")
            verify_files(pending, {**expected, "session2.bin": states[1]})
            if not before:
                expected["session2.bin"] = states[1]
        else:
            path, = save.rglob("session1.bin")
            original_state = states[0]
            # Include a valid checksum over an impossible cursor.
            invalid = bytearray(original_state[:-8])
            struct.pack_into("<Q", invalid, 5 + 16384 + 16, 4096)
            corrupt = bytearray(original_state)
            corrupt[25] ^= 1
            for bad in (original_state[:-1], corrupt, seal(invalid),
                        states[1], None):
                if bad is None:
                    path.unlink()
                    del expected[path.name]
                else:
                    path.write_bytes(bad)
                    expected[path.name] = bad
                output = run(executable, "1", "session-resume", directory, env, 65)
                if "REJECT session snapshot" not in output or any(tx.iterdir()):
                    raise RuntimeError("Invalid session accepted or transaction started")
                verify_files(save, expected)
            path.write_bytes(original_state)
            expected[path.name] = original_state
        if "session2.bin" not in expected:
            launch("1", 1)
        launch("2", 2)
        launch("0", 3)
    print(f"PASS {fixture} session 108000 ticks, 172800000 stereo frames, interruption={interruption}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--ps4-storage", action="store_true")
    args = parser.parse_args()
    for fixture, shift in (("default", 8), ("alternate", 7)):
        exercise(args.executable, args.ps4_storage, fixture, shift, None)
    if args.ps4_storage:
        for stage in ("before-ready", "after-ready"):
            exercise(args.executable, True, "default", 8, stage)


if __name__ == "__main__":
    main()
