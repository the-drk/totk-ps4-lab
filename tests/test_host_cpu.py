import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("host_cpu", Path(__file__).parents[1] / "tools/check_host_cpu.py")
cpu = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cpu)


def processor(number=0, flags=None):
    return f"processor : {number}\nmodel name : Synthetic CPU\nflags : {' '.join(sorted(cpu.REQUIRED if flags is None else flags))}\n"


class HostCpuTests(unittest.TestCase):
    def test_capable(self):
        self.assertTrue(cpu.inspect(processor(), "x86_64")["supported"])

    def test_missing_avx(self):
        result = cpu.inspect(processor(flags=cpu.REQUIRED - {"avx"}), "x86_64")
        self.assertFalse(result["supported"])
        self.assertEqual(result["missing"], ["avx"])

    def test_every_processor_must_qualify(self):
        result = cpu.inspect(processor() + "\n" + processor(1, cpu.REQUIRED - {"f16c"}), "x86_64")
        self.assertFalse(result["supported"])
        self.assertEqual(result["processors"], 2)

    def test_unknown_or_wrong_architecture(self):
        for text, machine in (("", "x86_64"), (processor(), "aarch64"), ("processor: 0", "amd64")):
            self.assertFalse(cpu.inspect(text, machine)["supported"])
