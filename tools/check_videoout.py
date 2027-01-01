#!/usr/bin/env python3
"""Check presentation log completeness and report timing and heap observations."""

import argparse
import math
from pathlib import Path
import re


PHASES = ("fence", "retire", "acquire", "record", "submit", "present", "other")


def check_trace(rows, frames, seconds, maximum, long_gaps):
    if len(rows) != min(8, frames - 1):
        raise ValueError("incomplete presentation phase trace")
    seen = set()
    intervals = []
    result = {"traced": len(rows)}
    for row in rows:
        frame, end, interval = (int(row[key]) for key in ("frame", "end_ns", "interval_ns"))
        if not 2 <= frame <= frames or frame in seen:
            raise ValueError("invalid presentation trace frame")
        seen.add(frame)
        if not 0 < interval <= end <= (seconds + 0.000501) * 1e9:
            raise ValueError("invalid presentation trace time")
        if intervals and interval > intervals[-1]:
            raise ValueError("presentation trace out of order")
        phases = {name: int(row[name + "_ns"]) for name in PHASES}
        if min(phases.values()) < 0 or sum(phases.values()) != interval:
            raise ValueError("inconsistent presentation phase durations")
        if not intervals:
            largest = max(phases, key=phases.get)
            result.update(worst_frame=frame, worst_end_s=round(end / 1e9, 3),
                          largest_phase=largest, largest_phase_ms=round(phases[largest] / 1e6, 3))
        intervals.append(interval)
    if abs(max(intervals, default=0) / 1e6 - maximum) > 0.005001:
        raise ValueError("trace disagrees with maximum interval")
    if sum(ns > 25_000_000 for ns in intervals) != min(long_gaps, len(rows)):
        raise ValueError("trace disagrees with long gap count")
    return result


def inspect(log, *, mode, minimum_seconds):
    lines = log.splitlines()

    def record(prefix):
        matches = [line for line in lines if line.startswith(prefix)]
        if len(matches) != 1:
            raise ValueError(f"expected exactly one {prefix} record")
        return fields(matches[0])

    def fields(line):
        return dict(re.findall(r"(\w+)=([^\s]+)", line))

    def number(data, key):
        value = float(data[key])
        if not math.isfinite(value) or value < 0:
            raise ValueError(f"invalid {key}")
        return value

    config = record("present_config ")
    summary = record("present_summary ")
    correlation = record("present_correlation ")
    try:
        if config.get("mode") != mode or config.get("color_readback") != "yes":
            raise ValueError(f"expected {mode} with color readback enabled")
        seconds = number(summary, "seconds")
        if min(seconds, number(config, "duration_s")) < minimum_seconds:
            raise ValueError(f"run duration below {minimum_seconds:g} seconds")
        frames = int(summary["frames"])
        if frames <= 0 or frames != int(correlation["frames"]):
            raise ValueError("invalid presented-frame counters")
        gaps = int(correlation["gaps"])
        long_gaps = int(correlation["long_gaps"])
        if gaps != frames - 1 or not 0 <= long_gaps <= gaps:
            raise ValueError("invalid presentation gap counters")
        trace = [fields(line) for line in lines if line.startswith("present_gap ")]
        details = {}
        maximum = number(summary, "max_ms")
        if "phase_trace" in config or trace:
            if config.get("phase_trace") != "1":
                raise ValueError("unsupported presentation phase trace")
            if (int(summary["long_gaps_25ms"]) != long_gaps or
                    number(correlation, "worst_interval_ms") != maximum):
                raise ValueError("inconsistent presentation timing summary")
            details = check_trace(trace, frames, seconds, maximum, long_gaps)
        if int(summary["color_checks"]) <= 0 or int(summary["color_mismatches"]) != 0:
            raise ValueError("color readback missing or mismatched")
        if mode == "kit-videoout" and int(summary["flips"]) <= 0:
            raise ValueError("missing VideoOut flips")

        samples = [fields(line) for line in lines if line.startswith("present_second=")]
        times = [number(sample, "present_second") for sample in samples]
        if minimum_seconds >= 10 and not times:
            raise ValueError("missing periodic presentation records")
        if any(a >= b for a, b in zip(times, times[1:])) or any(t > seconds + 0.1 for t in times):
            raise ValueError("inconsistent presentation sample times")
        heap = [int(summary[name]) for name in ("heap_start_mib", "heap_end_mib")]
        heap.extend(int(sample["heap_mib"]) for sample in samples)
        if min(heap) < 0:
            raise ValueError("invalid heap counters")
        if not lines or lines[-1] != "PASS swapchain presentation and timing":
            raise ValueError("missing final presentation pass marker")
        return {
            "seconds": seconds, "frames": frames, "fps": number(summary, "fps"),
            "p99_ms": number(summary, "p99_ms"), "max_ms": maximum,
            "long_gaps": long_gaps, **details,
            "color_checks": int(summary["color_checks"]), "samples": len(samples),
            "heap_start_mib": heap[0], "heap_end_mib": heap[1], "heap_peak_mib": max(heap),
        }
    except KeyError as exc:
        raise ValueError(f"missing log field {exc.args[0]}") from exc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--mode", choices=("kit-videoout", "hosted-headless"), default="kit-videoout")
    parser.add_argument("--minimum-seconds", type=float, default=1800)
    args = parser.parse_args()
    if not math.isfinite(args.minimum_seconds) or args.minimum_seconds <= 0:
        parser.error("--minimum-seconds must be a positive finite number")
    try:
        data = inspect(args.log.read_text(), mode=args.mode, minimum_seconds=args.minimum_seconds)
    except (OSError, ValueError) as exc:
        parser.exit(1, f"FAIL {exc}\n")
    print("PASS presentation log " + " ".join(f"{key}={value}" for key, value in data.items()))


if __name__ == "__main__":
    main()
