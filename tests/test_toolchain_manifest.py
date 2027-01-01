import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("manifest", Path(__file__).parents[1] / "tools/toolchain_manifest.py")
manifest = importlib.util.module_from_spec(spec)
spec.loader.exec_module(manifest)


class ToolchainManifestTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.roots = {name: self.root / name for name in manifest.TREES}
        for name, root in self.roots.items():
            for relative in manifest.FILES[name]:
                path = root / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"synthetic toolchain fixture")
            for relative in manifest.TREES[name]:
                path = root / relative
                path.mkdir(parents=True, exist_ok=True)
                (path / "fixture.h").write_text("fixture")
        self.state = patch.object(manifest, "git_identity", return_value={"head": "fixture", "status": "", "diff_sha256": "test"})
        self.state.start()
        self.addCleanup(self.state.stop)

    def test_verify_and_content_drift(self):
        baseline = manifest.capture(self.roots, {})
        manifest.verify(baseline, self.roots, {})
        (self.roots["sdk"] / "link.x").write_text("changed")
        with self.assertRaisesRegex(ValueError, "Toolchain drift"):
            manifest.verify(baseline, self.roots, {})

    def test_addition_and_missing_input(self):
        baseline = manifest.capture(self.roots, {})
        (self.roots["sdk"] / "include/new.h").write_text("new")
        with self.assertRaisesRegex(ValueError, "Toolchain drift"):
            manifest.verify(baseline, self.roots, {})
        (self.roots["sdk"] / "link.x").unlink()
        with self.assertRaisesRegex(ValueError, "Missing toolchain file"):
            manifest.capture(self.roots, {})

    def test_unrelated_paths_not_scanned(self):
        baseline = manifest.capture(self.roots, {})
        private = self.roots["sysroot"] / "unrelated"
        private.mkdir()
        (private / "do-not-read").write_text("excluded")
        self.assertEqual(baseline, manifest.capture(self.roots, {}))

    def test_host_tool_and_kit_drift(self):
        tool = self.root / "compiler"
        tool.write_text("fixture")
        tools = {"compiler": str(tool)}
        baseline = manifest.capture(self.roots, tools)
        tool.write_text("modified")
        with self.assertRaisesRegex(ValueError, "Toolchain drift"):
            manifest.verify(baseline, self.roots, tools)
        with patch.object(manifest, "git_identity", return_value={"head": "other"}):
            with self.assertRaisesRegex(ValueError, "Toolchain drift"):
                manifest.verify(baseline, self.roots, tools)

    @unittest.skipUnless(shutil.which("ar"), "ar is required for thin archive fixtures")
    def test_thin_archive_detects_member_drift(self):
        archive = self.root / "lib" / "fixture.a"
        archive.parent.mkdir()
        member = self.root / "fixture.o"
        member.write_bytes(b"first object")
        subprocess.run(["ar", "rcT", "lib/fixture.a", "fixture.o"], cwd=self.root, check=True)
        original_archive = archive.read_bytes()
        baseline = manifest.capture(self.roots, {}, [archive])
        manifest.verify(baseline, self.roots, {}, [archive])
        member.write_bytes(b"changed object")
        self.assertEqual(original_archive, archive.read_bytes())
        with self.assertRaisesRegex(ValueError, "Toolchain drift: 1 file"):
            manifest.verify(baseline, self.roots, {}, [archive])
        member.unlink()
        with self.assertRaisesRegex(ValueError, "Cannot list thin archive members|Missing toolchain file"):
            manifest.verify(baseline, self.roots, {}, [archive])

    def test_graphics_selection(self):
        gpu = self.roots["kit"] / "gpu"
        gpu.mkdir()
        include = self.root / "include"
        (include / "vulkan").mkdir(parents=True)
        files = [gpu / "ps4_vk_wsi.cpp", gpu / "ps4_vk_wsi.h", include / "vulkan/vulkan.h",
                 self.root / "glslangValidator", self.root / "libvulkan_radeon.a",
                 self.root / "libz.a", self.root / "libaco.a"]
        for path in files:
            path.write_bytes(b"fixture")
        selection = self.root / "graphics-inputs.txt"
        lines = [files[3], include, "[vulkan_draw_probe]", *files[4:],
                 "[vulkan_present_probe]", *files[4:6]]
        selection.write_text("\n".join(map(str, lines)))
        baseline = manifest.capture(self.roots, {}, graphics=selection)
        manifest.verify(baseline, self.roots, {}, graphics=selection)
        for path in files:
            with self.subTest(path=path):
                path.write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, "Toolchain drift"):
                    manifest.verify(baseline, self.roots, {}, graphics=selection)
                path.write_bytes(b"fixture")
        selection.write_text("\n".join(map(str, lines[:-1])))
        with self.assertRaisesRegex(ValueError, "Missing RADV or zlib"):
            manifest.capture(self.roots, {}, graphics=selection)

    def test_runtime_dependency_selection(self):
        deps = {"vma": ["vk_mem_alloc.h"], "opus": ["opus.h", "libopus.a"],
                "vpx": ["vpx_decoder.h", "libvpx.a"], "zstd": ["zstd.h", "libzstd.a"]}
        selection = self.root / "runtime.json"
        for key, names in deps.items():
            for name in names:
                (self.root / name).write_bytes(b"fixture")
            deps[key] = [str(self.root / name) for name in names]
        selection.write_text(json.dumps(deps))
        baseline = manifest.capture(self.roots, {}, runtime=selection)
        manifest.verify(baseline, self.roots, {}, runtime=selection)
        (self.root / "libopus.a").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Toolchain drift"):
            manifest.verify(baseline, self.roots, {}, runtime=selection)
        deps["vpx"].pop()
        selection.write_text(json.dumps(deps))
        with self.assertRaisesRegex(ValueError, "Incomplete vpx"):
            manifest.capture(self.roots, {}, runtime=selection)
