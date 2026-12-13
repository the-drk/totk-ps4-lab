import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from core_evidence import BINARIES
from hosted_evidence import junit_summary


class CoreCoverage(unittest.TestCase):
    def check_cases(self, names):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "tests.xml"
            path.write_text("<testsuite>" + "".join(
                f'<testcase name="{name}" status="run" time="0.1"/>' for name in names
            ) + "</testsuite>")
            return junit_summary(path, BINARIES)

    def test_exact_coverage(self):
        self.assertEqual(len(self.check_cases(BINARIES)), 11)

    def test_missing_case_rejected(self):
        with self.assertRaises(ValueError):
            self.check_cases(list(BINARIES)[1:])

    def test_extra_case_rejected(self):
        with self.assertRaises(ValueError):
            self.check_cases([*BINARIES, "unexpected"])

    def test_duplicate_case_rejected(self):
        with self.assertRaises(ValueError):
            self.check_cases([*BINARIES, next(iter(BINARIES))])
