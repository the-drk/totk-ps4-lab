#!/usr/bin/env python3
"""Compile selected pinned runtime units without stubs; report real unresolved dependencies."""
import argparse
import json
from pathlib import Path
import re
import subprocess

UNITS = ("kernel.c", "ipc.c", "fs_host.c", "memory.c", "loader.c", "romfs.c", "dispatch.c", "hostfn.c")


def undefined_symbols(text):
    # GNU nm -u: weak references are recorded separately and are not hard links.
    strong, weak = set(), set()
    for line in text.splitlines():
        match = re.fullmatch(r"\s*([Uw vVwW])\s+(\S+)\s*", line)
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
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    available = definitions(subprocess.check_output(
        ["nm", "--defined-only", *map(str, args.adapter_objects)], text=True))
    units = []
    for unit in UNITS:
        obj = output / f"{unit}.o"
        flags = ["-O1", "-g", "-march=btver2", "-mno-avx2", "-mno-fma", "-fno-strict-aliasing",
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
            raw = subprocess.check_output(["nm", "-u", str(obj)], text=True)
            (output / f"{unit}.undefined.txt").write_text(raw)
            strong, weak = undefined_symbols(raw)
            item.update(classify(strong, available))
            item["weak_unresolved"] = sorted(weak)
        units.append(item)
    report = {"schema": 1, "reference_commit": actual, "units": units,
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
