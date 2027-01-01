#!/usr/bin/env python3
"""Check a retrieved diagnostic journal or exercise the hosted basic runner."""
import argparse
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile

SUITES = ["time", "allocation", "threads", "synchronization", "events", "bounded_vm", "cpu_platform",
          "thread_lifecycle", "checked_guest_memory", "memory_tracking", "recursive_mutex"]


NATIVE_SUITES = ["native_vm16", "native_image16", "migrating_fibers"]


EXTENDED_NATIVE = NATIVE_SUITES + ["thread_identity", "native_vm16_epoch", "native_vm16_dispatch",
                                   "native_texture16", "media_playback", "native_recovery"]


def expected_records(native=False, negative=False, *, offset=None, schema=5):
    suites = NATIVE_SUITES if native else SUITES
    if native:
        begin = {"event": "begin", "app": "native-candidates", "experimental": True, "game_runtime": False}
    else:
        begin = {"schema": 4, "event": "begin", "app": "totk-ps4-lab", "game_runtime": False}
    if offset is not None:
        begin.update(schema=schema, start_bytes=offset)
        if native:
            suites = EXTENDED_NATIVE + (["native_services"] if schema == 6 else [])
    yield begin
    for name in suites:
        yield {"event": "suite_begin", "name": name}
        yield {"event": "suite_end", "name": name, "result": 0}
    summary = {"event": "summary", "suites": len(suites), "failures": int(negative), "journal_error": False}
    if native:
        summary["expected_suites"] = len(suites)
    else:
        summary["negative_control"] = negative
    yield summary


def validate(records, negative=False, *, native=False, offset=None, schema=5):
    for i, expected in enumerate(expected_records(native, negative, offset=offset, schema=schema)):
        event = expected["event"]
        name = expected.get("name", "")
        if i >= len(records):
            raise ValueError(f"incomplete run, missing {event} {name}".rstrip())
        actual = records[i]
        # JSON booleans compare equal to 0 and 1 in Python.
        if actual != expected or any(type(actual[k]) is not type(v) for k, v in expected.items()):
            if isinstance(actual, dict) and actual.get("event") == "error":
                reason = actual.get("reason")
                if reason in ("display_open", "display_update", "watchdog_start", "journal_persistence", "display_final"):
                    raise ValueError(f"runner error {reason}")
            if event == "suite_end" and isinstance(actual, dict) and actual.get("name") == name:
                result = actual.get("result")
                if type(result) is int and result:
                    raise ValueError(f"{name} failed with result {result}")
            raise ValueError(f"unexpected record, expected successful {event} {name}".rstrip())
    if len(records) != i + 1:
        raise ValueError("extra records after summary")


def unique_object(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError("duplicate field")
    return obj


def read_journal(path):
    # Match the writer's file and record bounds, even for a growing copy.
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW), "rb") as stream:
        if not stat.S_ISREG(os.fstat(stream.fileno()).st_mode):
            raise ValueError("expected a regular journal file")
        data = stream.read(1024 * 1024 + 1)
    if len(data) > 1024 * 1024:
        raise ValueError("journal exceeds 1 MiB")
    return data


def check_journal(path, native=False, min_runs=2, before=None):
    data = read_journal(path)
    if before is not None:
        previous = read_journal(before)
        # Validation below checks the full history. The boundary must fall
        # between runs, never inside a suite or a partially copied line.
        if not previous.endswith(b"\n") or not data.startswith(previous) or data == previous:
            raise ValueError("expected an unchanged first copy followed by new records")
        first_new_line = previous.count(b"\n") + 1
    runs = []
    offset = 0
    for line_no, line in enumerate(data.splitlines(keepends=True), 1):
        try:
            if len(line) > 512 or not line.endswith(b"\n"):
                raise ValueError("invalid record boundary")
            record = json.loads(line.decode("utf-8"), object_pairs_hook=unique_object)
        except ValueError:
            raise ValueError(f"malformed or torn record at line {line_no}") from None
        begins_run = isinstance(record, dict) and record.get("event") == "begin"
        if before is not None and line_no == first_new_line and not begins_run:
            raise ValueError("appended records must start with a new run")
        if not runs or begins_run:
            current = begins_run and record.get("schema") in ((5, 6) if native else (5,))
            runs.append((line_no, offset if current else None, []))
        runs[-1][2].append(record)
        offset += len(line)
    failures = 0
    for index, (start, offset, records) in enumerate(runs, 1):
        label = f"run {index} (line {start})"
        try:
            schema = 6 if native and offset is not None and records[0].get("schema") == 6 else 5
            validate(records, native=native, offset=offset, schema=schema)
        except ValueError as exc:
            print(f"FAIL {label} {exc}")
            failures += 1
        else:
            print(f"PASS {label} suites={records[-1]['suites']} start_bytes={offset}")
    if failures:
        raise ValueError(f"{failures} of {len(runs)} runs failed validation")
    if len(runs) < min_runs:
        raise ValueError(f"found {len(runs)} complete runs, require at least {min_runs}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--executable", type=Path)
    mode.add_argument("--journal", type=Path, help="read a local copy of the console JSONL journal")
    parser.add_argument("--native", action="store_true", help="expect the separate native candidate journal")
    launch = parser.add_mutually_exclusive_group()
    launch.add_argument("--before", type=Path, help="require a new run appended to this earlier copy")
    launch.add_argument("--single", action="store_true", help="allow a single run before relaunch")
    args = parser.parse_args()
    if args.journal:
        try:
            check_journal(args.journal, args.native, 1 if args.single else 2, args.before)
        except (OSError, ValueError) as exc:
            parser.exit(1, f"FAIL {exc}\n")
        return
    if args.native or args.single or args.before:
        parser.error("--native, --before and --single require --journal")
    executable = str(args.executable.resolve())
    with tempfile.TemporaryDirectory(prefix="totk-lab-diagnostic-") as raw:
        root = Path(raw)
        report = root / "report.jsonl"
        for negative in (False, True):
            command = [executable, "--report", str(report)]
            if negative:
                boundary = report.stat().st_size
                command.append("--negative-control")
            result = subprocess.run(command, capture_output=True, text=True, timeout=140)
            if result.returncode != int(negative):
                raise ValueError(f"Runner status {result.returncode}: {result.stdout}\n{result.stderr}")
        records = [json.loads(line) for line in report.read_text().splitlines()]
        count = 2 + 2 * len(SUITES)
        validate(records[:count], offset=0)
        validate(records[count:], negative=True, offset=boundary)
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
