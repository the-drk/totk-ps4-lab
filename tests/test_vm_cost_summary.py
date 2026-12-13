import json
import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from vm_cost_summary import CASES, TIMES, samples, summarize


class VmCostSummary(unittest.TestCase):
    def rows(self, duration=100):
        return [{"kind": "synthetic_vm16_cost", "pages": p, "dirty": d, "repeats": 1000,
                 **{name: duration for name in TIMES}} for p, d in sorted(CASES) for _ in range(5)]

    def write(self, path, rows):
        path.write_text("".join(json.dumps(row) + "\n" for row in rows))

    def test_paired_medians(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            self.write(path / "baseline.jsonl", self.rows(100))
            self.write(path / "batched.jsonl", self.rows(50))
            report = summarize(path)
            self.assertEqual(len(report["cases"]), 4)
            self.assertTrue(all(case["reset_baseline_over_batched"] == 2 for case in report["cases"]))

    def test_rejects_incomplete(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "rows.jsonl"
            self.write(path, self.rows()[:-1])
            with self.assertRaises(ValueError):
                samples(path)

    def test_rejects_invalid_duration(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "rows.jsonl"
            rows = self.rows()
            rows[0]["reset_total_ns"] = -1
            self.write(path, rows)
            with self.assertRaises(ValueError):
                samples(path)
