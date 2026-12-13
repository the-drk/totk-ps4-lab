import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
spec = importlib.util.spec_from_file_location("legacy_audit", TOOLS / "legacy_platform_audit.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


class LegacyAuditTests(unittest.TestCase):
    def test_unexpected_base_rejected_before_output(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "new"
            argv = ["audit", "--source", directory, "--sdk", directory,
                    "--sysroot", directory, "--output", str(output)]
            with patch.object(sys, "argv", argv), patch.object(audit.subprocess, "check_output", return_value="wrong\n"):
                with self.assertRaisesRegex(ValueError, "exact base"):
                    audit.main()
            self.assertFalse(output.exists())

    def test_existing_output_never_overwritten(self):
        with tempfile.TemporaryDirectory() as directory:
            marker = Path(directory) / "keep"
            marker.write_text("existing user evidence")
            argv = ["audit", "--source", directory, "--sdk", directory,
                    "--sysroot", directory, "--output", directory]
            with patch.object(sys, "argv", argv), patch.object(audit.subprocess, "check_output", return_value=audit.BASE):
                with self.assertRaises(FileExistsError):
                    audit.main()
            self.assertEqual(marker.read_text(), "existing user evidence")

    def test_units_are_fixed_real_sources(self):
        self.assertEqual(len(audit.UNITS), 14)
        self.assertEqual(len(set(audit.UNITS)), 14)
        self.assertTrue(all(not Path(unit).is_absolute() and ".." not in Path(unit).parts for unit in audit.UNITS))
