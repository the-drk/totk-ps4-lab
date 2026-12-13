import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from race_evidence import RACES, LIFECYCLE
from hosted_evidence import junit_summary


class RaceCoverage(unittest.TestCase):
    def summary(self, names, required):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "suite.xml"
            path.write_text("<testsuite>" + "".join(
                f'<testcase name="{name}" status="run" time="0.1"/>' for name in names
            ) + "</testsuite>")
            return junit_summary(path, required)

    def test_exact_profiles(self):
        self.assertEqual(len(self.summary(RACES, RACES)), 2)
        self.assertEqual(len(self.summary(LIFECYCLE, LIFECYCLE)), 1)

    def test_mixed_profile_rejected(self):
        with self.assertRaises(ValueError):
            self.summary(RACES | LIFECYCLE, RACES)

    def test_missing_race_rejected(self):
        with self.assertRaises(ValueError):
            self.summary({"experimental_vm_epoch_contract"}, RACES)
