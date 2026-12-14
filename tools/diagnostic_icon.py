#!/usr/bin/env python3
"""Render original geometric lab icon without third-party art/fonts/dependencies."""
import argparse
from pathlib import Path
import struct
import zlib


def icon_png():
    size = 512
    pixels = bytearray(bytes((8, 20, 36, 255)) * size * size)

    def rect(x, y, w, h, color):
        for row in range(y, y + h):
            pixels[(row * size + x) * 4:(row * size + x + w) * 4] = bytes(color) * w

    for x, y in ((100, 88), (144, 132), (188, 176)):
        for a, b, w, h in ((x, y, 188, 12), (x, y, 12, 228),
                           (x + 176, y, 12, 228), (x, y + 216, 188, 12)):
            rect(a, b, w, h, (68, 221, 238, 255))
    for i in range(48):
        rect(240 + i, 302 + i, 12, 12, (238, 238, 238, 255))
    for i in range(100):
        rect(288 + i, 350 - i, 12, 12, (238, 238, 238, 255))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    rows = b''.join(b'\0' + pixels[y * size * 4:(y + 1) * size * 4] for y in range(size))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    with args.output.open('xb') as stream:
        stream.write(icon_png())
