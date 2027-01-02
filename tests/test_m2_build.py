import unittest
from tools.check_m2_build import compare, imports, screen_instructions, verify_providers, verify_media_imports


class M2BuildTests(unittest.TestCase):
    def test_device_imports(self):
        names = ("scePadInit scePadOpen scePadReadState scePadClose sceAudioOutInit sceAudioOutOpen "
                 "sceAudioOutOutput sceAudioOutClose sceUserServiceInitialize sceUserServiceGetInitialUser").split()
        verify_media_imports([(name, "GLOBAL") for name in names])
        for missing in names:
            with self.assertRaises(ValueError):
                verify_media_imports([(name, "WEAK" if name == missing else "GLOBAL") for name in names])

    def test_archive_selection(self):
        symbol = "00000 T plat_exe_base\n"
        self.assertEqual(verify_providers(symbol, ["plat_exe_base"]), ["plat_exe_base"])
        for bad in ("", symbol * 2, symbol + "00000 W plat_exe_base"):
            with self.assertRaises(ValueError):
                verify_providers(bad, ["plat_exe_base"])

    def test_jaguar_screen(self):
        self.assertEqual(screen_instructions("  0: vmovdqa %ymm0,%ymm1\n 1: vpaddd %xmm1,%xmm2,%xmm0"), 2)
        for bad in ("vfmadd132ps %xmm2,%xmm0,%xmm1", "vpaddd %ymm2,%ymm1,%ymm0",
                    "vpgatherdd %xmm1,(%rax),%xmm0", "vaddps %zmm1,%zmm2,%zmm3"):
            with self.assertRaises(ValueError):
                screen_instructions("  a0: " + bad)
        with self.assertRaises(ValueError):
            screen_instructions("")

    def test_imports_compare_names_bindings_and_multiplicity(self):
        def report(entries):
            return {"schema": 1, "asset_free": True, "targets": [
                {"target": "probe", "executable_dynamic_undefined_symbols": entries}]}

        entry = {"name": "open", "binding": "GLOBAL"}
        old = imports(report([entry]))
        compare(old, old)
        for changed in ([dict(entry, name="close")], [dict(entry, binding="WEAK")], [entry, entry]):
            with self.assertRaises(ValueError):
                compare(imports(report(changed)), old)
        for missing in (None, []):
            with self.assertRaises(ValueError):
                imports(report(missing))
