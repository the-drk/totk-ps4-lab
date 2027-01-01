from pathlib import Path
import json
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

    def test_service_index_separates_hidden_and_weak_imports(self):
        units = [{"source": "b.c", "outcome": "compiled",
                  "missing_platform": ["plat_a"], "weak_unresolved": ["plat_b", "other"]},
                 {"source": "blocked.c", "outcome": "generated_header"},
                 {"source": "a.c", "outcome": "compiled",
                  "missing_platform": ["plat_a", "plat_new"], "weak_unresolved": []}]
        index = census.service_index(units, {"plat_a", "plat_b"}, {"kernel": ["plat_a", "plat_b"]})
        self.assertEqual(index["observed_strong_count"], 2)
        self.assertEqual(index["observed_by_group"], {"kernel": 1, "Unclassified": 1})
        self.assertEqual(index["weak_references"], {"plat_b": ["b.c"]})
        self.assertEqual(index["unclassified"], ["plat_new"])
        self.assertEqual(index["services"][0]["consumers"], ["a.c", "b.c"])
        self.assertEqual(index["services"][1]["consumers"], [])
        self.assertFalse(index["services"][2]["declared"])

    def test_cross_unit_imports_and_unknowns(self):
        units = [{"source": "a.c", "outcome": "compiled", "exports": ["peer"],
                  "missing_platform": [], "other_unresolved": [], "weak_unresolved": []},
                 {"source": "b.c", "outcome": "compiled", "exports": [],
                  "missing_platform": ["plat_missing"], "weak_unresolved": ["optional"],
                  "other_unresolved": ["peer", "malloc", "ZSTD_decompress", "surprise"]}]
        report = census.import_index(units, {"memory": ["plat_missing"]})
        rows = {r["symbol"]: r for r in report["imports"]}
        self.assertEqual(report["unclassified"], ["surprise"])
        self.assertEqual(rows["peer"]["providers"], ["a.c"])
        self.assertEqual(rows["plat_missing"]["strong_consumers"], ["b.c"])
        self.assertEqual(rows["optional"]["weak_consumers"], ["b.c"])
        self.assertEqual(rows["ZSTD_decompress"]["group"], "M5 compressed resources")

    def test_strong_and_weak_providers(self):
        unit = {"source": "primary.c", "outcome": "compiled", "exports": ["a", "b"],
                "missing_platform": [], "other_unresolved": ["a", "fallback"], "weak_unresolved": []}
        other = dict(unit, source="secondary.c", exports=["b"], weak_exports=["a", "fallback"])
        report = census.import_index([unit, other], {})
        self.assertEqual(report["duplicate_strong"], {"b": ["primary.c", "secondary.c"]})
        by_name = {r["symbol"]: r for r in report["imports"]}
        self.assertEqual(by_name["a"]["providers"], ["primary.c"])
        self.assertEqual(by_name["a"]["weak_providers"], ["secondary.c"])
        self.assertEqual(by_name["fallback"]["group"], "Weak fallback only")

    def test_service_groups_have_one_owner(self):
        with self.assertRaisesRegex(ValueError, "Duplicate service"):
            census.service_index([], set(), {"A": ["plat_a"], "B": ["plat_a"]})
        groups = json.loads((TOOLS.parent / "ci/runtime-service-groups.json").read_text())
        expected = {symbol for group in groups.values() for symbol in group}
        index = census.service_index([], expected, groups)
        self.assertEqual(index["missing_external_count"], 72)
        self.assertEqual(index["unclassified"], [])
        self.assertFalse(index["observed_strong_count"])


if __name__ == "__main__":
    unittest.main()
