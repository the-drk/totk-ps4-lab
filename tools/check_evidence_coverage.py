#!/usr/bin/env python3
"""Compare each evidence script's exact test set with what its CI lane would run.

An evidence script rejects a lane whose tests differ from its list, but only
after the whole lane has run, and only when that workflow's path filter fires.
This reads the test names of a configured build and each workflow's own
`ctest -R` pattern, so a new matching test is reported on every push.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import core_evidence
import dispatch_evidence
import race_evidence
import service_evidence

# (workflow, ctest directory in that workflow, names the evidence script requires)
LANES = (
    ("runtime-dispatch.yml", "build/dispatch", dispatch_evidence.REQUIRED),
    ("platform-services.yml", "build/services", service_evidence.BINARIES),
    ("core-runtime.yml", "build/core", core_evidence.BINARIES),
    ("core-races.yml", "build/races", race_evidence.RACES),
    ("core-races.yml", "build/epoch-failures", race_evidence.LIFECYCLE),
)


def lane_pattern(text, directory):
    found = re.search(rf"ctest --test-dir {re.escape(directory)} -R '([^']+)'", text)
    if not found:
        raise ValueError(f"No ctest pattern for {directory}")
    return found.group(1)


def difference(names, pattern, required):
    selected = {name for name in names if re.search(pattern, name)}
    return sorted(set(required) - selected), sorted(selected - set(required))


def configured_tests(build):
    listing = subprocess.check_output(["ctest", "--test-dir", str(build), "--show-only=json-v1"], text=True)
    return [test["name"] for test in json.loads(listing)["tests"]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True,
                        help="configured build with TOTK_PC_SOURCE set")
    args = parser.parse_args()
    names = configured_tests(args.build)
    workflows = Path(__file__).resolve().parents[1] / ".github/workflows"
    failed = False
    for workflow, directory, required in LANES:
        pattern = lane_pattern((workflows / workflow).read_text(), directory)
        missing, extra = difference(names, pattern, required)
        if missing or extra:
            failed = True
            print(f"FAIL {workflow} {directory}: missing={missing} extra={extra}")
    if failed:
        raise SystemExit("Update the evidence script's required tests or the workflow pattern")
    print(f"PASS evidence coverage: {len(LANES)} lanes against {len(names)} configured tests")


if __name__ == "__main__":
    main()
