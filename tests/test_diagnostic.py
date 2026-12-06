import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("diagnostic", Path(__file__).parents[1] / "tools/check_diagnostic.py")
diagnostic = importlib.util.module_from_spec(spec)
spec.loader.exec_module(diagnostic)


def records():
    result = [{"schema": 2, "event": "begin", "app": "totk-ps4-lab", "game_runtime": False}]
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
