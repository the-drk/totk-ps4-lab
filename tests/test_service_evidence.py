import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from service_evidence import BINARIES
from hosted_evidence import junit_summary


class ServiceCoverage(unittest.TestCase):
    def check_cases(self, names):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "services.xml"
            path.write_text('<testsuite>' + ''.join(
                f'<testcase name="{name}" time="0.01" status="run"/>' for name in names) + '</testsuite>')
            return junit_summary(path, BINARIES)

    def test_exact(self):
        self.assertEqual(len(self.check_cases(BINARIES)), 13)

    def test_missing(self):
        with self.assertRaises(ValueError):
            self.check_cases(list(BINARIES)[:-1])

    def test_duplicate(self):
        with self.assertRaises(ValueError):
            self.check_cases(list(BINARIES) + [next(iter(BINARIES))])

    def test_extra(self):
        with self.assertRaises(ValueError):
            self.check_cases(list(BINARIES) + ["unrelated"])
