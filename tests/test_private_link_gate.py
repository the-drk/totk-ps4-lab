import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location(
    "private_link_gate", Path(__file__).parents[1] / "tools/private_link_gate.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class PrivateGateTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "private-inputs"
        (self.root / "layout").mkdir(parents=True)
        (self.root / "layout" / "layout.h").write_bytes(b"layout fixture\n")
        (self.root / "modules.bin").write_bytes(b"\x00\x01synthetic module set")

    def test_capture_and_verify(self):
        manifest = MODULE.capture_manifest(self.root)
        self.assertEqual(manifest["version"], "v143")
        self.assertEqual([item["path"] for item in manifest["inputs"]],
                         ["layout/layout.h", "modules.bin"])
        summary = MODULE.verify_manifest(manifest, self.root)
        self.assertEqual(summary["files"], 2)
        self.assertEqual(summary["bytes"], 15 + 22)
        self.assertEqual(summary["digest"], MODULE.manifest_digest(manifest["inputs"]))

    def test_changed_missing_and_extra_inputs(self):
        manifest = MODULE.capture_manifest(self.root)
        (self.root / "layout" / "layout.h").write_bytes(b"tampered\n")
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest, self.root)
        (self.root / "layout" / "layout.h").write_bytes(b"layout fixture\n")
        (self.root / "modules.bin").unlink()
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest, self.root)
        (self.root / "modules.bin").write_bytes(b"\x00\x01synthetic module set")
        manifest_ok = MODULE.capture_manifest(self.root)
        (self.root / "extra.bin").write_bytes(b"extra")
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest_ok, self.root)
        relaxed = {**manifest_ok, "strict": False}
        self.assertEqual(MODULE.verify_manifest(relaxed, self.root)["files"], 2)

    def test_manifest_validation(self):
        manifest = MODULE.capture_manifest(self.root)
        cases = [
            lambda m: m.update({"schema": 2}),
            lambda m: m.update({"version": "v121"}),
            lambda m: m.update({"strict": "yes"}),
            lambda m: m.update({"inputs": []}),
            lambda m: m["inputs"][0].update({"path": "../escape"}),
            lambda m: m["inputs"][0].update({"path": "/abs"}),
            lambda m: m["inputs"][0].update({"path": "layout/./layout.h"}),
            lambda m: m["inputs"][0].update({"bytes": True}),
            lambda m: m["inputs"][0].update({"sha256": "xyz"}),
            lambda m: m["inputs"][0].update({"bytes": -1}),
            lambda m: m["inputs"].append(dict(m["inputs"][0])),
        ]
        for mutate in cases:
            candidate = json.loads(json.dumps(manifest))
            mutate(candidate)
            with self.subTest(candidate=candidate), self.assertRaises(ValueError):
                MODULE.verify_manifest(candidate, self.root)

    def test_symlink_rejected(self):
        link = self.root / "escape.bin"
        link.symlink_to(Path(self.temp.name))
        with self.assertRaises(ValueError):
            MODULE.capture_manifest(self.root)
        manifest = {
            "schema": 1, "version": "v143", "strict": False,
            "inputs": [{"path": "escape.bin", "bytes": 0, "sha256": "0" * 64}],
        }
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest, self.root)

    def test_root_symlink_rejected(self):
        alias = self.root.parent / "alias"
        alias.symlink_to(self.root, target_is_directory=True)
        manifest = MODULE.capture_manifest(self.root)
        with self.assertRaises(ValueError):
            MODULE.capture_manifest(alias)
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest, alias)

    def test_version_is_required(self):
        with self.assertRaises(ValueError):
            MODULE.capture_manifest(self.root, version="v121")
        manifest = MODULE.capture_manifest(self.root)
        with self.assertRaises(ValueError):
            MODULE.verify_manifest(manifest, self.root, expect_version="v121")


if __name__ == "__main__":
    unittest.main()
