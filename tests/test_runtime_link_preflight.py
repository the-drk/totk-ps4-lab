import json
from pathlib import Path
import platform
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest

from tools.private_link_gate import capture_manifest
from tools.runtime_link_preflight import check


@unittest.skipUnless(platform.system() == "Linux" and platform.machine() == "x86_64"
                     and all(shutil.which(tool) for tool in ("cc", "ar", "ld", "nm")),
                     "requires native x86-64 C tools")
class RuntimeLinkTests(unittest.TestCase):
    def test_selected_archive_closure(self):
        with TemporaryDirectory() as directory:
            location = Path(directory)
            root = location / "inputs"
            root.mkdir()

            def compile_object(name, source):
                subprocess.run(["cc", "-ffreestanding", "-fno-pic", "-x", "c", "-c",
                                "-o", str(root / name), "-"], input=source, text=True, check=True)

            compile_object("entry.o", """
                extern int plat_service(void), system_call(void);
                extern int optional(void) __attribute__((weak));
                int runtime_entry(void) {
                    return plat_service() + system_call() + (optional ? optional() : 0);
                }
            """)
            compile_object("service.o", "int plat_service(void) { return 7; }")
            subprocess.run(["ar", "crs", root / "support.a", root / "service.o"], check=True)
            subprocess.run(["ar", "crsT", root / "thin.a", root / "service.o"], check=True)
            inventory = capture_manifest(root)
            plan = {"schema": 1, "inputs": ["entry.o", "support.a"],
                    "required_definitions": ["runtime_entry", "plat_service"],
                    "allowed_strong": ["system_call"], "allowed_weak": ["optional"]}
            linker, nm = shutil.which("ld"), shutil.which("nm")
            self.assertEqual(check(root, inventory, plan, location / "pass", linker, nm), (2, 1, 1))

            for name, changes, expected in (
                ("missing", {"inputs": ["entry.o"]}, "Symbol closure"),
                ("duplicate", {"inputs": ["entry.o", "support.a", "service.o"]}, "Linker"),
                ("weak", {"required_definitions": ["optional"]}, "Symbol closure"),
                ("unexpected", {"allowed_weak": []}, "Symbol closure"),
                ("internal", {"allowed_strong": ["plat_service"]}, "resolve internal"),
                ("thin", {"inputs": ["entry.o", "thin.a"]}, "Thin archives"),
            ):
                with self.subTest(name=name), self.assertRaisesRegex(ValueError, expected):
                    check(root, inventory, plan | changes, location / name, linker, nm)

            report = json.loads((location / "missing" / "link-report.json").read_text())
            self.assertFalse(report["passed"])
            self.assertEqual(report["differences"]["strong"]["unexpected"], ["plat_service"])
            self.assertEqual(report["missing_strong_definitions"], ["plat_service"])
            (root / "service.o").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "input changed"):
                check(root, inventory, plan, location / "changed", linker, nm)
