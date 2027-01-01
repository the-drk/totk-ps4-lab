import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("build_report", Path(__file__).parents[1] / "tools/ps4_build_report.py")
report = importlib.util.module_from_spec(spec)
spec.loader.exec_module(report)


class BuildReportTests(unittest.TestCase):
    def test_known_file_only(self):
        with tempfile.TemporaryDirectory() as raw:
            root = Path(raw)
            path = root / "synthetic"
            path.write_bytes(b"original synthetic fixture")
            value = report.artifact(path, root)
            self.assertEqual(value["path"], "synthetic")
            self.assertEqual(value["sha256"], hashlib.sha256(path.read_bytes()).hexdigest())
            self.assertEqual(value["bytes"], path.stat().st_size)

    def test_missing_output_rejected(self):
        with tempfile.TemporaryDirectory() as raw:
            root = Path(raw)
            with self.assertRaises(ValueError):
                report.artifact(root / "missing", root)

    def test_only_named_undefined_dynamic_entries_are_reported(self):
        output = """Symbol table '.dynsym' contains 4 entries:
   Num:    Value          Size Type    Bind   Vis      Ndx Name
     0: 0000000000000000     0 NOTYPE  LOCAL  DEFAULT  UND
     1: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND api@LIB_1 (2)
     2: 0000000000000000     0 NOTYPE  WEAK   DEFAULT  UND optional
     3: 0000000000000004     4 FUNC    GLOBAL DEFAULT   13 defined
Symbol table '.symtab' contains 1 entry:
     0: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND static_ref
"""
        self.assertEqual(report.dynamic_undefined_symbols(output), [
            {"name": "api@LIB_1 (2)", "binding": "GLOBAL"},
            {"name": "optional", "binding": "WEAK"},
        ])

    def test_absent_dynamic_table_differs_from_empty_imports(self):
        self.assertIsNone(report.dynamic_undefined_symbols(""))
        self.assertEqual(report.dynamic_undefined_symbols(
            "Symbol table '.dynsym' contains 1 entry:\n"
            "0: 0000000000000000 0 NOTYPE LOCAL DEFAULT UND\n"), [])
