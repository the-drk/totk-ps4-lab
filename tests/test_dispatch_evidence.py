import sys
from pathlib import Path
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
from dispatch_evidence import REQUIRED
from hosted_evidence import junit_summary


class DispatchEvidenceTests(unittest.TestCase):
    def test_exact_expanded_coverage(self):
        self.assertEqual(len(REQUIRED), 55)
        self.assertEqual(sum("native_page" in name for name in REQUIRED), 6)
        self.check_names(REQUIRED)

    def check_names(self, names):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "tests.xml"
            path.write_text('<testsuite>' + ''.join(
                f'<testcase name="{name}" time="0.1"/>' for name in names) + '</testsuite>')
            return junit_summary(path, REQUIRED)

    def test_missing_native_page_rejected(self):
        with self.assertRaises(ValueError):
            self.check_names(REQUIRED - {"upstream_runtime_hostfn_native_page_2"})

    def test_each_reroute_mode_and_failure_controls_required(self):
        for suffix in ("mode_0", "mode_1", "mode_2", "failure_contract"):
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                self.check_names(REQUIRED - {"upstream_runtime_reroute16_" + suffix})

    def test_each_kernel_mode_required(self):
        for suffix in ("mode_0", "mode_1", "mode_2", "restart",
                       "ps4_storage_restart", "ps4_storage_before_ready", "ps4_storage_after_ready",
                       "inherit_baseline", "inherit_backport",
                       *(f"{variant}_{case}" for variant in ("integrated", "integrated_serialized")
                         for case in ("mode_0", "mode_1", "mode_2", "restart", "inherit", "loader", "session"))):
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                self.check_names(REQUIRED - {f"upstream_runtime_kernel16_{suffix}"})

    def test_missing_fs_host_rejected(self):
        for suffix in ("contract", "recovery", "serialized_contract", "serialized_recovery", "serialized_rename",
                       "superseded_recovery", "close_race", "unsynced_publish",
                       "combined_recovery", "combined_close_race",
                       "combined_serialized_recovery", "combined_serialized_close_race"):
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                self.check_names(REQUIRED - {f"upstream_runtime_fs_host_{suffix}"})

    def test_unexpected_case_rejected(self):
        with self.assertRaises(ValueError):
            self.check_names(REQUIRED | {"unexpected"})
