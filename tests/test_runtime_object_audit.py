import importlib.util
from pathlib import Path
import unittest

SPEC = importlib.util.spec_from_file_location("runtime_object_audit", Path(__file__).resolve().parents[1] / "tools/runtime_object_audit.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class RuntimeAuditTests(unittest.TestCase):
    def test_undefined(self):
        strong, weak = MODULE.undefined_symbols("                 U plat_missing\n                 w optional\nobject.o:\n0000 T defined\n")
        self.assertEqual(strong, {"plat_missing"})
        self.assertEqual(weak, {"optional"})

    def test_definitions(self):
        self.assertEqual(MODULE.definitions("00000000 T plat_ok\n00000000 B data\n                 U absent\n00000000 t private\n"),
                         {"plat_ok", "data"})

    def test_classification(self):
        self.assertEqual(MODULE.classify({"plat_ok", "plat_missing", "malloc", "rt_log"}, {"plat_ok"}), {
            "adapter_satisfied": ["plat_ok"], "missing_platform": ["plat_missing"],
            "other_unresolved": ["malloc", "rt_log"]})
