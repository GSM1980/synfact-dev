"""The digital tracks' two FLTR pages, drawn by the OS's own routines in Unicorn.

The firmware's constructors build its pictures, parameter records and pages; its
page routine then draws the whole screen for a view whose controls hold the given
values. Only the view and its getters are doubles. For the picture tests of
filter-st (test_st_filters_q_emu.py).
"""
import struct, zlib
from pathlib import Path

from unicorn import UcError
from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC, UC_M68K_REG_SR
from test_st_chorus_ui_emu import Machine, SP, RET, W

CONSTRUCTORS = 0x40339510, 0x40339734             # the OS's table of static constructors
DRAW_PAGE = {10: 0x400424fe, 11: 0x40042264}
VIEW, VTABLE, PROXY, PROXY_VTABLE, BITMAP = W + 0x800, W + 0xa00, W + 0xc00, W + 0xd00, W + 0xe80
HEAP, HEAP_SIZE, STUB = 0x4a000000, 0x400000, RET + 0x100
QUIET = {0x4001ff74: 0, 0x4001fdfe: 0, 0x4000d870: 0, 0x4003a462: 0}


class Screen(Machine):
    def __init__(self, core, bank=None):
        super().__init__(core, bank)
        self.u.mem_map(HEAP, HEAP_SIZE)
        self.u.mem_map(0x4b000000, 0x100000)
        self.top, self.native = HEAP, True
        self.w(W, 3); self.w(W + 4, self.cs['core:core_machine_ui_api'])
        self.failed = []
        for at in range(*CONSTRUCTORS, 4):                  # as the boot does; a few need hardware
            try: self.run(self.word(at))
            except UcError: self.failed.append(self.word(at))
        for i, at in enumerate((VIEW, PROXY)):
            self.w(at, (VTABLE, PROXY_VTABLE)[i])
        for i in range(0, 256, 4): self.w(VTABLE + i, STUB + i)
        for i in range(0, 128, 4): self.w(PROXY_VTABLE + i, STUB + 0x200 + i)
        self.w(VTABLE + 180, 0x4003842c)                    # a cell, the OS's
        self.w(PROXY_VTABLE + 96, 0x40011e74)               # its dial, the OS's
        self.values, self.layout, self.locked = {}, 11, True

    def code(self, u, pc, n, ctx):
        if not getattr(self, 'native', False): return
        if pc in (0x4010394c, 0x40103952, 0x401036d0):
            size = self.word(u.reg_read(UC_M68K_REG_A7) + 4)
            at, self.top = self.top, self.top + (size + 15 & ~15)
            assert self.top < HEAP + HEAP_SIZE
            u.mem_write(at, bytes(size)); self.ret(at)
        elif pc in (0x40103958, 0x40103964, 0x401038d6): self.ret(0)
        elif pc in QUIET: self.ret(QUIET[pc])
        elif pc == 0x40039160 and hasattr(self, 'layout'):
            _, id, flag = struct.unpack('>3I', self.read(u.reg_read(UC_M68K_REG_A7) + 4, 12))
            self.u.mem_write(flag, bytes([self.locked])); self.ret(self.values.get(id, 0))
        elif STUB <= pc < STUB + 0x300:
            what = pc - STUB
            if what == 188:
                knob = self.word(u.reg_read(UC_M68K_REG_A7) + 8)
                self.ret(self.word(0x41ba039c + 44 * self.layout + 8 + 4 * knob) if knob < 8 else 0)
            elif what == 136: self.ret(9 if self.layout == 10 else self.layout)
            elif what == 196: self.ret(PROXY)
            elif what == 0x200 + 92:                        # a value's text: its number
                _, _, value, out = struct.unpack('>4I', self.read(u.reg_read(UC_M68K_REG_A7) + 4, 16))
                self.u.mem_write(out, b'%d\0' % (value >> 8 & 127)); self.ret(0)
            else: self.ret(0)
        elif pc == 0x400148f2: super().code(u, pc, n, ctx)

    def run(self, at, *args):
        self.u.reg_write(UC_M68K_REG_SR, 0x2700)
        self.u.reg_write(UC_M68K_REG_A7, 0x4b080000)
        self.u.mem_write(0x4b080000, struct.pack('>%dI' % (1 + len(args)), RET, *(a & 0xffffffff for a in args)))
        self.u.emu_start(at, RET, count=30000000)
        assert self.u.reg_read(UC_M68K_REG_PC) == RET, hex(at)
        return self.u.reg_read(UC_M68K_REG_D0)

    def page(self, layout, values, locked=True):
        """64 rows of 128, top first."""
        self.layout, self.values, self.locked = layout, values, locked
        self.top = HEAP + HEAP_SIZE // 2
        self.run(0x400f7242, BITMAP, 128, 64)
        self.run(DRAW_PAGE[layout], VIEW, BITMAP)
        bits = self.read(self.word(BITMAP + 16), 1024)
        columns = [int.from_bytes(bits[8 * x:8 * x + 8], 'big') for x in range(128)]
        return [''.join('#' if columns[x] >> 63 - y & 1 else '.' for x in range(128)) for y in range(64)][::-1]


def png(path, pages, across=3, zoom=4, gap=6):
    """Pages side by side, lit pixels light."""
    rows = []
    blank = '-' * gap
    for i in range(0, len(pages), across):
        group = pages[i:i + across] + [['-' * 128] * 64] * (across - len(pages[i:i + across]))
        rows += [blank.join(p[y] for p in group) for y in range(64)] + ['-' * len(blank.join(p[0] for p in group))] * gap
    shade = {'#': 235, '.': 12, '-': 70}
    raw = b''.join((b'\0' + bytes(v for c in row for v in [shade[c]] * zoom)) * zoom for row in rows)
    chunk = lambda k, d: struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', len(rows[0]) * zoom, len(rows) * zoom, 8, 0, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
