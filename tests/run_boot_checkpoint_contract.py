"""Exercise real writer subprocess exits and parse their synthetic journals."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run():
    writer, checker = sys.argv[1:]
    with tempfile.TemporaryDirectory() as work:
        for mode, exit_code, status, last, first, pending in (
            ("complete", 0, "complete", "B13", None, False),
            ("interrupt", 23, "interrupted", "B07", "B08", True),
            ("fail", 0, "failed", "B04", "B05", False),
        ):
            path = Path(work) / f"{mode}.jsonl"
            assert subprocess.run([writer, path, mode], check=False).returncode == exit_code
            scan = subprocess.run([sys.executable, checker, path], text=True,
                                  capture_output=True, check=False)
            assert scan.returncode == (0 if status == "complete" else 1), scan
            report = json.loads(scan.stdout)
            assert (report["status"], report["last_success"], report["first_without_success"],
                    report["entered_without_finish"]) == (status, last, first, pending), report
            assert report["peak_memory_bytes"] > 0 and report["last_elapsed_ns"] > 0, report
            assert report["result"] == (9 if mode == "fail" else 0), report
            final = report["checkpoints"][-1]
            assert final["duration_ns"] == (None if pending else 1), final
            assert final["end_bytes"] == (None if pending else final["start_bytes"]), final
            assert final["result"] == (None if pending else report["result"]), final
            if mode == "complete":
                original = path.read_bytes()
                path.write_bytes(original.replace(b'"id":"B04"', b'"id":"B05"', 1))
                scan = subprocess.run([sys.executable, checker, path], capture_output=True, check=False)
                assert scan.returncode == 2 and b"out-of-order checkpoint" in scan.stderr, scan
            if mode == "interrupt":
                with path.open("ab") as stream:
                    stream.write(b'{"event":"finish"')
                scan = subprocess.run([sys.executable, checker, path], text=True,
                                      capture_output=True, check=False)
                assert scan.returncode == 1 and json.loads(scan.stdout)["torn_tail"], scan
                with path.open("ab") as stream:
                    stream.write(b"\n")
                scan = subprocess.run([sys.executable, checker, path], capture_output=True, check=False)
                assert scan.returncode == 2, scan


if __name__ == "__main__":
    run()
