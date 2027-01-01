import contextlib
import io
import json
import tempfile
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("diagnostic", Path(__file__).parents[1] / "tools/check_diagnostic.py")
diagnostic = importlib.util.module_from_spec(spec)
spec.loader.exec_module(diagnostic)


def records():
    result = [{"schema": 4, "event": "begin", "app": "totk-ps4-lab", "game_runtime": False}]
    for name in diagnostic.SUITES:
        result += [{"event": "suite_begin", "name": name},
                   {"event": "suite_end", "name": name, "result": 0}]
    return result + [{"event": "summary", "suites": len(diagnostic.SUITES), "failures": 0,
                      "negative_control": False, "journal_error": False}]


class DiagnosticTests(unittest.TestCase):
    def test_complete(self):
        diagnostic.validate(records())

    def test_incomplete(self):
        with self.assertRaises(ValueError):
            diagnostic.validate(records()[:-1])

    def test_failed_suite(self):
        data = records()
        data[2]["result"] = 1
        with self.assertRaises(ValueError):
            diagnostic.validate(data)

    def test_journal_error(self):
        data = records()
        data[-1]["journal_error"] = True
        with self.assertRaises(ValueError):
            diagnostic.validate(data)


class RetrievedJournalTests(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.path = Path(root.name) / "report.jsonl"
        self.output = io.StringIO()
        self.enterContext(contextlib.redirect_stdout(self.output))

    def write(self, data):
        self.path.write_bytes(b"".join(json.dumps(r).encode() + b"\n" for r in data))

    def test_relaunch(self):
        self.write(records())
        with self.assertRaisesRegex(ValueError, "at least 2"):
            diagnostic.check_journal(self.path)
        diagnostic.check_journal(self.path, min_runs=1)
        self.write(records() * 2)
        before = self.path.read_bytes()
        diagnostic.check_journal(self.path)
        self.assertEqual(self.path.read_bytes(), before)

    def test_compare_copies(self):
        self.write(records() * 3)
        data = self.path.read_bytes()
        first = self.path.with_name("first.jsonl")
        first.write_bytes(data[:len(data) // 3])
        diagnostic.check_journal(self.path, before=first)
        for invalid in (b"", data, data.replace(b"time", b"fake")[:len(data) // 3],
                        data.split(b"\n", 1)[0] + b"\n"):
            first.write_bytes(invalid)
            with self.assertRaises(ValueError):
                diagnostic.check_journal(self.path, before=first)

    def test_interruption_before_relaunch(self):
        self.write(records()[:4] + records() * 2)
        with self.assertRaisesRegex(ValueError, "1 of 3"):
            diagnostic.check_journal(self.path)
        self.assertIn("missing suite_end allocation", self.output.getvalue())
        self.assertIn("PASS run 3", self.output.getvalue())

    def test_native_identity_and_order(self):
        run = [{"event": "begin", "app": "native-candidates", "experimental": True, "game_runtime": False}]
        for name in ("native_vm16", "native_image16", "migrating_fibers"):
            run.extend([{"event": "suite_begin", "name": name},
                        {"event": "suite_end", "name": name, "result": 0}])
        run.append({"event": "summary", "suites": 3, "expected_suites": 3,
                    "failures": 0, "journal_error": False})
        self.write(run * 2)
        diagnostic.check_journal(self.path, native=True)
        with self.assertRaises(ValueError):
            diagnostic.check_journal(self.path)
        self.write(run + records())
        with self.assertRaises(ValueError):
            diagnostic.check_journal(self.path, native=True)

    def test_failure_records(self):
        for index, field, value in [(0, "schema", 4.0), (0, "game_runtime", 0),
                                    (2, "result", False), (2, "result", 42),
                                    (-1, "negative_control", True), (-1, "failures", 1)]:
            data = records()
            data[index][field] = value
            self.write(records() + data)
            with self.subTest(field=field), self.assertRaises(ValueError):
                diagnostic.check_journal(self.path)
        self.assertIn("time failed with result 42", self.output.getvalue())

    def test_bad_input(self):
        self.write(records() * 2)
        valid = self.path.read_bytes()
        for raw in (b"", valid[:-1], valid + b'{"a":1,"a":2}\n', valid + b'\xff\n',
                    valid + b" " * 512 + b"\n", b"x" * (1024 * 1024 + 1)):
            self.path.write_bytes(raw)
            with self.assertRaises(ValueError):
                diagnostic.check_journal(self.path)

    def test_offset_bound_to_original_bytes_and_extended_suite_order(self):
        for native in (False, True):
            old = list(diagnostic.expected_records(native))
            self.write(old)
            boundary = self.path.stat().st_size
            new = list(diagnostic.expected_records(native, offset=boundary))
            self.write(old + new)
            diagnostic.check_journal(self.path, native=native)
            self.write(old + new + new)
            with self.assertRaises(ValueError):
                diagnostic.check_journal(self.path, native=native)
            for wrong in (0, boundary + 1, float(boundary)):
                new[0]["start_bytes"] = wrong
                self.write(old + new)
                with self.assertRaises(ValueError):
                    diagnostic.check_journal(self.path, native=native)
            if native:
                self.write(old + new[:1] + old[1:])
                with self.assertRaises(ValueError):
                    diagnostic.check_journal(self.path, native=True)

    def test_native_schema_six_requires_services_and_preserves_history(self):
        first = list(diagnostic.expected_records(True, offset=0))
        self.write(first)
        offset = self.path.stat().st_size
        current = list(diagnostic.expected_records(True, offset=offset, schema=6))
        self.write(first + current)
        diagnostic.check_journal(self.path, native=True)
        self.assertEqual(current[-1]["suites"], 10)
        self.write(first + current[:-3] + current[-1:])
        with self.assertRaises(ValueError):
            diagnostic.check_journal(self.path, native=True)
