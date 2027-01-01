"""Three fresh synthetic launches, with persistence and checkpoint failure controls."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run(writer, checker):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        snapshots = []
        for i, (mode, stop) in enumerate([("complete", None)] * 3 + [
                ("wrong-build", "B03"), ("no-pad", "B10"), ("corrupt", "B13"),
                ("occupied", "B13")]):
            journal = root / f"boot-{i}.jsonl"
            save = root / f"state-{i}"
            if mode == "occupied":
                save.write_bytes(b"preserve")
            launch = subprocess.run([writer, journal, save, mode], timeout=15)
            scan = subprocess.run([sys.executable, checker, journal], text=True, capture_output=True)
            report = json.loads(scan.stdout)
            mapped = 16384 if stop == "B03" else 32768
            if (launch.returncode != int(bool(stop)) or scan.returncode != int(bool(stop))
                    or report["first_without_success"] != stop or report["scope"] != "synthetic"
                    or report["status"] != ("failed" if stop else "complete")
                    or report["peak_memory_bytes"] != report["checkpoints"][0]["start_bytes"] + mapped):
                raise ValueError((mode, launch.returncode, report))
            if not stop:
                # Read in a separate process after the entire launcher exited.
                snapshots.append(save.read_bytes())
                if report["last_success"] != "B13" or len(report["checkpoints"]) != 14:
                    raise ValueError(report)
            elif stop != "B13" and save.exists():
                raise ValueError("early failure published state")
            elif mode == "occupied" and save.read_bytes() != b"preserve":
                raise ValueError("overwrote existing snapshot")
            print(mode, report["status"], report["last_success"], report["first_without_success"])
        if snapshots != [b"synthetic-v1 position=18 samples=172800000\n"] * 3:
            raise ValueError("unexpected state after process exit")


if __name__ == "__main__":
    run(*sys.argv[1:])
