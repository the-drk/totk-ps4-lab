import struct
import unittest
import zlib
from tools.diagnostic_icon import icon_png


class DiagnosticIconTests(unittest.TestCase):
    def test_original_rgba_icon(self):
        data = icon_png()
        self.assertEqual(data[:8], b'\x89PNG\r\n\x1a\n')
        position, compressed = 8, b''
        while position < len(data):
            length = struct.unpack('>I', data[position:position + 4])[0]
            kind = data[position + 4:position + 8]
            payload = data[position + 8:position + 8 + length]
            crc = struct.unpack('>I', data[position + 8 + length:position + 12 + length])[0]
            self.assertEqual(crc, zlib.crc32(kind + payload))
            if kind == b'IHDR':
                self.assertEqual(struct.unpack('>IIBBBBB', payload), (512, 512, 8, 6, 0, 0, 0))
            if kind == b'IDAT':
                compressed += payload
            position += 12 + length
        self.assertEqual(len(zlib.decompress(compressed)), 512 * (1 + 512 * 4))
