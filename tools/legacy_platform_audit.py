#!/usr/bin/env python3
"""Compile real recovered PS4 integration units only; never link or execute them."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from recover_legacy import BASE

UNITS = ("platform_ps4.cpp", "ps4/ps4_vk_wsi.cpp", "ps4/ps4_boot_screen.cpp",
         "ps4/ps4_boot_draw.cpp", "ps4/ps4_menu.cpp", "loader.cpp", "memory.cpp",
         "kernel.cpp", "write_watch.cpp", "hle_hid.cpp", "hle_audio.cpp",
         "nvn/nvn_replay.cpp", "nvn/nvn_draw.cpp", "nvn/nvn_sets.cpp")
VULKAN_COMMIT = "e3b1eec08173d6b825cd3ac88c885a63b621504a"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--sysroot", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--vulkan-headers", type=Path,
                        help="Optional separately reviewed Vulkan-Headers include directory")
    args = parser.parse_args()
    source, sdk, sysroot = args.source.resolve(), args.sdk.resolve(), args.sysroot.resolve()
    base = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=source, text=True).strip()
    if base != BASE:
        raise ValueError("Legacy source must use the recovered exact base")
    # Separate invocations must not race or leave stale success objects behind.
    args.output.mkdir(parents=True, exist_ok=False)
    flags = ["-target", "x86_64-pc-freebsd12-elf", "-std=c++20", "-O2", "-fPIC",
             "-march=btver2", "-mno-avx2", "-mno-fma", "-ffp-contract=off",
             "-D_GNU_SOURCE", "-D__PS4__", "-D__ORBIS__", "-D__OPENORBIS__",
             "-DNX_PS4_APP_NAME=RPLB", "-nostdinc++", "-isysroot", str(sdk)]
    for directory in (sysroot / "include/c++/v1", sysroot / "libc-overlay", sdk / "include", sysroot / "include"):
        flags += ["-isystem", str(directory)]
    header_identity = None
    if args.vulkan_headers:
        headers = args.vulkan_headers.resolve()
        if not (headers / "vulkan/vulkan_core.h").is_file():
            raise ValueError("Missing Vulkan core header")
        revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=headers.parent, text=True).strip()
        status = subprocess.check_output(["git", "status", "--porcelain"], cwd=headers.parent, text=True).strip()
        if revision != VULKAN_COMMIT or status:
            raise ValueError("Vulkan headers must be the clean v1.4.357 commit")
        flags += ["-I", str(headers)]
        header_identity = {"path": str(headers), "commit": revision,
                           "core_sha256": sha(headers / "vulkan/vulkan_core.h")}
    for directory in (source / "runtime/include", source / "runtime/src", source / "games/totk"):
        flags += ["-I", str(directory)]
    results = []
    for unit in UNITS:
        path = source / "runtime/src" / unit
        obj = args.output / (unit.replace("/", "_") + ".o")
        command = ["clang++-21", *flags, "-c", str(path), "-o", str(obj)]
        process = subprocess.run(command, capture_output=True, text=True)
        log = args.output / (obj.stem + ".log")
        log.write_text(process.stdout + process.stderr)
        result = {"unit": unit, "source_sha256": sha(path), "command": command,
                  "exit": process.returncode, "log_sha256": sha(log)}
        if not process.returncode:
            symbols = subprocess.check_output(["llvm-nm-21", "--undefined-only", str(obj)], text=True)
            (args.output / (obj.stem + ".undefined.txt")).write_text(symbols)
            result.update(object_sha256=sha(obj), undefined=symbols.splitlines())
        results.append(result)
        print(f"{'PASS' if not process.returncode else 'FAIL'} {unit}", flush=True)
    report = {"schema": 1, "base": base,
              "source_status": subprocess.check_output(["git", "status", "--porcelain"], cwd=source, text=True),
              "compiler": subprocess.check_output(["clang++-21", "--version"], text=True),
              "vulkan_headers": header_identity,
              "units": results,
              "limitations": "Unmodified reference compile/import inventory only. No linking, hardware execution, artwork loading, game data, or production adapter integration."}
    (args.output / "platform-audit.json").write_text(json.dumps(report, indent=2) + "\n")
    if any(result["exit"] for result in results):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
