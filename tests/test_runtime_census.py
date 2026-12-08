import importlib.util
from pathlib import Path
import unittest

SPEC = importlib.util.spec_from_file_location("runtime_census", Path(__file__).resolve().parents[1] / "tools/runtime_census.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class CensusTests(unittest.TestCase):
    def test_generated_header(self):
        err = "x.c:14:10: fatal error: 'layout.h' file not found\n"
        self.assertEqual(MODULE.classify_failure(err), ("generated_header", ["layout.h"]))

    def test_third_party_header(self):
        err = "x.c:1:10: fatal error: 'vulkan/vulkan.h' file not found\n"
        self.assertEqual(MODULE.classify_failure(err)[0], "third_party_header")
        err = "x.c:1:10: fatal error: 'SDL3/SDL.h' file not found\n"
        self.assertEqual(MODULE.classify_failure(err)[0], "third_party_header")

    def test_mixed_missing_headers_are_not_called_generated(self):
        err = "fatal error: 'layout.h' file not found\nfatal error: 'mystery.h' file not found\n"
        self.assertEqual(MODULE.classify_failure(err)[0], "missing_header")

    def test_other_error(self):
        err = "sha256.c:81:22: error: invalid cpu feature string for builtin\n"
        kind, detail = MODULE.classify_failure(err)
        self.assertEqual(kind, "other")
        self.assertIn("invalid cpu feature", detail[0])

    def test_plat_undefined_and_definitions(self):
        text = "                 U plat_a\n                 U malloc\n00000000 T plat_b\n                 U plat_c\n"
        self.assertEqual(MODULE.plat_undefined(text), ["plat_a", "plat_c"])
        self.assertEqual(MODULE.defined_names(text), {"plat_b"})


if __name__ == "__main__":
    unittest.main()
