from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from tools.host_codec_inputs import selection


class HostCodecInputsTests(unittest.TestCase):
    def test_resolved_inputs(self):
        with TemporaryDirectory() as work:
            root = Path(work)
            config = deps = libs = ""
            for name, leaves in (("vpx", ["vpx_encoder.h", "vpx_decoder.h"]), ("opus", ["opus.h"])):
                (root / name).mkdir()
                for leaf in leaves:
                    header = root / name / leaf
                    header.touch()
                    deps += f"    {header}\n"
                library = root / f"lib{name}.so.1"
                library.touch()
                link = root / f"lib{name}.so"
                link.symlink_to(library)
                config += f"LAB_{name.upper()}_INCLUDE_DIR:PATH={root}\n"
                config += f"LAB_{name.upper()}_LIBRARY:FILEPATH={link}\n"
                libs += f"  lib{name}.so.1 => {library} (0x123)\n"
            (root / "CMakeCache.txt").write_text(config)
            self.assertEqual(len(selection(root, deps, {"one": libs})), 5)
            for altered in ("", libs * 2, libs.replace("/libopus.so.1", "/libvpx.so.1")):
                with self.assertRaises(ValueError):
                    selection(root, deps, {"one": libs, "two": altered})
            with self.assertRaises(ValueError):
                selection(root, deps.splitlines()[0], {"one": libs})
