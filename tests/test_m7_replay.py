import unittest
from tools.check_m7_replay import DRAWS, REQUIRED, verify


class ReplayTests(unittest.TestCase):
    def setUp(self):
        self.lines = [*REQUIRED, "host_import_min_alignment=4096 host_memory_import=PASS"]
        for mode in ("import", "alias"):
            for block in (8, 16):
                self.lines.append(f"PASS layered Vulkan {mode} block_bytes={block} layers=3 checked=2304")
        self.lines.extend(f"draws={c} sample={s} uniform_rewrites={u} record_ns=1" for c, s, u in DRAWS)

    def test_required(self):
        self.assertTrue(verify("\n".join(self.lines)))
        for i in range(len(self.lines)):
            with self.subTest(i=i), self.assertRaises(ValueError):
                verify("\n".join(self.lines[:i] + self.lines[i + 1:]))

    def test_missing_block_pass(self):
        # Older logs can contain all transfer checks without any GPU draw to blocks.
        for marker in ("PASS GPU block pass", "PASS GPU block NVN"):
            lines = [line for line in self.lines if not line.startswith(marker)]
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, marker):
                verify("\n".join(lines))

    def test_unsupported_import(self):
        lines = [line for line in self.lines if "import" not in line]
        lines.append("SKIP host-memory import: VK_EXT_external_memory_host unavailable")
        self.assertFalse(verify("\n".join(lines)))

    def test_diagnostics_and_duplicates(self):
        for extra in (self.lines[-1], "SYNC-HAZARD", "SKIP layered transfers", "Validation Error"):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                verify("\n".join(self.lines + [extra]))
