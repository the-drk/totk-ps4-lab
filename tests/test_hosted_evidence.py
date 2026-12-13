import importlib.util
from pathlib import Path
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location("hosted_evidence", Path(__file__).resolve().parents[1] / "tools/hosted_evidence.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class EvidenceTests(unittest.TestCase):
    def test_build_configuration(self):
        with tempfile.TemporaryDirectory() as raw:
            path = Path(raw) / "CMakeCache.txt"
            path.write_text("# comment\nCMAKE_C_COMPILER:FILEPATH=/usr/bin/clang\n"
                "CMAKE_C_FLAGS:STRING=-O3 -fsanitize=address,undefined\n"
                "CMAKE_EXE_LINKER_FLAGS:STRING=-no-pie\nCMAKE_BUILD_TYPE:STRING=\n"
                "UNRELATED_SECRET:STRING=never retain this\n")
            self.assertEqual(MODULE.build_configuration(path), {
                "CMAKE_C_COMPILER": "/usr/bin/clang", "CMAKE_C_FLAGS": "-O3 -fsanitize=address,undefined",
                "CMAKE_EXE_LINKER_FLAGS": "-no-pie", "CMAKE_BUILD_TYPE": ""})
            path.write_text("CMAKE_C_FLAGS:STRING=-O2\n")
            with self.assertRaises(ValueError):
                MODULE.build_configuration(path)

    def test_query_profile_is_exact(self):
        self.assertEqual(MODULE.QUERY_TESTS, {"upstream_fs_query_contract",
            "upstream_fs_query_failure_contract", "upstream_fs_directory_contract"})

    def parse(self, xml, required=("one",)):
        with tempfile.TemporaryDirectory() as raw:
            path = Path(raw) / "tests.xml"
            path.write_text(xml)
            return MODULE.junit_summary(path, required)

    def test_pass(self):
        self.assertEqual(self.parse('<testsuite><testcase name="one" status="run" time="1.5"/></testsuite>'),
                         [{"name": "one", "seconds": 1.5}])

    def test_missing_extra_duplicate(self):
        for body in ('', '<testcase name="two"/>', '<testcase name="one"/><testcase name="one"/>'):
            with self.subTest(body=body), self.assertRaises(ValueError):
                self.parse(f'<testsuite>{body}</testsuite>')

    def test_nonpassing(self):
        for tag in ("failure", "error", "skipped"):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                self.parse(f'<testsuite><testcase name="one"><{tag}/></testcase></testsuite>')
        with self.assertRaises(ValueError):
            self.parse('<testsuite><testcase name="one" status="notrun"/></testsuite>')

    def test_hash(self):
        with tempfile.TemporaryDirectory() as raw:
            path = Path(raw) / "fixture"
            path.write_bytes(b"abc")
            self.assertEqual(MODULE.artifact(path), {"name": "fixture", "bytes": 3,
                "sha256": "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"})

    def test_invalid_time(self):
        for value in ("nan", "inf", "-1", "nonsense"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.parse(f'<testsuite><testcase name="one" time="{value}"/></testsuite>')
