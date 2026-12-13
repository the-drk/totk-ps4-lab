#!/usr/bin/env python3
"""Fail closed before executing Jaguar-targeted synthetic tests on Linux hosts.

This is a capability preflight, not instruction emulation or a console ISA audit.
Linux's AVX flag includes kernel-enabled extended-register state support.
"""
import argparse
import json
from pathlib import Path
import platform

# Conservative btver2 execution baseline. Keep the compiler target unchanged.
REQUIRED = frozenset("ssse3 sse4_1 sse4_2 avx f16c bmi1 aes pclmulqdq popcnt cx16 movbe xsave".split())


def inspect(cpuinfo, machine):
    processors = []
    for block in cpuinfo.strip().split("\n\n"):
        fields = dict(line.split(":", 1) for line in block.splitlines() if ":" in line)
        fields = {key.strip(): value.strip() for key, value in fields.items()}
        if "processor" in fields:
            processors.append(fields)
    flags = set.intersection(*(set(p.get("flags", "").split()) for p in processors)) if processors else set()
    missing = sorted(REQUIRED - flags)
    return {"schema": 1, "machine": machine, "processors": len(processors),
            "models": sorted({p.get("model name", "unknown") for p in processors}),
            "required": sorted(REQUIRED), "missing": missing,
            "supported": machine in ("x86_64", "amd64") and bool(processors) and not missing,
            "limitations": "Linux advertised capability intersection only; not full instruction coverage, timing or PS4 correctness."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        cpuinfo = Path("/proc/cpuinfo").read_text() if platform.system() == "Linux" else ""
    except OSError:
        cpuinfo = ""
    result = inspect(cpuinfo, platform.machine().lower())
    text = json.dumps(result, indent=2) + "\n"
    if args.output:
        args.output.write_text(text)
    print(text, end="")
    if not result["supported"]:
        raise SystemExit("Host cannot be validated for Jaguar execution; cross-compilation is still allowed. Use a capable hosted runner; do not lower target flags silently.")


if __name__ == "__main__":
    main()
