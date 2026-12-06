#!/usr/bin/env python3
"""Produce a bounded inventory of known Linux adapter blockers, not a complete audit."""
import argparse
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
PATTERNS = {
    "linux_vm_tracking": r'userfaultfd|PAGEMAP_SCAN|/proc/self/pagemap',
    "linux_syscalls": r'SYS_[A-Za-z0-9_]+',
    "signals_and_context": r'sigaction\(|pthread_kill\(|ucontext|REG_RIP|REG_RSP',
    "linux_thread_api": r'pthread_.*_np\(|sched_setaffinity|sched_getaffinity',
}


def inventory(text):
    return {category: [{"line": index, "matches": sorted(set(re.findall(pattern, line)))}
                       for index, line in enumerate(text.splitlines(), 1) if re.search(pattern, line)]
            for category, pattern in PATTERNS.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = ROOT / "refs/pc-recomp/runtime/platform/linux.c"
    lock = json.loads((ROOT / "sources.lock.json").read_text())
    report = {"source_commit": lock["sources"]["pc-recomp"]["commit"],
              "file": "runtime/platform/linux.c", "findings": inventory(source.read_text()),
              "limitations": "Pattern inventory only; no reachability or Orbis compatibility proof."}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({key: len(value) for key, value in report["findings"].items()}, indent=2))


if __name__ == "__main__":
    main()
