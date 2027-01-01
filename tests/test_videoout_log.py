import unittest
from tools.check_videoout import inspect


LOG = """present_config mode=kit-videoout device=AMD Liverpool (PS4) duration_s=1800.0 color_readback=yes
present_second=10.0 frames=600 heap_mib=110
present_second=20.0 frames=600 heap_mib=112
present_correlation frames=108000 gaps=107999 long_gaps=0
present_summary frames=108000 seconds=1800.008 fps=60.0 p99_ms=17.0 max_ms=18.0 color_checks=6 color_mismatches=0 heap_start_mib=99 heap_end_mib=111 flips=108000
PASS swapchain presentation and timing
"""


class VideoOutLogTests(unittest.TestCase):
    def test_completed_soak_reports_heap_and_timing(self):
        result = inspect(LOG, mode="kit-videoout", minimum_seconds=1800)
        self.assertEqual(result["heap_peak_mib"], 112)
        self.assertEqual(result["frames"], 108000)

    def test_incomplete_or_failed_run(self):
        for old, new in (("1800.008", "1799.99"), ("color_mismatches=0", "color_mismatches=1"),
                         ("mode=kit-videoout", "mode=hosted-headless"), ("flips=108000", "flips=0"),
                         ("present_second=20", "present_second=10"),
                         ("PASS swapchain presentation and timing", "")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                inspect(LOG.replace(old, new), mode="kit-videoout", minimum_seconds=1800)
