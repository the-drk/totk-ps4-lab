#!/usr/bin/env python3
"""Hash only known asset-free outputs and record ELF symbols, without publishing binaries."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

TARGETS = ("alloc_contract", "thread_contract", "sync_contract", "event_contract",
           "platform_contract", "vm_contract", "totk_lab_diagnostic", "lifecycle_contract",
           "guest_memory_contract", "memory_tracking_contract", "rmutex_contract", "vector_atomic_contract")
# Opt-in scheduling bring-up (scripts/build-adapters.sh with TOTK_LAB_SCHED=1): reported on its own, so the
# existing twelve-target report is never required to exist for it and never overwritten by it.
SCHED_TARGETS = ("fiber_contract", "sched_contract")


def selected_targets(sched_only):
    return SCHED_TARGETS if sched_only else TARGETS


def artifact(path, root):
    if not path.is_file():
        raise ValueError(f"Missing expected build output: {path.name}")
    return {"path": path.relative_to(root).as_posix(), "bytes": path.stat().st_size,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--nm", default="llvm-nm-21")
    parser.add_argument("--sched-only", action="store_true",
                        help="report only the opt-in fiber/scheduling targets, to ps4-sched-build-report.json")
    args = parser.parse_args()
    root = args.build.resolve()
    results = []
    for target in selected_targets(args.sched_only):
        executable = root / target
        symbols = subprocess.check_output([args.nm, "--undefined-only", str(executable)], text=True)
        symbol_file = root / f"{target}-undefined.txt"
        symbol_file.write_text(symbols, encoding="utf-8")
        files = [executable, root / f"{target}_eboot" / "eboot.bin",
                 root / f"{target}_eboot" / f"{target}.oelf"]
        results.append({"target": target, "artifacts": [artifact(p, root) for p in files],
                        "undefined_symbols": symbols.splitlines()})
    provenance = root / "provenance.json"
    report = {"schema": 1, "asset_free": True, "targets": results,
              "provenance": artifact(provenance, root),
              "limitations": "Hashes and symbol inventory only. Not runtime/ABI validation, SDK pinning, signing or reproducibility attestation. No binaries uploaded."}
    output = root / ("ps4-sched-build-report.json" if args.sched_only else "ps4-build-report.json")
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Recorded {len(results)} asset-free PS4 targets: {output}")


if __name__ == "__main__":
    main()
