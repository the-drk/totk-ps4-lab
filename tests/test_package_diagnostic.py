import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class DiagnosticPackageTests(unittest.TestCase):
    def test_package_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            script = root / "scripts/make-pkg.sh"
            script.parent.mkdir()
            script.write_text('set -eu\ntest "$4" = 00.02\ntest "$CONTENT_ID" = "IV0001-${2}_00-${5}"\n'
                              'cp "$1/eboot.bin" "$6/$CONTENT_ID.pkg"\n')
            for mode, suffix in (("basic", "00001"), ("native", "00003"), ("media", "00007")):
                name = "totk_lab_" + (mode + "_" if mode != "basic" else "") + "diagnostic_eboot"
                (root / name).mkdir()
                (root / name / "eboot.bin").write_text(mode)
                dest = root / mode
                env = dict(os.environ, PS4_KIT=tmp, TOTK_LAB_BUILD=tmp, TOTK_LAB_PACKAGE=str(dest),
                           TOTK_LAB_VERSION="00.02")
                cmd = ["bash", str(Path(__file__).parents[1] / "scripts/package-diagnostic.sh"), mode]
                subprocess.run(cmd, env=env, check=True, capture_output=True)
                artifact = dest / "out" / f"IV0001-RPLB{suffix}_00-PLATFORMLAB{suffix}.pkg"
                self.assertEqual(artifact.read_text(), mode)
                self.assertNotEqual(subprocess.run(cmd, env=env, capture_output=True).returncode, 0)
