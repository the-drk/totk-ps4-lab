#!/usr/bin/env python3
"""Verify hosted and PS4 M7 Vulkan replay logs."""
import argparse
from collections import Counter
from pathlib import Path
import re

PS4_REQUIRED = (
    "PASS Vulkan replay upload retry: rejected=1 rectangles=2 bytes=52 retired=1",
    "PASS Vulkan replay staging and upload lifecycle: faults=1 submits=2 freed=1 retired=1 spare_touched=1 short_opt=1 reclaimed=0",
    "PASS pipeline warmup priority: rejected=1 displaced=2 required_builds=1 deferred=3",
    "PASS double-buffered descriptors and replay-slot reuse after fence",
    "PASS depth and additive blend readback",
    "PASS BC1 bounded staging and sampler readback: buffer=128 image=2048 copies=17",
    "PASS GPU block pass bytes=8 mip=0 layer=1 blocks=63 sampled=180",
    "PASS GPU block pass bytes=16 mip=0 layer=1 blocks=63 sampled=180",
    "PASS GPU block pass bytes=8 mip=1 layer=1 blocks=63 sampled=45",
    "PASS GPU block pass bytes=16 mip=1 layer=1 blocks=63 sampled=45",
    "PASS offscreen Vulkan draw and readback",
    "pipeline_warmup_queue=4 pipeline_cold_misses=1 pipeline_warm_hits=1",
    "PASS storage-buffer compute readback",
    "PASS staged texture upload, layout transition, sampler readback and fence-gated retirement",
    "PASS dirty texture rectangle and clean resident replay",
)
REQUIRED = PS4_REQUIRED + (
    "PASS resource-driven pipeline promotion: learned_bytes=16 wasted=0 promotions=1",
    "PASS pinned NVN texel entry points and cache-driven Vulkan upload",
    "PASS Vulkan pipeline cache file roundtrip and readback",
    "PASS rendered RGBA to BC1 through NVN storage and Vulkan sampling",
    "PASS Vulkan render target to NVN writeback: rgba8=17x17 pitch=80",
    "PASS GPU block NVN roundtrip bytes=8 mip=1 layers=3",
    "PASS GPU block NVN roundtrip bytes=16 mip=1 layers=3",
    "recorder_ring_capacity=2 recorder_ring_backpressure=1 recorder_ring_fence_reused=4",
)
DRAWS = [(count, sample, rewrites) for count in (100, 500, 1000, 2500)
         for sample in range(3) for rewrites in ((0, 38) if count >= 1000 else (0,))]


def verify(log, allow_import_rejection=False, *, ps4=False):
    error = re.search(r"Validation Error|VUID-|SYNC-HAZARD|runtime error:|AddressSanitizer", log)
    if error:
        raise ValueError(f"diagnostic found: {error.group()}")
    lines = Counter(log.splitlines())
    required_markers = PS4_REQUIRED if ps4 else REQUIRED
    for required in required_markers:
        if lines[required] != 1:
            raise ValueError(f"expected exactly one {required}")
    imported = re.findall(r"^host_import_min_alignment=[1-9]\d* host_memory_import=PASS$", log, re.M)
    unavailable = "SKIP host-memory import: VK_EXT_external_memory_host unavailable"
    rejected = re.findall(
        r"^SKIP host-memory import: allocation rejected vk_result=-(?:13|1000072003) "
        r"alignment=[1-9]\d* size=[1-9]\d* memory_type=\d+ fallback=staged$", log, re.M)
    if rejected and not allow_import_rejection:
        raise ValueError("host import allocation rejected")
    if len(imported) + lines[unavailable] + len(rejected) != 1:
        raise ValueError("missing or conflicting host import status")
    for line in lines:
        if line.startswith("SKIP") and line != unavailable and line not in rejected:
            raise ValueError(line)
    for mode, expected in (("alias", 1), ("import", len(imported))):
        for block in (8, 16):
            marker = f"PASS layered Vulkan {mode} block_bytes={block} layers=3 checked=2304"
            if lines[marker] != expected:
                raise ValueError(f"expected {expected} instances of {marker}")
    draws = []
    for line in log.splitlines():
        if line.startswith("draws="):
            match = re.match(r"draws=(\d+) sample=(\d+) uniform_rewrites=(\d+) ", line)
            if not match:
                raise ValueError(f"invalid draw record {line}")
            draws.append(tuple(map(int, match.groups())))
    if draws != DRAWS:
        raise ValueError("missing, duplicate or out-of-order draw workload")
    return bool(imported)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ps4", action="store_true", help="check console replay markers")
    parser.add_argument("--allow-import-rejection", action="store_true")
    parser.add_argument("logs", type=Path, nargs="+")
    args = parser.parse_args()
    for path in args.logs:
        try:
            direct = verify(path.read_text(), args.allow_import_rejection, ps4=args.ps4)
        except ValueError as exc:
            parser.error(f"{path}: {exc}")
        print(f"PASS {path.name} workloads={len(DRAWS)} host_import={direct}")
