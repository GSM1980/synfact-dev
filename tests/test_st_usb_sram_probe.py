#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""USB SRAM probe (examples/usb-sram-probe-st), compiled and run in Unicorn.

Checks, with a fake MAIN SRAM and the native fill primitive recorded:
- the module never writes SRAM;
- the first full pass only records; later passes mark the 64-byte cells
  that changed, and every cell that ever held a nonzero word;
- SETTINGS adds one row; selecting it opens the map; the map's pages draw a
  filled cell for a change, a hollow one for data, nothing for zeros;
- UP/DOWN/PAGE switch pages, YES starts over, NO closes and its release is
  swallowed; closed, the module takes no key.

It does not run the real OS, USB or the core's dispatcher.

    python tests/test_st_usb_sram_probe.py [--cc m68k-elf-gcc]
"""
import argparse, json, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'examples/usb-sram-probe-st'
sys.path.insert(0, str(ROOT))

from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE, UC_HOOK_MEM_WRITE   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC  # noqa: E402

CODE, DATA, STOP, SRAM = 0x46100000, 0x48000000, 0x46fffff0, 0x80000000
API, UI, HOST, EVENT, CTRL, MENU, CAPTURE, BMP = (DATA + o for o in (0, 0x100, 0x200, 0x400, 0x500, 0x600, 0x700, 0x800))
ADDITEM = DATA + 0x900
FILLRECT, INVALIDATE, LABEL_NATIVE = 0x400f7fb6, 0x400ffe22, 0x401bf31e
KEY_YES, KEY_NO, KEY_UP, KEY_PAGE = 12, 13, 14, 18
DOWN, UP = 1, 0x10


def build(cc):
    from elekloader.devices import syntakt
    flags = syntakt.DEVICE.toolchain['cflags']
    w = Path(tempfile.mkdtemp())
    pre = cc[:-3]
    objects = []
    for i, name in enumerate(json.loads((MOD / 'mod.json').read_text())['sources']):
        source, obj = MOD / name, w / f'm{i}.o'
        if source.suffix == '.s':
            command = [pre + 'as', '-mcpu=54415', str(source), '-o', str(obj)]
        else:
            command = [cc, *flags, '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(source), '-o', str(obj)]
        subprocess.run(command, check=True)
        objects.append(str(obj))
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'usb_sram_probe_module',
                    *objects], check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', '--set-section-flags', '.bss=alloc,load,contents',
                    str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym


def ui_host_offset(cc):
    w = Path(tempfile.mkdtemp())
    (w / 'o.c').write_text('#include <syntakt/modules.h>\n#include <syntakt/host.h>\n'
                           'const unsigned int o[2]={__builtin_offsetof(struct st_machine_ui_api,host),'
                           '__builtin_offsetof(struct st_machine_host_api,additem)};\n')
    subprocess.run([cc, '-mcpu=5475', '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(w / 'o.c'),
                    '-o', str(w / 'o.o')], check=True)
    subprocess.run([cc[:-3] + 'objcopy', '-O', 'binary', '-j', '.rodata', str(w / 'o.o'), str(w / 'o.bin')],
                   check=True)
    return struct.unpack('>2I', (w / 'o.bin').read_bytes()[:8])


class Unit:
    def __init__(self, image, sym, offsets):
        self.sym, self.u = sym, Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u = self.u
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, n in ((0x40000000, 0x300000), (0x46000000, 0x1000000), (DATA, 0x10000), (SRAM, 0x10000)):
            u.mem_map(at, n)
        u.mem_write(CODE, image)
        for at in (FILLRECT, INVALIDATE, LABEL_NATIVE, ADDITEM):
            u.mem_write(at, b'\x4e\x75')
        ui_host, additem = offsets
        u.mem_write(API, struct.pack('>II', 1, UI))
        u.mem_write(UI, struct.pack('>I', 6))
        u.mem_write(UI + ui_host, struct.pack('>I', HOST))
        u.mem_write(HOST, struct.pack('>I', 12))
        u.mem_write(HOST + additem, struct.pack('>I', ADDITEM))
        self.pixels, self.items, self.invalidated, self.sram_writes = {}, [], 0, 0
        u.hook_add(UC_HOOK_CODE, self._code)
        u.hook_add(UC_HOOK_MEM_WRITE, self._sram_write, begin=SRAM, end=SRAM + 0xffff)
        name, init, subs, count = struct.unpack('>4I', bytes(u.mem_read(sym['usb_sram_probe_module'], 16)))
        self.events = dict(struct.iter_unpack('>2I', bytes(u.mem_read(subs, 8 * count))))
        assert count == 5 and self.call(init, API) == 0

    def _sram_write(self, u, access, address, size, value, user):
        self.sram_writes += 1

    def args(self, n):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        return struct.unpack('>%di' % n, bytes(self.u.mem_read(sp + 4, 4 * n)))

    def _code(self, u, pc, size, user):
        if pc == FILLRECT:
            bmp, x0, y0, x1, y1, ink = self.args(6)
            assert bmp == BMP and 0 <= x0 <= x1 <= 127 and 0 <= y0 <= y1 <= 63, (x0, y0, x1, y1)
            for x in range(x0, x1 + 1):
                for y in range(y0, y1 + 1):
                    self.pixels[(x, y)] = ink & 1
        elif pc == ADDITEM:
            menu, row = self.args(2)
            self.items.append(struct.unpack('>4I', bytes(u.mem_read(row, 16))))
        elif pc == INVALIDATE:
            self.invalidated += 1

    def call(self, fn, *args):
        u = self.u
        sp = DATA + 0xff00
        u.mem_write(sp, struct.pack('>I', STOP) + b''.join(struct.pack('>I', a & 0xffffffff) for a in args))
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(fn, STOP, count=5_000_000)
        assert u.reg_read(UC_M68K_REG_PC) == STOP
        return u.reg_read(UC_M68K_REG_D0)

    def tick(self, n=1):
        for _ in range(n):
            self.u.mem_write(CTRL + 0x20, b'\0')
            self.call(self.events[0], CTRL)
        return self.u.mem_read(CTRL + 0x20, 1)[0]

    def key(self, key, flags):
        self.u.mem_write(EVENT, struct.pack('>5I', 0, 0, 0, key, flags))
        return self.call(self.events[2], DATA, EVENT)

    def draw(self):
        self.pixels = {}
        self.call(self.events[1], BMP, CTRL)
        return {p for p, v in self.pixels.items() if v}

    def sram(self, at, words):
        self.u.mem_write(at, b''.join(struct.pack('>I', w) for w in words))


def cell_pixels(col, top):
    return {(col * 4 + x, top - y) for x in range(3) for y in range(3)}


def verify(cc):
    image, sym = build(cc)
    m = Unit(image, sym, ui_host_offset(cc))
    m.sram(SRAM + 0x100, [5])                     # data that never changes: cell 4
    m.sram(SRAM + 0x8040, [7])                    # a USB cell (513) that will change
    m.tick(16)                                    # the first pass records only
    m.sram(SRAM + 0x8040, [8])
    m.sram(SRAM + 0xc0f0, [1])                    # was zero (cell 771): changes
    m.tick(16)
    changed, nonzero = (sym[n] for n in ('changed', 'nonzero'))
    bits = lambda at: int.from_bytes(bytes(m.u.mem_read(at, 128)), 'big')
    word = lambda b, cell: (b >> (32 * (31 - cell // 32))) >> (cell % 32) & 1
    c, n = bits(changed), bits(nonzero)
    marked = [k for k in range(1024) if word(c, k)]
    assert marked == [513, 771], marked
    assert word(n, 4) and word(n, 513) and word(n, 771) and not word(n, 5)
    assert m.sram_writes == 0, 'the probe wrote SRAM'

    # SETTINGS: one row; its select opens the map.
    m.call(m.events[4], MENU)
    assert len(m.items) == 1
    label, select, icon, change = m.items[0]
    m.u.mem_write(CAPTURE, struct.pack('>4I', 0, 0, 0, 0))
    m.call(select, CAPTURE)
    assert m.tick() == 1                          # the open map is redrawn

    # Page 1: a cell is 4 x 64 bytes; cell 4 -> group 1 (hollow), 513 -> group 128
    # (row 4, column 0: filled), 771 -> group 192 (row 6, column 0: filled).
    page1 = m.draw()
    assert cell_pixels(1, 56) - {(5, 55)} <= page1 and (5, 55) not in page1
    assert cell_pixels(0, 56 - 16) <= page1 and cell_pixels(0, 56 - 24) <= page1
    assert not (cell_pixels(2, 56) & page1)

    # Page 2: 64-byte cells; 0x8040 -> second block, row 0, column 1;
    # 0xc0f0 -> cell 771 = 512 + 259: row 8, column 3.
    assert m.key(KEY_UP, DOWN) == 1 and m.key(KEY_UP, UP) == 1
    page2 = m.draw()
    assert cell_pixels(1, 39) <= page2 and cell_pixels(3, 39 - 32) <= page2
    assert cell_pixels(4, 56) - {(17, 55)} <= page2          # cell 4: hollow
    assert m.key(KEY_PAGE, DOWN) == 1 and m.draw() == page1

    # YES starts over: nothing marked until two passes have seen a change.
    assert m.key(KEY_YES, DOWN) == 1
    assert not any(bytes(m.u.mem_read(changed, 128))) and not any(bytes(m.u.mem_read(nonzero, 128)))
    m.tick(16)
    assert not any(bytes(m.u.mem_read(changed, 128)))

    # NO closes; its release is swallowed; closed, keys pass and nothing draws.
    assert m.key(KEY_NO, DOWN) == 1 and m.key(KEY_NO, UP) == 1
    assert m.key(KEY_YES, DOWN) == 0 and m.key(KEY_YES, UP) == 0
    assert m.draw() == set()
    assert m.sram_writes == 0
    print('PASS: USB SRAM probe reads only, marks changed/nonzero 64-byte cells, '
          'SETTINGS row, two map pages, YES restart, NO close')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cc', default='m68k-elf-gcc')
    verify(p.parse_args().cc)
