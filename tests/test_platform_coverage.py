import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("coverage_tool", Path(__file__).parents[1] / "tools/platform_coverage.py")
coverage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(coverage)


class CoverageTests(unittest.TestCase):
    def test_function_names_not_types(self):
        self.assertEqual(coverage.declared_functions("void plat_wait_ns(uint64_t n);\nPlatMutex m;"),
                         {"plat_wait_ns"})

    def test_defined_text_symbols_only(self):
        sample = "0000 T plat_event_set\n0001 W plat_override\n U plat_missing\n0002 t private_helper\n0003 D plat_data\n"
        self.assertEqual(coverage.defined_symbols(sample), {"plat_event_set", "plat_override"})

    def test_duplicate_strong_or_weak_providers(self):
        sample = "a.o:\n0000 T plat_a\n0001 t plat_local\nb.o:\n0000 W plat_a\n U plat_b\n"
        self.assertEqual(coverage.provider_counts(sample), {"plat_a": 2})

    def test_external_declarations_skip_inline_bodies(self):
        header = "int plat_external(int x);\nstatic inline int plat_helper(int x) { return x; }\n"
        self.assertEqual(coverage.external_declarations(header), {"plat_external"})
