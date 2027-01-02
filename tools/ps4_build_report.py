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
OPTIONAL_TARGETS = ("totk_lab_probe", "totk_lab_soak_probe", "totk_lab_media_diagnostic", "totk_lab_native_diagnostic", "totk_lab_rename_probe",
                    "vulkan_draw_probe", "vulkan_present_probe")


def artifact(path, root):
    if not path.is_file():
        raise ValueError(f"Missing expected build output: {path.name}")
    return {"path": path.relative_to(root).as_posix(), "bytes": path.stat().st_size,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def dynamic_undefined_symbols(readelf_output):
    """Return dynamic undefined entries, or None when the table is not visible."""
    rows = None
    for line in readelf_output.splitlines():
        if line.startswith("Symbol table "):
            if rows is not None:
                break
            if line.startswith("Symbol table '.dynsym' "):
                rows = []
            continue
        if rows is None:
            continue
        fields = line.split(maxsplit=7)
        if len(fields) == 8 and fields[0].rstrip(":").isdigit() and fields[6] == "UND":
            rows.append({"name": fields[7], "binding": fields[4]})
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--nm", default="llvm-nm-21")
    parser.add_argument("--readelf", default="readelf")
    parser.add_argument("--targets", nargs="+", choices=OPTIONAL_TARGETS + TARGETS,
                        default=TARGETS, help="Explicit known asset-free targets only")
    args = parser.parse_args()
    root = args.build.resolve()
    results = []
    for target in dict.fromkeys(args.targets):
        executable = root / target
        symbols = subprocess.check_output([args.nm, "--undefined-only", str(executable)], text=True)
        symbol_file = root / f"{target}-undefined.txt"
        symbol_file.write_text(symbols, encoding="utf-8")
        dynamic = dynamic_undefined_symbols(subprocess.check_output(
            [args.readelf, "--wide", "--dyn-syms", str(executable)], text=True))
        files = [executable, root / f"{target}_eboot" / "eboot.bin",
                 root / f"{target}_eboot" / f"{target}.oelf"]
        results.append({"target": target, "artifacts": [artifact(p, root) for p in files],
                        "undefined_symbols": symbols.splitlines(),
                        "executable_dynamic_undefined_symbols": dynamic})
    provenance = root / "provenance.json"
    report = {"schema": 1, "asset_free": True, "targets": results,
              "provenance": artifact(provenance, root),
              "limitations": "Hashes and symbol inventory only. Not runtime/ABI validation, SDK pinning, signing or reproducibility attestation. No binaries uploaded."}
    output = root / "ps4-build-report.json"
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Recorded {len(results)} asset-free PS4 targets: {output}")
    for result in results:
        dynamic = result["executable_dynamic_undefined_symbols"]
        summary = "table unavailable" if dynamic is None else str(len(dynamic))
        print(f"{result['target']}: executable dynamic undefined={summary}")


if __name__ == "__main__":
    main()
