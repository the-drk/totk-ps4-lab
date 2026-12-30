#!/usr/bin/env python3
"""Compare preprocessed platform declarations to adapter object symbols, not source guesses."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess


def declared_functions(text):
    # Preprocessed header, including inline bodies. This is a lexical inventory,
    # not an ABI parser; inline definitions and macro branches are listed separately.
    return set(re.findall(r"\b(plat_[a-zA-Z0-9_]+)\s*\(", text))


def provider_counts(text):
    return Counter(re.findall(r"\b[TW]\s+(plat_[a-zA-Z0-9_]+)\s*$", text, re.MULTILINE))


def defined_symbols(text):
    return set(provider_counts(text))


def external_declarations(header):
    return set(re.findall(r"(?m)^\s*(?!static\b)[^;{}\n]*?\b(plat_\w+)\s*\([^;{}]*?\)\s*;", header))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--objects", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--compiler", default="clang")
    args = parser.parse_args()
    header = subprocess.check_output([args.compiler, "-E", "-P", "-x", "c", str(args.header)], text=True)
    # Extract actual external declarations separately from static inline helpers.
    externals = external_declarations(header)
    symbols = subprocess.check_output(["nm", "--defined-only", *map(str, args.objects)], text=True)
    providers = provider_counts(symbols)
    defined = set(providers)
    duplicates = sorted(name for name, count in providers.items() if count > 1)
    required = set()
    if args.baseline:
        baseline = json.loads(args.baseline.read_text())
        if baseline["schema"] != 1:
            raise SystemExit("Unsupported API baseline schema")
        required = set(baseline["required_definitions"])
    unknown = defined - declared_functions(header)
    report = {"external_declarations": sorted(externals), "adapter_definitions": sorted(defined),
              "missing_external_definitions": sorted(externals - defined),
              "unexpected_adapter_definitions": sorted(unknown),
              "duplicate_adapter_definitions": duplicates,
              "limitations": "Lexical declaration inventory for active Linux header branch; object symbol presence is not behavioral or Orbis validation."}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"Adapter defines {len(defined & externals)} of {len(externals)} external platform functions")
    print(f"Missing external definitions: {len(externals - defined)}")
    if duplicates:
        raise SystemExit("Multiple adapter providers: " + ", ".join(duplicates))
    if unknown:
        raise SystemExit("Unexpected adapter symbols: " + ", ".join(sorted(unknown)))
    if required - externals:
        raise SystemExit("Baseline functions absent from external header declarations: "
                         + ", ".join(sorted(required - externals)))
    if required - defined:
        raise SystemExit("Adapter API regression: " + ", ".join(sorted(required - defined)))


if __name__ == "__main__":
    main()
