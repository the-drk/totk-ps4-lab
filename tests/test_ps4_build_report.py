import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("build_report", Path(__file__).parents[1] / "tools/ps4_build_report.py")
report = importlib.util.module_from_spec(spec)
spec.loader.exec_module(report)


class BuildReportTests(unittest.TestCase):
    def test_known_file_only(self):
        with tempfile.TemporaryDirectory() as raw:
            root = Path(raw)
            path = root / "synthetic"
            path.write_bytes(b"original synthetic fixture")
            value = report.artifact(path, root)
            self.assertEqual(value["path"], "synthetic")
            self.assertEqual(value["sha256"], hashlib.sha256(path.read_bytes()).hexdigest())
            self.assertEqual(value["bytes"], path.stat().st_size)

    def test_sched_targets_are_separate_and_never_overlap(self):
        self.assertEqual(report.selected_targets(False), report.TARGETS)
        self.assertEqual(report.selected_targets(True), ("fiber_contract", "sched_contract"))
        self.assertFalse(set(report.SCHED_TARGETS) & set(report.TARGETS))

    def test_missing_output_rejected(self):
        with tempfile.TemporaryDirectory() as raw:
            root = Path(raw)
            with self.assertRaises(ValueError):
                report.artifact(root / "missing", root)
