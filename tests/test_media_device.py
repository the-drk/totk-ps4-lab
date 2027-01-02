import unittest
from tools.check_media_device import check


LOG = """probe_log schema=1 file=media-device.log
media_device schema=1 rate=48000 grain=256 silent=1
user_init rc=0
pad_init rc=0
pad_open rc=0
audio_init rc=0
audio_open rc=0
progress blocks=800 connected=800 presses=1 releases=0 retired=191744
progress blocks=1600 connected=1600 presses=1 releases=1 retired=383744
progress blocks=2400 connected=2400 presses=1 releases=1 retired=575744
progress blocks=3200 connected=3200 presses=1 releases=1 retired=767744
pad ok=1 close=0 reads=3200 connected=3200 disconnects=0 presses=1 releases=1 sticks=3 triggers=3
audio ok=1 close=0 retired=768000 elapsed_us=16000000 max_output_us=6000
PASS media_device screen=1
"""


class DeviceEvidenceTests(unittest.TestCase):
    def test_device(self):
        self.assertIn("sticks=3", check(LOG))
        self.assertIn("screen=0", check(LOG.replace("screen=1", "screen=0")))

    def test_invalid(self):
        for bad in (LOG[:-1], LOG * 2, LOG.replace("PASS", "FAIL"), LOG.replace("rc=0", "rc=-1"),
                    LOG.replace("16000000", "60000"), LOG.replace("191744", "192000"),
                    LOG.replace("768000", "767744"), LOG.replace("releases=1", "releases=0"),
                    LOG.replace("disconnects=0", "disconnects=1"), LOG.replace("1600 connected", "800 connected")):
            with self.assertRaises(ValueError):
                check(bad)
