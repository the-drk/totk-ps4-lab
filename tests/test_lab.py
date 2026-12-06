import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("lab", Path(__file__).parents[1] / "tools/lab.py")
lab = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lab)


class WorkspaceTests(unittest.TestCase):
    def test_lock_is_pinned(self):
        self.assertGreaterEqual(len(lab.lock_sources()), 4)

    def test_private_and_derived_paths_rejected(self):
        for path in ("private/save.txt", "generated/game.c", "refs/pc-recomp/main.c",
                     "dump.XCI", "prod.keys", "out/game.pkg", "a/game.spv", "config.local.json",
                     "private\\game.txt"):
            with self.subTest(path=path):
                self.assertTrue(lab.blocked_path(path))

    def test_original_source_allowed(self):
        for path in ("src/probe.cpp", "sources.lock.json", "docs/ASSESSMENT.md", "LICENSE"):
            self.assertFalse(lab.blocked_path(path))


if __name__ == "__main__":
    unittest.main()
