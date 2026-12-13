import importlib.util
from pathlib import Path
import unittest
import tempfile

SPEC = importlib.util.spec_from_file_location("runtime_object_audit", Path(__file__).resolve().parents[1] / "tools/runtime_object_audit.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class RuntimeAuditTests(unittest.TestCase):
    def test_kernel_identity_resolution_gate(self):
        unit = {"source": "kernel.c", "adapter_satisfied": sorted(MODULE.KERNEL_IDENTITY_SERVICES)}
        MODULE.check_kernel_identity_resolution([unit])
        for missing in MODULE.KERNEL_IDENTITY_SERVICES:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                MODULE.check_kernel_identity_resolution([{**unit,
                    "adapter_satisfied": sorted(MODULE.KERNEL_IDENTITY_SERVICES - {missing})}])

    def test_dispatch_resolution_gate(self):
        unit = {"source": "dispatch.c", "adapter_satisfied": sorted(MODULE.DISPATCH_SERVICES)}
        MODULE.check_dispatch_resolution([unit])
        for missing in MODULE.DISPATCH_SERVICES:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                MODULE.check_dispatch_resolution([{**unit,
                    "adapter_satisfied": sorted(MODULE.DISPATCH_SERVICES - {missing})}])

    def test_query_resolution_gate(self):
        unit = {"source": "fs_host.c", "adapter_satisfied": sorted(MODULE.QUERY_SERVICES)}
        MODULE.check_query_resolution([unit])
        for missing in MODULE.QUERY_SERVICES:
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                MODULE.check_query_resolution([{**unit,
                    "adapter_satisfied": sorted(MODULE.QUERY_SERVICES - {missing})}])

    def test_fingerprint(self):
        with tempfile.TemporaryDirectory() as raw:
            path = Path(raw) / "source.c"
            path.write_bytes(b"abc")
            self.assertEqual(MODULE.fingerprint(path), {"name": "source.c", "bytes": 3,
                "sha256": "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"})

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

    def test_compilation_gate(self):
        units = [{"source": name, "compiled": name in MODULE.REQUIRED_OBJECTS,
                  "missing_headers": MODULE.BLOCKED_HEADERS.get(name, [])} for name in MODULE.UNITS]
        MODULE.check_compilation_gate(units)
        units[0]["compiled"] = False
        with self.assertRaises(ValueError):
            MODULE.check_compilation_gate(units)

    def test_header_boundary_and_incomplete(self):
        units = [{"source": name, "compiled": name in MODULE.REQUIRED_OBJECTS,
                  "missing_headers": MODULE.BLOCKED_HEADERS.get(name, [])} for name in MODULE.UNITS]
        with self.assertRaises(ValueError):
            MODULE.check_compilation_gate(units[:-1])
        for unit in units:
            if unit["source"] == "memory.c":
                unit["missing_headers"] = ["fabricated-other.h"]
        with self.assertRaises(ValueError):
            MODULE.check_compilation_gate(units)
