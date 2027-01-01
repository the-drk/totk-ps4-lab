#!/usr/bin/env python3
"""Read an asset-free boot rehearsal journal and locate its stopping point."""
import argparse
import json
from pathlib import Path

from check_diagnostic import read_journal, unique_object


def analyze(path):
    data = read_journal(path)
    lines = data.split(b"\n")
    torn_tail = bool(lines.pop())
    if not lines:
        raise ValueError("missing complete boot header")
    records = []
    for line_no, line in enumerate(lines, 1):
        if len(line) >= 512:
            raise ValueError(f"oversized record at line {line_no}")
        try:
            records.append(json.loads(line.decode("utf-8"), object_pairs_hook=unique_object))
        except ValueError as exc:
            raise ValueError(f"malformed record at line {line_no}") from exc
    header = records[0]
    if header != {"schema": 1, "scope": "synthetic", "event": "begin"} or type(header["schema"]) is not int:
        raise ValueError("expected synthetic boot header")
    next_step = 0
    entered = False
    last_ns = 0
    peak_memory = 0
    result = 0
    checkpoints = []
    for line_no, record in enumerate(records[1:], 2):
        if type(record) is not dict or record.keys() != {"event", "id", "elapsed_ns", "memory_bytes", "result"}:
            raise ValueError(f"unexpected record at line {line_no}")
        elapsed, memory, code = record["elapsed_ns"], record["memory_bytes"], record["result"]
        if (type(elapsed) is not int or not last_ns <= elapsed < 2**64
                or type(memory) is not int or not 0 <= memory < 2**64
                or type(code) is not int or not -(2**31) <= code < 2**31):
            raise ValueError(f"invalid checkpoint values at line {line_no}")
        expected_event = "finish" if entered else "enter"
        if (result or next_step == 14 or record["id"] != f"B{next_step:02d}"
                or record["event"] != expected_event or (not entered and code)):
            raise ValueError(f"out-of-order checkpoint at line {line_no}")
        last_ns = elapsed
        peak_memory = max(peak_memory, memory)
        if not entered:
            checkpoints.append({"id": record["id"], "start_ns": elapsed, "start_bytes": memory,
                                "duration_ns": None, "end_bytes": None, "result": None})
        else:
            current = checkpoints[-1]
            current.update(duration_ns=elapsed - current["start_ns"], end_bytes=memory, result=code)
            result = code
            if not result:
                next_step += 1
        entered = not entered
    return {
        "scope": "synthetic",
        "checkpoints": checkpoints,
        "status": "failed" if result else "interrupted" if torn_tail or next_step < 14 else "complete",
        "last_success": f"B{next_step - 1:02d}" if next_step else None,
        "first_without_success": f"B{next_step:02d}" if next_step < 14 else None,
        "entered_without_finish": entered,
        "torn_tail": torn_tail,
        "result": result,
        "last_elapsed_ns": last_ns,
        "peak_memory_bytes": peak_memory,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("journal", type=Path)
    args = parser.parse_args()
    try:
        report = analyze(args.journal)
    except (OSError, ValueError) as exc:
        parser.exit(2, f"Invalid boot journal: {exc}\n")
    print(json.dumps(report, sort_keys=True))
    return 0 if report["status"] == "complete" else 1


if __name__ == "__main__":
    raise SystemExit(main())
