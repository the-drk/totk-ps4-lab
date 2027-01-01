#!/usr/bin/env python3
"""Check whether the SMO PS4 project's hle_scan.py can hook code lifted by the pinned pc-recomp.

Uses a made-up AArch64 module (a byte-copy function and its caller): no game data.
Needs clang, llvm-objcopy, numpy, lz4, a fetched refs/pc-recomp and a separate checkout of
https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4 (MIT, (c) 2026 ShiroKlein), which is only read.

usage: hle_compat_probe.py --smo CHECKOUT [--pc-recomp DIR]
"""
import argparse
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ASM = """
    .text
    b start
    .word 0x1000            // MOD0 offset
    .org 0x100
start:
    stp x29, x30, [sp, #-16]!
    bl lab_copy
    ldp x29, x30, [sp], #16
    ret
    .org 0x140
lab_copy:
    mov x3, #0
    cbz x2, 2f
1:  ldrb w4, [x1, x3]
    strb w4, [x0, x3]
    add x3, x3, #1
    cmp x3, x2
    b.ne 1b
2:  ret
"""

MAIN = r"""
#include <stdio.h>
#include <string.h>
#include "cpu.h"
void f_7000000100(Cpu *c);
volatile int g_fnprof;
volatile uint8_t ff_hle_site_on[64];
static int native_calls;
void ff_hle_memmove(Cpu *c) {
    native_calls++;
    memmove((void *)(uintptr_t)c->x[0], (const void *)(uintptr_t)c->x[1], c->x[2]);
}
static int run(int on) {
    static char stack[65536] __attribute__((aligned(16)));
    char src[] = "lifted or native", dst[sizeof src] = {0};
    Cpu c;
    memset(&c, 0, sizeof c);
    c.x[0] = (uintptr_t)dst, c.x[1] = (uintptr_t)src, c.x[2] = sizeof src;
    c.sp = (uintptr_t)stack + sizeof stack;
    native_calls = 0;
    memset((void *)ff_hle_site_on, on, sizeof ff_hle_site_on);
    f_7000000100(&c);
    return memcmp(src, dst, sizeof src) == 0 && native_calls == on;
}
int main(void) {
    int lifted = run(0), native = run(1);
    printf("lifted_path=%d native_path=%d\n", lifted, native);
    return !(lifted && native);
}
"""

SHIM = """#define RT_VLOCALS 1
#include "cpu.h"
#include <stdint.h>
void ff_hle_memmove(Cpu *c);
extern volatile uint8_t ff_hle_site_on[];
#include FF_HLE_UNIT_H
#define FF_HLE_N(i, kind) \\
    do { if (ff_hle_site_on[i]) { ff_hle_##kind(c); return; } } while (0)
#define FF_HLE_AT(a) FF_HLE_AT_##a
#undef FN_ENTER
#define FN_ENTER(a) FF_HLE_AT(a)
"""


def run(*cmd, **kw):
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def build_nso(work):
    """An uncompressed NSO holding ASM and a dynamic table that exports lab_copy. Returns (bytes, image)."""
    (work / 'm.s').write_text(ASM)
    run('clang', '--target=aarch64-none-elf', '-c', work / 'm.s', '-o', work / 'm.o')
    run('llvm-objcopy', '-O', 'binary', '--only-section=.text', work / 'm.o', work / 'text.bin')
    text = (work / 'text.bin').read_bytes()
    ro, data = bytearray(0x200), bytearray(0x100)
    strtab = b'\0lab_copy\0lab_caller\0'
    ro[0x40:0x40 + len(strtab)] = strtab
    struct.pack_into('<IBBHQQ', ro, 0x80 + 24, 1, 0x12, 0, 1, 0x140, len(text) - 0x140)
    struct.pack_into('<IBBHQQ', ro, 0x80 + 48, 10, 0x12, 0, 1, 0x100, 0x10)
    struct.pack_into('<IIIIII', ro, 0x100, 1, 3, 2, 0, 0, 1)            # DT_HASH: 1 bucket, 3 symbols
    struct.pack_into('<4s6i', ro, 0, b'MOD0', 0x1000, 0x1100, 0x1100, 0x180, 0x180, 0x1100)
    for k, (tag, val) in enumerate([(4, 0x1100), (5, 0x1040), (6, 0x1080), (0, 0)]):
        struct.pack_into('<QQ', data, 16 * k, tag, val)
    head = bytearray(0x100)
    head[:4] = b'NSO0'
    off = 0x100
    for i, (mem, seg) in enumerate([(0, text), (0x1000, ro), (0x2000, data)]):
        struct.pack_into('<III', head, 0x10 + 16 * i, off, mem, len(seg))
        struct.pack_into('<I', head, 0x60 + 4 * i, len(seg))
        off += len(seg)
    image = bytearray(0x3000)
    image[:len(text)], image[0x1000:0x1200], image[0x2000:0x2100] = text, ro, data
    return bytes(head) + text + bytes(ro) + bytes(data), bytes(image)


def main():
    root = Path(__file__).resolve().parents[1]
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--smo', type=Path, required=True)
    ap.add_argument('--pc-recomp', type=Path, default=root / 'refs' / 'pc-recomp')
    args = ap.parse_args()
    recomp = args.pc_recomp.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work / 'exefs').mkdir()
        (work / 'images').mkdir()
        nso, image = build_nso(work)
        (work / 'exefs' / 'main').write_bytes(nso)
        (work / 'images' / 'main').write_bytes(image)          # no relocations, so nothing to apply
        lift, hle = work / 'lifted', work / 'hle'
        run(sys.executable, '-B', recomp / 'recomp' / 'gen.py', '--exefs', work / 'exefs', '--out', lift,
            '--modules', 'main', '--jobs', '1', '--fn-enter-all')
        db = work / 'db.json'                                   # learned into a copy, never the checkout
        shutil.copy(args.smo / 'tools' / 'hle' / 'hle_db.json', db)
        run(sys.executable, '-B', args.smo.resolve() / 'tools' / 'hle' / 'hle_scan.py', '--lift', lift,
            '--images', work / 'images', '--db', db, '--out', hle, '--learn', 'lab_copy=memmove')
        sites = json.loads((hle / 'sites.json').read_text())['sites']
        if [(s['addr'], s.get('kind')) for s in sites] != [('0x7000000140', 'memmove')]:
            raise SystemExit(f'unexpected sites: {sites}')
        (work / 'shim.h').write_text(SHIM)
        (work / 'main.c').write_text(MAIN)
        objs = []
        for chunk in sorted((lift / 'main').glob('main_[0-9]*.c')):
            obj = work / (chunk.stem + '.o')
            run('clang', '-O2', '-msse4.1', '-I', recomp / 'runtime', '-include', work / 'shim.h',
                f'-DFF_HLE_UNIT_H="{hle / (chunk.stem + ".h")}"', '-c', chunk, '-o', obj)
            objs.append(obj)
        run('clang', '-O2', '-I', recomp / 'runtime', work / 'main.c', *objs,
            lift / 'main' / 'main_table.c', '-o', work / 'probe')
        run(work / 'probe')
    print('hle_compat_probe: PASS')


if __name__ == '__main__':
    main()
