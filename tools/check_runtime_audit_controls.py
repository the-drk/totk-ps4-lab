#!/usr/bin/env python3
"""Hosted negative controls in disposable clones, never mutate refs/ itself."""
import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--adapter-objects", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    script = Path(__file__).resolve().with_name("runtime_object_audit.py")
    cases = (
        ("tracked-edit", "runtime/dispatch.c", "Reference contains modifications"),
        ("untracked-header", "runtime/laboratory-untracked.h", "Reference contains modifications"),
        ("wrong-head", None, "Reference commit does not match source lock"),
    )
    for name, relative, expected in cases:
        clone = output / name
        # Unique output paths make accidental reuse a failure, not a cleanup of
        # potentially user-owned files. No recursive deletion or refs mutation.
        subprocess.run(["git", "clone", "--shared", "--no-hardlinks", str(args.reference.resolve()), str(clone)],
                       check=True, capture_output=True, text=True)
        if relative:
            path = clone / relative
            with path.open("a", encoding="utf-8") as stream:
                stream.write("\n/* original laboratory negative control */\n")
        else:
            # References are intentionally depth-one; create an empty local
            # checkpoint in this disposable clone rather than fetching history.
            subprocess.run(["git", "-C", str(clone), "-c", "user.name=Laboratory control",
                            "-c", "user.email=control@invalid.example", "-c", "core.hooksPath=/dev/null",
                            "commit", "--allow-empty", "-m", "Original runtime audit revision control"],
                           check=True, capture_output=True, text=True)
        command = [sys.executable, str(script), "--reference", str(clone), "--adapter-objects",
                   *[str(path.resolve()) for path in args.adapter_objects],
                   "--output", str(output / f"{name}-audit")]
        process = subprocess.run(command, capture_output=True, text=True)
        (output / f"{name}.log").write_text(process.stdout + process.stderr)
        if process.returncode == 0 or expected not in process.stderr:
            raise SystemExit(f"Runtime audit negative control did not fail as expected: {name}")
        if (output / f"{name}-audit/runtime-object-audit.json").exists():
            raise SystemExit(f"Rejected input produced successful audit evidence: {name}")
        print(f"PASS runtime audit rejects {name} before compilation/evidence generation")


if __name__ == "__main__":
    main()
