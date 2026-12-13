#!/usr/bin/env python3
"""Validate paired synthetic VM costs and report same-runner medians."""
import argparse
import json
import statistics
from pathlib import Path

CASES = {(256, 4), (256, 256), (4096, 64), (4096, 4096)}
TIMES = {"clean_scan_total_ns", "first_write_total_ns", "report_total_ns", "hot_store_total_ns", "reset_total_ns"}


def samples(path):
    groups = {case: [] for case in CASES}
    rows = [json.loads(line) for line in path.read_text().splitlines()]
    if len(rows) != 20:
        raise ValueError("Expected exactly five samples of each of four cases")
    for row in rows:
        if set(row) != {"kind", "pages", "dirty", "repeats", *TIMES}:
            raise ValueError("Unexpected cost fields")
        if row["kind"] != "synthetic_vm16_cost" or row["repeats"] != 1000:
            raise ValueError("Unexpected synthetic profile")
        if any(type(row[name]) is not int or row[name] <= 0 for name in TIMES):
            raise ValueError("Invalid duration")
        case = row["pages"], row["dirty"]
        if case not in groups:
            raise ValueError("Unexpected memory profile")
        groups[case].append(row)
    if any(len(rows) != 5 for rows in groups.values()):
        raise ValueError("Incomplete paired cases")
    return groups


def summarize(directory):
    baseline = samples(directory / "baseline.jsonl")
    batched = samples(directory / "batched.jsonl")
    report = {"schema": 1, "scope": "Same hosted runner, alternating order, five samples per variant/case. "
              "Synthetic native VM only; not PS4, game, FPS or cross-host evidence.", "cases": []}
    for case in sorted(CASES):
        medians = {variant: {name: statistics.median(row[name] for row in groups[case]) for name in TIMES}
                   for variant, groups in (("baseline", baseline), ("batched", batched))}
        report["cases"].append({"pages": case[0], "dirty": case[1], "median_total_ns": medians,
                                "reset_baseline_over_batched": medians["baseline"]["reset_total_ns"] /
                                    medians["batched"]["reset_total_ns"]})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    report = summarize(args.directory)
    (args.directory / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
