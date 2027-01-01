import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
from check_evidence_coverage import LANES, difference, lane_pattern


class EvidenceCoverageTests(unittest.TestCase):
    def test_every_lane_has_a_pattern_matching_its_own_names(self):
        workflows = Path(__file__).parents[1] / ".github/workflows"
        for workflow, directory, required in LANES:
            with self.subTest(directory=directory):
                pattern = lane_pattern((workflows / workflow).read_text(), directory)
                self.assertEqual(difference(required, pattern, required), ([], []))

    def test_unlisted_and_missing_tests_are_reported(self):
        self.assertEqual(difference(["up_a", "up_new", "other"], "up_", {"up_a", "up_gone"}),
                         (["up_gone"], ["up_new"]))

    def test_missing_pattern_is_an_error(self):
        with self.assertRaises(ValueError):
            lane_pattern("ctest --test-dir build/other -R 'x'", "build/dispatch")
