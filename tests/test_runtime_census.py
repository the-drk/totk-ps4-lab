from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
import runtime_census as census


class CensusTests(unittest.TestCase):
    def test_classifies_only_observed_blocker(self):
        for header, category in (("layout.h", "generated_header"),
                                 ("romfs_config.h", "generated_header"),
                                 ("vulkan/vulkan.h", "third_party_header"),
                                 ("SDL3/SDL.h", "third_party_header"),
                                 ("windows.h", "windows_header"),
                                 ("io.h", "windows_header"),
                                 ("unexpected.h", "other_missing_header")):
            with self.subTest(header=header):
                self.assertEqual(census.classify_failure(f"fatal error: '{header}' file not found"),
                                 (category, [header]))
        self.assertEqual(census.classify_failure("invalid cpu feature string for builtin"),
                         ("other_compile_error", []))

    def test_jaguar_flags(self):
        self.assertIn("-march=btver2", census.FLAGS)
        self.assertIn("-mno-avx2", census.FLAGS)
        self.assertIn("-mno-fma", census.FLAGS)

    def test_reference_pin_and_cleanliness(self):
        with patch.object(census, "command", side_effect=["wrong"]):
            with self.assertRaisesRegex(ValueError, "source lock"):
                census.validate_reference(Path("ref"), "pin")
        for status in (" M runtime/a.c", "?? runtime/layout.h", "!! runtime/layout.h"):
            with patch.object(census, "command", side_effect=["pin", status]):
                with self.assertRaisesRegex(ValueError, "inputs"):
                    census.validate_reference(Path("ref"), "pin")
        with patch.object(census, "command", side_effect=["pin", ""]) as run:
            self.assertEqual(census.validate_reference(Path("ref"), "pin"), "pin")
            self.assertIn("--ignored", run.call_args.args)

    def test_no_stale_outputs_or_reference_writes(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            reference = base / "ref"
            reference.mkdir()
            with self.assertRaisesRegex(ValueError, "outside"):
                census.prepare_output(reference / "build", reference)
            self.assertFalse((reference / "build").exists())
            output = census.prepare_output(base / "out", reference)
            stale = output / "stale.o"
            stale.write_bytes(b"preserve")
            with self.assertRaisesRegex(ValueError, "empty"):
                census.prepare_output(output, reference)
            self.assertEqual(stale.read_bytes(), b"preserve")


if __name__ == "__main__":
    unittest.main()
