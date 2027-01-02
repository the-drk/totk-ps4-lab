#!/usr/bin/env python3
"""Check original diagnostic build flags and kit safeguards, not console behavior."""
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--targets", nargs="+", default=["totk_lab_probe", "totk_lab_diagnostic"],
                        choices=["totk_lab_probe", "totk_lab_soak_probe", "totk_lab_diagnostic",
                                 "totk_lab_media_diagnostic", "totk_lab_native_diagnostic"])
    args = parser.parse_args()
    build = args.build.resolve()
    commands = json.loads((build / "compile_commands.json").read_text())
    source = Path(__file__).resolve().parents[1] / "src"
    original = [entry for entry in commands if Path(entry["file"]).resolve().is_relative_to(source)]
    if not original:
        raise ValueError("No original source compile commands")
    for entry in original:
        flags = shlex.split(entry["command"])
        if not all(flag in flags for flag in ("-march=btver2", "-mno-avx2", "-mno-fma")):
            raise ValueError("Missing conservative Jaguar flags")
        if any(flag in flags for flag in ("-mavx2", "-mfma", "-march=native")):
            raise ValueError("Unsupported CPU flags")
    targets = []
    for name in args.targets:
        defined = subprocess.check_output(["llvm-nm-21", "--defined-only", str(build / name)], text=True)
        names = {line.split()[-1] for line in defined.splitlines() if line.split()}
        required = {"__wrap_" + fn for fn in ("printf", "fflush", "fwrite", "mprotect", "munmap", "malloc", "pthread_create")}
        required.add("ps4_kit_exit")
        if name == "totk_lab_native_diagnostic":
            required.update({"plat_cpu_count", "plat_cpu_usable", "plat_exe_path", "plat_exe_base",
                             "plat_module_of", "plat_random", "getentropy", "plat_temp_dir",
                             "plat_file_replace", "plat_file_write_atomic"})
        if not required <= names:
            raise ValueError(f"Missing kit safeguard symbols in {name}: {sorted(required - names)}")
        undefined = subprocess.check_output(["llvm-nm-21", "--undefined-only", str(build / name)], text=True)
        imports = {line.split()[-1] for line in undefined.splitlines() if line.split()}
        if any(symbol.startswith(("__wrap_", "__real_", "lab_", "plat_")) for symbol in imports):
            raise ValueError("Unresolved adapter/wrapper import")
        targets.append({"target": name, "safeguards": sorted(required), "imports": sorted(imports)})
    report = {"schema": 1, "original_compile_commands": len(original), "targets": targets,
              "toolchain_manifest_sha256": hashlib.sha256((build / "toolchain-manifest.json").read_bytes()).hexdigest(),
              "limitations": "Flags and selected linked symbol checks only; not instruction audit, import ABI validation, screen presentation or console execution."}
    (build / "readiness-checks.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"PASS {len(original)} original compile commands and {len(targets)} linked safeguard/import checks")


if __name__ == "__main__":
    main()
