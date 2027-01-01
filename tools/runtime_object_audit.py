#!/usr/bin/env python3
"""Compile selected pinned runtime units without stubs; report real unresolved dependencies."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

UNITS = ("kernel.c", "ipc.c", "fs_host.c", "memory.c", "loader.c", "romfs.c", "dispatch.c", "hostfn.c")
REQUIRED_OBJECTS = {"kernel.c", "ipc.c", "fs_host.c", "dispatch.c", "hostfn.c"}
BLOCKED_HEADERS = {"memory.c": ["layout.h"], "loader.c": ["layout.h"], "romfs.c": ["romfs_config.h"]}
QUERY_SERVICES = {"plat_fs_kind", "plat_fs_links", "plat_fs_list", "plat_fs_mtime",
                  "plat_fs_os_error", "plat_fs_space"}
DISPATCH_SERVICES = {"plat_mem_alloc", "plat_mem_protect", "plat_commit_info"}
KERNEL_IDENTITY_SERVICES = {"plat_thread_id", "plat_yield", "plat_cpu_usable", "plat_exe_base", "plat_module_of"}


def fingerprint(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return {"name": path.name, "bytes": path.stat().st_size, "sha256": digest.hexdigest()}


def check_query_resolution(units):
    fs = next(unit for unit in units if unit["source"] == "fs_host.c")
    if not QUERY_SERVICES <= set(fs.get("adapter_satisfied", [])):
        raise ValueError("Real fs_host object no longer resolves every read-only query service")


def check_dispatch_resolution(units):
    dispatch = next(unit for unit in units if unit["source"] == "dispatch.c")
    if not DISPATCH_SERVICES <= set(dispatch.get("adapter_satisfied", [])):
        raise ValueError("Real dispatch object no longer resolves every native memory service")


def check_kernel_identity_resolution(units):
    kernel = next(unit for unit in units if unit["source"] == "kernel.c")
    if not KERNEL_IDENTITY_SERVICES <= set(kernel.get("adapter_satisfied", [])):
        raise ValueError("Real kernel object no longer resolves native identity/yield services")


def undefined_symbols(text):
    # GNU nm -u: weak references are recorded separately and are not hard links.
    strong, weak = set(), set()
    for line in text.splitlines():
        match = re.fullmatch(r"\s*([UwvVW])\s+(\S+)\s*", line)
        if match:
            kind, name = match.groups()
            (strong if kind == "U" else weak).add(name)
    return strong, weak


def definitions(text):
    return set(re.findall(r"(?m)^\s*[0-9a-fA-F]+\s+[TDBRWVC]\s+(\S+)\s*$", text))


def classify(symbols, available):
    return {"adapter_satisfied": sorted(symbols & available),
            "missing_platform": sorted(s for s in symbols - available if s.startswith("plat_")),
            "other_unresolved": sorted(s for s in symbols - available if not s.startswith("plat_"))}


def check_compilation_gate(units):
    by_name = {unit["source"]: unit for unit in units}
    if set(by_name) != set(UNITS) or len(units) != len(UNITS):
        raise ValueError("Incomplete or duplicate runtime compilation inventory")
    for name in REQUIRED_OBJECTS:
        if not by_name[name]["compiled"]:
            raise ValueError(f"Runtime object compilation regression: {name}")
    for name, headers in BLOCKED_HEADERS.items():
        unit = by_name[name]
        if unit["compiled"] or unit.get("missing_headers") != headers:
            raise ValueError(f"Generated-header boundary changed: {name}; review explicitly")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--adapter-objects", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--compiler", default="clang")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    lock = json.loads((root / "sources.lock.json").read_text())
    expected = lock["sources"]["pc-recomp"]["commit"]
    actual = subprocess.check_output(["git", "-C", str(args.reference), "rev-parse", "HEAD"], text=True).strip()
    if actual != expected:
        raise SystemExit("Reference commit does not match source lock")
    # A matching HEAD does not prove that the compiler saw pinned source bytes.
    # Reject tracked edits and untracked nonignored include candidates rather
    # than accepting a locally altered reference under the same commit identity.
    dirty = subprocess.check_output(["git", "-C", str(args.reference), "status", "--porcelain"], text=True)
    if dirty:
        raise SystemExit("Reference contains modifications; refusing unpinned runtime evidence")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    available = definitions(subprocess.check_output(
        ["nm", "--defined-only", *map(str, args.adapter_objects)], text=True))
    units = []
    objects = []
    for unit in UNITS:
        obj = output / f"{unit}.o"
        flags = ["-O1", "-g", "-march=x86-64-v2", "-fno-strict-aliasing",
                 "-Werror=implicit-function-declaration", "-Werror=incompatible-pointer-types"]
        process = subprocess.run([args.compiler, *flags, "-I", str(args.reference / "runtime"),
                                  "-c", str(args.reference / "runtime" / unit), "-o", str(obj)],
                                 capture_output=True, text=True)
        (output / f"{unit}.log").write_text(process.stdout + process.stderr)
        item = {"source": unit, "compiled": process.returncode == 0}
        if process.returncode:
            item["missing_headers"] = sorted(set(re.findall(r"fatal error: ['<]([^'>]+)[>'] file not found", process.stderr)))
            item["diagnostic_log"] = f"{unit}.log"
        else:
            objects.append(obj)
            raw = subprocess.check_output(["nm", "-u", str(obj)], text=True)
            (output / f"{unit}.undefined.txt").write_text(raw)
            strong, weak = undefined_symbols(raw)
            item.update(classify(strong, available))
            item["weak_unresolved"] = sorted(weak)
        units.append(item)
    check_compilation_gate(units)
    check_query_resolution(units)
    check_dispatch_resolution(units)
    check_kernel_identity_resolution(units)
    subprocess.run(["python3", str(args.reference / "tools/check_isa.py"),
                    "--objdump", "/usr/bin/objdump", *map(str, objects)], check=True)
    # A relocatable link resolves actual inter-object references while preserving
    # missing services as undefined. It neither loads nor runs the runtime.
    combined = output / "runtime-partial.o"
    subprocess.run(["ld", "-r", "-o", str(combined), *map(str, objects)], check=True)
    raw = subprocess.check_output(["nm", "-u", str(combined)], text=True)
    (output / "runtime-partial.undefined.txt").write_text(raw)
    strong, weak = undefined_symbols(raw)
    before = {symbol for unit in units for category in ("adapter_satisfied", "missing_platform", "other_unresolved")
              for symbol in unit.get(category, [])}
    partial = classify(strong, available)
    partial["weak_unresolved"] = sorted(weak)
    partial["resolved_between_runtime_objects"] = sorted(before - strong)
    # Include adapter objects too: a second relocatable link detects accidental
    # duplicate production definitions and exposes native libc/pthread dependencies.
    adapted = output / "runtime-with-adapters-partial.o"
    subprocess.run(["ld", "-r", "-o", str(adapted), str(combined), *map(str, args.adapter_objects)], check=True)
    adapted_raw = subprocess.check_output(["nm", "-u", str(adapted)], text=True)
    (output / "runtime-with-adapters-partial.undefined.txt").write_text(adapted_raw)
    adapted_strong, _ = undefined_symbols(adapted_raw)
    if {name for name in adapted_strong if name.startswith("plat_")} != set(partial["missing_platform"]):
        raise SystemExit("Adapter partial link changed unresolved platform inventory unexpectedly")
    source_inputs = [args.reference / "runtime" / unit for unit in UNITS]
    source_inputs += [args.reference / "runtime/platform/platform.h", args.reference / "tools/check_isa.py"]
    report = {"schema": 3, "reference_commit": actual, "units": units, "partial_link": partial,
              "compiler": subprocess.check_output([args.compiler, "--version"], text=True).splitlines()[0],
              "compile_flags": flags, "source_inputs": [fingerprint(path) for path in source_inputs],
              "adapter_inputs": [fingerprint(path) for path in args.adapter_objects],
              "runtime_objects": [fingerprint(path) for path in objects],
              "partial_link_objects": [fingerprint(combined), fingerprint(adapted)],
              "runtime_object_isa_check": "passed pinned conservative checker",
              "adapter_definition_count": len(available),
              "limitations": "Selected standalone object compilation only. Missing generated headers are not "
                              "fabricated. Non-platform symbols can be supplied by other runtime units or libc; "
                              "this is not a complete runtime link, license audit, SDK compile or boot proof."}
    (output / "runtime-object-audit.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"compiled": sum(unit["compiled"] for unit in units), "units": len(units),
                      "missing_platform": sorted({s for unit in units for s in unit.get("missing_platform", [])})}, indent=2))
    # A broken invocation should not silently turn every unit into a known blocker.
    if not any(unit["compiled"] for unit in units):
        raise SystemExit("No runtime units compiled; inspect diagnostics")


if __name__ == "__main__":
    main()
