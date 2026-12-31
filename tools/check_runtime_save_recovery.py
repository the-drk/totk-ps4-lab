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


def check(executable, unsynced_generation="new", keeps_old=False):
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
            # Upstream deletes the replaced save when it cannot move it to backup;
            # the combined candidate keeps it until a later rotation.
            verify(executable, directory, label, generation, backup_lost=point == 5 and not keeps_old)
            print(f"PASS {label}, restart loads {generation} generation twice")
    # Published renames that report failure: the second commit cannot reuse the
    # first one's ready-<n> name, so only the first survives.
    with TemporaryDirectory(prefix="lab-save-unsynced-") as directory:
        run(executable, directory, "seed", "-")
        run(executable, directory, "unsynced", "-")
        for _ in range(2):
            run(executable, directory, "verify", unsynced_generation)
        print(f"PASS renames published but reported failed, restart loads the {unsynced_generation} save")


def slot_files(slot):
    return {entry.name: entry.read_bytes() for entry in sorted(slot.iterdir())}


def check_superseded(executable, baseline):
    initial = {"a.bin": b"old-a", "b.bin": b"old-b"}
    latest = {"a.bin": b"3rd-a", "b.bin": b"3rd-b"}
    remnants = {"b.bin": b"new-b"}
    for binary, fixed in ((baseline, False), (executable, True)):
        with TemporaryDirectory(prefix="lab-save-superseded-") as directory:
            run(binary, directory, "seed", "-")
            run(binary, directory, "supersede", "-")
            profile = Path(directory) / "profile"
            (committed,) = (profile / "save").glob("*/slot_00")
            tx = profile / "save-tx"
            older = tx / "ready-0000000001" / "slot_00"
            newer = tx / "ready-0000000002" / "slot_00"
            if slot_files(older) != remnants:
                raise RuntimeError("Fixture did not leave a partially removed older generation")
            if not fixed:
                if slot_files(committed) != latest or newer.exists():
                    raise RuntimeError("Pinned baseline did not install the newest save before restart")
                run(binary, directory, "verify", "later", 1)
                if slot_files(committed) != remnants:
                    raise RuntimeError("Pinned baseline did not reproduce the stale-generation rollback")
                print("PASS negative control reproduced the pinned rollback to an incomplete older save")
                continue

            # With the old file still blocked, both startup and the prior
            # commit must keep the latest complete generation in ready.
            for _ in range(2):
                if slot_files(committed) != initial or slot_files(newer) != latest:
                    raise RuntimeError("Latest generation was installed before older cleanup completed")
                run(binary, directory, "verify-held", "later")
            for _ in range(2):
                run(binary, directory, "verify", "later")
                if slot_files(committed) != latest or any(tx.iterdir()):
                    raise RuntimeError("Latest save did not install cleanly after cleanup resumed")
                backups = list((profile / "save-backup").glob("*/slot_00"))
                if len(backups) != 1 or slot_files(backups[0]) != initial:
                    raise RuntimeError("The previous committed save was not preserved")
            print("PASS latest save survived blocked cleanup, restart and eventual installation")


def check_unsynced(executable, baseline):
    for binary, fixed in ((baseline, False), (executable, True)):
        with TemporaryDirectory(prefix="lab-save-unsynced-fix-") as directory:
            run(binary, directory, "seed", "-")
            run(binary, directory, "unsynced", "-")
            profile = Path(directory) / "profile"
            tx = profile / "save-tx"
            if not fixed:
                for _ in range(2):
                    run(binary, directory, "verify", "new")
                if any(tx.iterdir()):
                    raise RuntimeError("Pinned unsynced baseline left transaction entries")
                print("PASS negative control reproduced lost second commit on unsynced rename")
                continue
            for _ in range(2):
                run(binary, directory, "verify", "later")
                if any(tx.iterdir()):
                    raise RuntimeError(f"Unsynced candidate left transaction entries in {tx}")
            print("PASS published rename error kept the later commit across restarts")


def check_backup_stuck(executable, baseline):
    initial = {"a.bin": b"old-a", "b.bin": b"old-b"}
    middle = {"a.bin": b"new-a", "b.bin": b"new-b"}
    latest = {"a.bin": b"3rd-a", "b.bin": b"3rd-b"}
    with TemporaryDirectory(prefix="lab-backup-stuck-base-") as directory:
        run(baseline, directory, "seed", "-")
        run(baseline, directory, "backup-stuck", "-")
        profile = Path(directory) / "profile"
        backups = [slot_files(slot) for slot in (profile / "save-backup").glob("*/slot_00")]
        if backups or (profile / "save-tx" / "old").exists():
            raise RuntimeError(f"Pinned baseline kept a previous save: {backups}")
        print("PASS negative control: pinned source kept no previous save")
    with TemporaryDirectory(prefix="lab-backup-stuck-") as directory:
        run(executable, directory, "seed", "-")
        run(executable, directory, "backup-stuck", "-")
        profile = Path(directory) / "profile"
        tx = profile / "save-tx"
        for _ in range(3):
            (committed,) = (profile / "save").glob("*/slot_00")
            if (slot_files(committed) != middle or slot_files(tx / "old" / "slot_00") != initial
                    or slot_files(tx / "ready-0000000002" / "slot_00") != latest):
                raise RuntimeError("A save generation was lost while the backup rename failed")
            run(executable, directory, "verify-stuck", "later")
        for _ in range(2):
            run(executable, directory, "verify", "later")
        (committed,) = (profile / "save").glob("*/slot_00")
        backups = [slot_files(slot) for slot in sorted((profile / "save-backup").glob("*/slot_00"))]
        if slot_files(committed) != latest or any(tx.iterdir()) or backups != [initial, middle]:
            raise RuntimeError(f"Recovery after the backup fault: backups {backups}")
        print("PASS all three saves survived a stuck backup rename and restarts")


def check_stacked(executable):
    latest = {"a.bin": b"3rd-a", "b.bin": b"3rd-b"}
    with TemporaryDirectory(prefix="lab-save-stacked-") as directory:
        run(executable, directory, "seed", "-")
        run(executable, directory, "stacked", "-")
        profile = Path(directory) / "profile"
        newer = profile / "save-tx" / "ready-0000000002" / "slot_00"
        for _ in range(2):
            if slot_files(newer) != latest:
                raise RuntimeError("Newest save missing while two faults were active")
            run(executable, directory, "verify-held", "later")
        for _ in range(2):
            run(executable, directory, "verify", "later")
        if any((profile / "save-tx").iterdir()):
            raise RuntimeError("Stacked faults left transaction entries")
        print("PASS blocked cleanup plus published rename errors kept the newest save")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--superseded-baseline", type=Path)
    parser.add_argument("--unsynced-baseline", type=Path)
    parser.add_argument("--combined-baseline", type=Path)
    args = parser.parse_args()
    if args.combined_baseline:
        candidate, baseline = args.executable.resolve(), args.combined_baseline.resolve()
        check(candidate, "later", keeps_old=True)
        check_superseded(candidate, baseline)
        check_unsynced(candidate, baseline)
        check_backup_stuck(candidate, baseline)
        check_stacked(candidate)
        return
    if args.unsynced_baseline:
        check_unsynced(args.executable.resolve(), args.unsynced_baseline.resolve())
        return
    check(args.executable.resolve())
    if args.superseded_baseline:
        check_superseded(args.executable.resolve(), args.superseded_baseline.resolve())


if __name__ == "__main__":
    main()
