import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location(
    "dependency_provenance", Path(__file__).parents[1] / "tools/dependency_provenance.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

COMMIT = "a" * 40


class ProvenanceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "root"
        self.root.mkdir()
        source = self.root / "src" / "adapter.c"
        source.parent.mkdir(parents=True)
        source.write_bytes(b"int adapter;\n")
        self.source = {"path": "src/adapter.c", "bytes": 13,
                       "sha256": hashlib.sha256(b"int adapter;\n").hexdigest()}
        self.lock = Path(self.temp.name) / "sources.lock.json"
        self.lock.write_text(json.dumps({"schema": 1, "sources": {
            "pc-recomp": {"commit": COMMIT, "url": "https://github.com/the-drk/x"}}}))
        self.record = {
            "schema": 1,
            "version": "v143",
            "source_lock": {"pc-recomp": COMMIT},
            "adapter_sources": [self.source],
            "coverage": {
                "external_declarations": ["plat_a", "plat_b"],
                "adapter_definitions": ["plat_a", "plat_b"],
                "duplicate_adapter_definitions": [],
                "unexpected_adapter_definitions": [],
            },
            "baseline": ["plat_a", "plat_b"],
            "selected_units": [{
                "name": "kernel.c",
                "adapter_satisfied": ["plat_a"],
                "missing_platform": [],
                "other_unresolved": ["malloc"],
            }],
            "desktop_excluded": ["plat_clipboard_set"],
        }

    def test_capture_and_verify(self):
        summary = MODULE.verify_record(self.record, self.root, self.lock,
            require_digest=False)
        self.assertEqual(summary["definitions"], 2)
        self.assertEqual(summary["selected_units"], 1)
        expected = hashlib.sha256(json.dumps(self.record, sort_keys=True,
            separators=(",", ":")).encode()).hexdigest()
        self.assertEqual(summary["digest"], expected)
        record = {**self.record, "digest": expected}
        self.assertEqual(MODULE.verify_record(record, self.root, self.lock)["digest"],
            expected)

    def test_tampered_inputs_rejected(self):
        record = {**self.record, "digest": MODULE.canonical_digest(self.record)}
        cases = [
            lambda r: r["source_lock"].update({"pc-recomp": "b" * 40}),
            lambda r: r["source_lock"].update({"unknown": COMMIT}),
            lambda r: r["source_lock"].pop("pc-recomp"),
            lambda r: r["adapter_sources"][0].update({"sha256": "0" * 64}),
            lambda r: r["adapter_sources"][0].update({"bytes": 99}),
            lambda r: r["adapter_sources"][0].update({"path": "../escape.c"}),
            lambda r: r["adapter_sources"][0].update({"path": "/abs.c"}),
            lambda r: r["adapter_sources"].append(dict(r["adapter_sources"][0])),
            lambda r: r["coverage"].update({"duplicate_adapter_definitions": ["plat_a"]}),
            lambda r: r["coverage"].update({"unexpected_adapter_definitions": ["plat_x"]}),
            lambda r: r["coverage"].update({"adapter_definitions": ["plat_a"]}),
            lambda r: r["baseline"].append("plat_missing"),
            lambda r: r["selected_units"][0].update({"missing_platform": ["plat_x"]}),
            lambda r: r["selected_units"][0].update({"adapter_satisfied": ["plat_x"]}),
            lambda r: r["desktop_excluded"].append("plat_a"),
            lambda r: r["selected_units"].append(dict(r["selected_units"][0])),
            lambda r: r.update({"version": "v121"}),
            lambda r: r.update({"schema": 2}),
        ]
        for mutate in cases:
            candidate = json.loads(json.dumps(record))
            mutate(candidate)
            with self.subTest(candidate=candidate), self.assertRaises(ValueError):
                MODULE.verify_record(candidate, self.root, self.lock, require_digest=False)

    def test_digest_required_and_capture_rejects_existing_digest(self):
        record = {**self.record, "digest": MODULE.canonical_digest(self.record)}
        with self.assertRaises(ValueError):
            MODULE.verify_record(record, self.root, self.lock, require_digest=False)
        missing = dict(self.record)
        with self.assertRaises(ValueError):
            MODULE.verify_record(missing, self.root, self.lock, require_digest=True)
        changed = {**record, "digest": "0" * 64}
        with self.assertRaises(ValueError):
            MODULE.verify_record(changed, self.root, self.lock, require_digest=True)

    def test_missing_source_and_symlink_rejected(self):
        record = {**self.record, "adapter_sources": [
            {**self.source, "path": "src/missing.c"}]}
        with self.assertRaises(ValueError):
            MODULE.verify_record(record, self.root, self.lock, require_digest=False)
        link = self.root / "src" / "link.c"
        link.symlink_to(self.root / "src" / "adapter.c")
        record = {**self.record, "adapter_sources": [
            {**self.source, "path": "src/link.c"}]}
        with self.assertRaises(ValueError):
            MODULE.verify_record(record, self.root, self.lock, require_digest=False)


if __name__ == "__main__":
    unittest.main()
