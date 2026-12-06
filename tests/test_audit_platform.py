import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("audit_platform", Path(__file__).parents[1] / "tools/audit_platform.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


class AuditTests(unittest.TestCase):
    def test_known_blockers_are_classified(self):
        result = audit.inventory("syscall(SYS_futex);\nuserfaultfd();\npthread_kill(t, s);\n")
        self.assertEqual(result["linux_syscalls"][0]["line"], 1)
        self.assertEqual(result["linux_vm_tracking"][0]["line"], 2)
        self.assertEqual(result["signals_and_context"][0]["line"], 3)

    def test_portable_code_has_no_matches(self):
        self.assertTrue(all(not matches for matches in audit.inventory("nanosleep(&delay, 0);").values()))
