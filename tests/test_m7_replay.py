import unittest
from tools.check_m7_replay import DRAWS, PS4_REQUIRED, REQUIRED, verify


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

    def test_ps4_profile_requires_console_markers(self):
        hosted_only = set(REQUIRED) - set(PS4_REQUIRED)
        lines = [line for line in self.lines if line not in hosted_only]
        self.assertTrue(verify("\n".join(lines), ps4=True))
        with self.assertRaises(ValueError):
            verify("\n".join(lines))
        with self.assertRaisesRegex(ValueError, "PASS offscreen"):
            verify("\n".join(line for line in lines if "PASS offscreen" not in line), ps4=True)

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

    def test_import_rejection_requires_opt_in(self):
        lines = [line for line in self.lines if "import" not in line]
        lines.append("SKIP host-memory import: allocation rejected vk_result=-13 "
                     "alignment=16384 size=16384 memory_type=0 fallback=staged")
        log = "\n".join(lines)
        with self.assertRaisesRegex(ValueError, "allocation rejected"):
            verify(log)
        self.assertFalse(verify(log, allow_import_rejection=True))
        with self.assertRaises(ValueError):
            verify(log.replace("=-13", "=-4"), allow_import_rejection=True)

    def test_diagnostics_and_duplicates(self):
        for extra in (self.lines[-1], "SYNC-HAZARD", "SKIP layered transfers", "Validation Error"):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                verify("\n".join(self.lines + [extra]))
