#!/usr/bin/env python3
"""Check complete diagnostic journals and runner failure propagation using synthetic paths."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

SUITES = ["time", "allocation", "threads", "synchronization", "events", "bounded_vm", "cpu_platform",
          "thread_lifecycle", "checked_guest_memory", "memory_tracking", "recursive_mutex"]


def validate(records, negative=False):
    if len(records) != 2 + 2 * len(SUITES):
        raise ValueError("Incomplete or extra diagnostic records")
    if records[0] != {"schema": 4, "event": "begin", "app": "totk-ps4-lab", "game_runtime": False}:
        raise ValueError("Unexpected diagnostic identity")
    for index, name in enumerate(SUITES):
        if records[1 + index * 2] != {"event": "suite_begin", "name": name}:
            raise ValueError("Unexpected suite start/order")
        if records[2 + index * 2] != {"event": "suite_end", "name": name, "result": 0}:
            raise ValueError("Suite failed or result missing")
    if records[-1] != {"event": "summary", "suites": len(SUITES), "failures": int(negative),
                       "negative_control": negative, "journal_error": False}:
        raise ValueError("Unexpected diagnostic summary")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    executable = str(args.executable.resolve())
    with tempfile.TemporaryDirectory(prefix="totk-lab-diagnostic-") as raw:
        root = Path(raw)
        report = root / "report.jsonl"
        for negative in (False, True):
            command = [executable, "--report", str(report)]
            if negative:
                command.append("--negative-control")
            result = subprocess.run(command, capture_output=True, text=True, timeout=140)
            if result.returncode != int(negative):
                raise ValueError(f"Runner status {result.returncode}: {result.stdout}\n{result.stderr}")
        records = [json.loads(line) for line in report.read_text().splitlines()]
        count = 2 + 2 * len(SUITES)
        validate(records[:count])
        validate(records[count:], negative=True)
        # The journal must not follow a symlink or claim success without a report.
        link = root / "link.jsonl"
        link.symlink_to(report)
        before = report.read_bytes()
        result = subprocess.run([executable, "--report", str(link)], capture_output=True, timeout=140)
        if result.returncode != 1 or report.read_bytes() != before:
            raise ValueError("Symlink report rejection failed")
        oversized = root / "oversized.jsonl"
        with oversized.open("wb") as stream:
            stream.truncate(1024 * 1024 + 1)
        result = subprocess.run([executable, "--report", str(oversized)], capture_output=True, timeout=140)
        if result.returncode != 1 or oversized.stat().st_size != 1024 * 1024 + 1:
            raise ValueError("Oversized journal rejection failed")
        fifo = root / "fifo"
        os.mkfifo(fifo)
        result = subprocess.run([executable, "--report", str(fifo)], capture_output=True, timeout=140)
        if result.returncode != 1:
            raise ValueError("FIFO journal rejection failed")
    print("PASS diagnostic records, append, negative exit, symlink and size controls")


if __name__ == "__main__":
    main()
