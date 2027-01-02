#!/usr/bin/env python3
"""Validate one complete silent Pad/AudioOut diagnostic log."""
import argparse
from pathlib import Path
import re


def check(text):
    if not text.endswith("\n") or len(text) > 16384:
        raise ValueError("Truncated or oversized log")
    lines = text.splitlines()
    if len(lines) != 14 or lines[:2] != ["probe_log schema=1 file=media-device.log",
                                         "media_device schema=1 rate=48000 grain=256 silent=1"]:
        raise ValueError("Expected one complete media-device.log")

    def fields(index, pattern):
        match = re.fullmatch(pattern, lines[index])
        if not match:
            raise ValueError(f"Unexpected entry at line {index + 1}")
        return tuple(map(int, match.groups()))

    for index, name in enumerate(("user_init", "pad_init", "pad_open", "audio_init", "audio_open"), 2):
        rc, = fields(index, name + r" rc=(-?[0-9]+)")
        allowed = {"user_init": 0x80960003, "audio_init": 0x8026000e}
        if rc and (name not in allowed or rc != allowed[name] - 2**32):
            raise ValueError(f"{name} failed")
    previous = (0, 0, 0)
    for step in range(1, 5):
        blocks, connected, presses, releases, retired = fields(
            6 + step, r"progress blocks=([0-9]+) connected=([0-9]+) presses=([0-9]+) releases=([0-9]+) retired=([0-9]+)")
        current = (connected, presses, releases)
        if (blocks != step * 800 or retired != blocks * 240 - 256 or
                not 0 <= connected - previous[0] <= 800 or releases > presses or
                presses + releases > connected or any(a < b for a, b in zip(current, previous))):
            raise ValueError("Inconsistent progress")
        previous = current
    connected, disconnects, presses, releases, sticks, triggers = fields(
        11, r"pad ok=1 close=0 reads=3200 connected=([0-9]+) disconnects=([0-9]+) presses=([0-9]+) releases=([0-9]+) sticks=([0-3]) triggers=([0-3])")
    if ((connected, presses, releases) != previous or not releases or
            disconnects > min(3200 - connected, connected) or presses > releases + disconnects + 1):
        raise ValueError("Inconsistent pad evidence")
    elapsed, longest = fields(12, r"audio ok=1 close=0 retired=768000 elapsed_us=([0-9]+) max_output_us=([0-9]+)")
    if not 15000000 <= elapsed <= 18000000 or not 0 < longest <= elapsed:
        raise ValueError("Invalid device pacing")
    screen, = fields(13, r"PASS media_device screen=([01])")
    return f"elapsed_us={elapsed} max_output_us={longest} sticks={sticks} triggers={triggers} screen={screen}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        print("PASS silent device log", check(args.log.read_text(encoding="ascii")))
    except (OSError, ValueError) as error:
        parser.error(str(error))
