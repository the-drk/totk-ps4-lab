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

    def test_phase_trace(self):
        log = LOG.replace("color_readback=yes", "color_readback=yes phase_trace=1")
        log = log.replace("108000", "3").replace("107999", "2")
        log = log.replace("long_gaps=0", "long_gaps=1 worst_interval_ms=49220.61")
        log = log.replace("max_ms=18.0", "max_ms=49220.61 long_gaps_25ms=1")
        rows = (
            "present_gap frame=3 end_ns=1327800000000 interval_ns=49220610000 "
            "fence_ns=100000 retire_ns=10000 acquire_ns=49220410000 record_ns=10000 "
            "submit_ns=10000 present_ns=60000 other_ns=10000\n"
            "present_gap frame=2 end_ns=200000000 interval_ns=25000000 "
            "fence_ns=0 retire_ns=0 acquire_ns=0 record_ns=0 "
            "submit_ns=0 present_ns=25000000 other_ns=0\n"
        )
        log = log.replace("present_correlation", rows + "present_correlation")
        result = inspect(log, mode="kit-videoout", minimum_seconds=1800)
        self.assertEqual(result["largest_phase"], "acquire")
        self.assertEqual(result["largest_phase_ms"], 49220.41)
        self.assertEqual(result["worst_frame"], 3)
        for old, new in ((rows, ""), ("frame=2", "frame=3"), ("other_ns=0", "other_ns=1"),
                         ("end_ns=200000000", "end_ns=1"), ("phase_trace=1", "phase_trace=2"),
                         ("49220.61", "49220.63"), ("long_gaps_25ms=1", "long_gaps_25ms=0"),
                         ("gaps=2", "gaps=3"), (rows, "\n".join(reversed(rows.splitlines())) + "\n")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                inspect(log.replace(old, new), mode="kit-videoout", minimum_seconds=1800)
