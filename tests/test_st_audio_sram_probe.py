#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""AUDIO SRAM probe (examples/audio-sram-probe-st), both sides in Unicorn.

Checks, without any firmware (the stock AMP routine is a bare rts):
- the boot part times every body in every mode, its registers agree between
  DDR and SRAM, RAMBAR takes only the stock value and the one with SC clear,
  the vectors, the interrupt level and MACSR come back, and nothing outside
  the zone 800040b0..800049e0 is written in SRAM;
- a fault in the open mode is caught: stock RAMBAR, no hook, no live run;
- a zone that is not zero at boot is not touched;
- every block runs the live part, keeps the callee-saved registers, sees a
  word that changes, and then runs nothing from the zone;
- MAIN's page asks, gets the three pages and draws them; NO closes it;
  a cursor query left in the mailbox is collected first.
Emulated time means nothing: the readings are the unit's to give.

    python tests/test_st_audio_sram_probe.py [--cc m68k-elf-gcc]
"""
import argparse, json, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'examples/audio-sram-probe-st'
sys.path.insert(0, str(ROOT))

from unicorn import (Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE, UC_HOOK_MEM_READ,  # noqa: E402
                     UC_HOOK_MEM_WRITE)
from unicorn.m68k_const import (UC_CPU_M68K_CFV4E, UC_M68K_REG_A2, UC_M68K_REG_A7, UC_M68K_REG_D0,  # noqa: E402
                                UC_M68K_REG_D2, UC_M68K_REG_PC, UC_M68K_REG_SR)

BANK, STACK, STOP = 0x42050000, 0x48000000, 0x46fffff0
VECTORS, AMP_CALL, AMP = 0x40000000, 0x40000abc, 0x4000168e
ZONE, END = 0x800040b0, 0x800049e0
STOCK, OPEN = 0x80000235, 0x80000225
ADDITEM, COLLECT, FILLRECT, INVALIDATE = 0x46200000, 0x46200010, 0x400f7fb6, 0x400ffe22
M = 0xffffffff


def build(cc, side):
    from elekloader.devices import syntakt
    manifest = json.loads((MOD / 'mod.json').read_text())
    names = manifest['sources'] if side == 'main' else manifest['smz_module']['audio']['sources']
    w, pre, objects = Path(tempfile.mkdtemp()), cc[:-3], []
    for i, name in enumerate(names):
        obj = w / f'{i}.o'
        subprocess.run([pre + 'as', '-mcpu=54415', str(MOD / name), '-o', str(obj)] if name.endswith('.s') else
                       [cc, *syntakt.DEVICE.toolchain['cflags'], '-fno-jump-tables',
                        '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(MOD / name), '-o', str(obj)], check=True)
        objects.append(str(obj))
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % BANK, '-e', '0', *objects], check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', '--set-section-flags', '.bss=alloc,load,contents',
                    str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym


class Cpu:
    def __init__(self, image, sym):
        self.sym = sym
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, size in ((0, 0x1000), (0x10000000, 0x1000), (0x40000000, 0x200000), (0x42000000, 0x200000),
                         (0x46000000, 0x1000000), (0x47ff0000, 0x20000), (0x80000000, 0x10000)):
            if at == 0x46000000:
                size = 0x400000
            u.mem_map(at, size)
        u.mem_map(0x46fff000, 0x1000)
        u.mem_write(BANK, image + bytes(-len(image) % 4))
        u.mem_write(STOP, b'\x4e\x71\x4e\x71')
        u.reg_write(UC_M68K_REG_SR, 0x2000)

    def r32(self, a):
        return struct.unpack('>I', self.u.mem_read(a, 4))[0]

    def w32(self, a, *v):
        self.u.mem_write(a, struct.pack('>%dI' % len(v), *(x & M for x in v)))

    def call(self, at, *args, count=40_000_000):
        sp = STACK - 0x100
        self.w32(sp, STOP, *args)
        self.u.reg_write(UC_M68K_REG_A7, sp)
        self.u.emu_start(at, STOP, count=count)
        assert self.u.reg_read(UC_M68K_REG_PC) == STOP, hex(self.u.reg_read(UC_M68K_REG_PC))
        return self.u.reg_read(UC_M68K_REG_D0)


class Audio(Cpu):
    """RAMBAR and CACR writes and the timer are played here: Unicorn has none."""
    def __init__(self, image, sym, fault=None, dirty=None):
        super().__init__(image, sym)
        u, self.fault, self.rambar, self.values, self.ran = self.u, fault, STOCK, [], {STOCK: 0, OPEN: 0}
        self.ticks, self.outside, self.amp = 0, [], 0
        self.w32(0x4004005c, VECTORS)
        self.w32(VECTORS, *(0x40000404 + 0x10000 * i for i in range(256)))
        u.mem_write(AMP_CALL, struct.pack('>HI', 0x4eb9, AMP))
        u.mem_write(AMP, b'\x4e\x75')
        u.mem_map(0xfc070000, 0x8000)
        if dirty:
            self.w32(dirty, 1)
        for i in range(0, len(image) - 3, 2):
            word = image[i:i + 4]
            if word == b'\x4e\x7b\x0c\x05':
                u.hook_add(UC_HOOK_CODE, self.movec_rambar, begin=BANK + i, end=BANK + i)
            elif word == b'\x4e\x7b\x00\x02':
                u.hook_add(UC_HOOK_CODE, self.skip, begin=BANK + i, end=BANK + i)
        u.hook_add(UC_HOOK_CODE, self.in_zone, begin=ZONE, end=END)
        u.hook_add(UC_HOOK_CODE, self.at_amp, begin=AMP, end=AMP)
        u.hook_add(UC_HOOK_MEM_READ, self.timer, begin=0xfc07400c, end=0xfc07400f)
        u.hook_add(UC_HOOK_MEM_WRITE, lambda u, t, a, n, v, x: self.outside.append(a), begin=0x80000000, end=ZONE - 1)
        u.hook_add(UC_HOOK_MEM_WRITE, lambda u, t, a, n, v, x: self.outside.append(a), begin=END, end=0x8000ffff)

    def skip(self, u, at, size, data):
        u.reg_write(UC_M68K_REG_PC, at + 4)

    def movec_rambar(self, u, at, size, data):
        self.rambar = u.reg_read(UC_M68K_REG_D0) & M
        self.values.append(self.rambar)
        u.reg_write(UC_M68K_REG_PC, at + 4)

    def in_zone(self, u, at, size, data):
        self.ran[self.rambar] += 1
        if self.fault == self.rambar:
            u.reg_write(UC_M68K_REG_A7, u.reg_read(UC_M68K_REG_A7) - 8)      # the frame
            u.reg_write(UC_M68K_REG_PC, self.r32(VECTORS + 8))

    def at_amp(self, u, at, size, data):
        self.amp += 1

    def timer(self, u, access, at, size, value, data):
        self.ticks += 100
        self.w32(0xfc07400c, self.ticks)

    def report(self):
        return struct.unpack('>16I', self.u.mem_read(self.sym['asp_report'], 64))


STATE, FAULTS, BLOCKS, ERRORS, LIVE, CHANGED = range(6)


def check_boot(image, sym):
    a = Audio(image, sym)
    vectors = bytes(a.u.mem_read(VECTORS, 1024))
    sr = a.u.reg_read(UC_M68K_REG_SR)
    a.call(sym['asp_audio_init'])
    r = a.report()
    assert r[STATE] == 1 | 2 | 4 | 8, hex(r[STATE])
    assert not r[FAULTS] and not r[CHANGED]
    assert set(a.values) == {STOCK, OPEN} and a.rambar == OPEN and a.ran[STOCK] and a.ran[OPEN], a.values
    assert bytes(a.u.mem_read(VECTORS, 1024)) == vectors and a.u.reg_read(UC_M68K_REG_SR) & 0x700 == sr & 0x700
    assert not a.outside, [hex(x) for x in a.outside[:4]]
    assert bytes(a.u.mem_read(AMP_CALL, 6)) == struct.pack('>HI', 0x4eb9, sym['asp_amp'])
    return a


def check_blocks(a):
    sym = a.sym
    kept = [(UC_M68K_REG_D2 + i, 0x1111 * (i + 1)) for i in range(6)] + [(UC_M68K_REG_A2 + i, 0x40010000 + i * 4) for i in range(5)]
    for reg, v in kept:
        a.u.reg_write(reg, v)
    for n in range(50):
        a.call(sym['asp_amp'])
    r = a.report()
    assert r[BLOCKS] == 50 and a.amp == 50 and not r[ERRORS] and not r[CHANGED], r
    assert r[LIVE] >> 16 <= r[LIVE] & 0xffff < 0xffff
    assert all(a.u.reg_read(reg) & M == v for reg, v in kept)
    assert not a.outside
    ran = a.ran[OPEN]
    a.w32(ZONE + 4 * 500, 0)                       # inside the code that runs
    for n in range(25):
        a.call(sym['asp_amp'])
    r = a.report()
    assert r[CHANGED] and r[BLOCKS] == 75 and a.ran[OPEN] == ran, 'code ran from a changed zone'


def check_faults(image, sym):
    a = Audio(image, sym, fault=OPEN)
    a.call(sym['asp_audio_init'])
    r = a.report()
    assert r[FAULTS] == 16 and r[STATE] == 1 | 2 and a.rambar == STOCK, r
    assert bytes(a.u.mem_read(AMP_CALL, 6)) == struct.pack('>HI', 0x4eb9, AMP)
    assert a.r32(VECTORS + 8) == 0x40020404
    a = Audio(image, sym, fault=STOCK)
    a.call(sym['asp_audio_init'])
    assert a.report()[FAULTS] == 0b01100 and not a.report()[STATE] & 8
    a = Audio(image, sym, dirty=END - 4)
    before = bytes(a.u.mem_read(0x80000000, 0x10000))
    a.call(sym['asp_audio_init'])
    assert a.report()[CHANGED] == END - 4 and not a.report()[STATE] and not a.values
    assert bytes(a.u.mem_read(0x80000000, 0x10000)) == before


def host_offsets(cc):
    w = Path(tempfile.mkdtemp())
    (w / 'o.c').write_text('#include <syntakt/modules.h>\n#include <syntakt/host.h>\n#define O(t,m) __builtin_offsetof(struct t,m)\n'
        'const unsigned offsets[]={O(st_smz_api,ui),O(st_machine_ui_api,version),O(st_machine_ui_api,host),'
        'O(st_machine_host_api,version),O(st_machine_host_api,pool_busy),O(st_machine_host_api,query_owner),'
        'O(st_machine_host_api,additem),O(st_machine_ui_api,wave_idle)};\n')
    subprocess.run([cc, '-mcpu=54415', '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(w / 'o.c'), '-o', str(w / 'o.o')], check=True)
    subprocess.run([cc[:-3] + 'objcopy', '-O', 'binary', '-j', '.rodata', str(w / 'o.o'), str(w / 'o.bin')], check=True)
    return struct.unpack('>8I', (w / 'o.bin').read_bytes()[:32])


def check_page(image, sym, audio, cc):
    m = Cpu(image, sym)
    api, ui, host, busy, owner, ctrl, event, bmp = (0x46210000 + 0x400 * i for i in range(8))
    o = host_offsets(cc)
    m.w32(api, 1); m.w32(api + o[0], ui); m.w32(ui + o[1], 9); m.w32(ui + o[2], host); m.w32(host + o[3], 29)
    m.w32(ui + o[7], COLLECT); m.w32(host + o[4], busy); m.w32(host + o[5], owner); m.w32(host + o[6], ADDITEM)
    screen, rows = {}, []
    for at in (ADDITEM, COLLECT, FILLRECT, INVALIDATE):
        m.u.mem_write(at, b'\x4e\x75')

    def arg(i):
        return struct.unpack('>i', m.u.mem_read(m.u.reg_read(UC_M68K_REG_A7) + 4 * i, 4))[0]

    def fill(u, at, size, data):
        _, x0, y0, x1, y1, ink = (arg(i) for i in range(1, 7))
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                assert 0 <= x < 128 and 0 <= y < 64, (x, y)
                screen[x, y] = ink
    m.u.hook_add(UC_HOOK_CODE, fill, begin=FILLRECT, end=FILLRECT)
    m.u.hook_add(UC_HOOK_CODE, lambda u, at, n, d: rows.append(arg(2)), begin=ADDITEM, end=ADDITEM)
    descriptor = struct.unpack('>4I', m.u.mem_read(sym['audio_sram_probe_module'], 16))
    assert m.call(descriptor[1], api) == 0
    m.call(sym['asp_settings'], 0x46213000)
    assert len(rows) == 1
    m.call(m.r32(rows[0] + 4), event)              # select, no menu data
    # a sampler page was left with its query out: the core's tick collects it
    collected = []

    def collect(u, at, size, data):
        collected.append((arg(1), arg(2), m.r32(owner)))
        m.w32(owner, 0x100)
    m.u.hook_add(UC_HOOK_CODE, collect, begin=COLLECT, end=COLLECT)
    m.w32(owner, 1)
    for n in range(19):
        m.call(sym['asp_tick'], ctrl)
        assert m.r32(owner) == (0x101 if n >= 7 else 1) and not collected, n
    m.call(sym['asp_tick'], ctrl)
    assert collected == [(0, 0, 0x101)] and m.r32(owner) == 0x100
    turns = 0
    for n in range(200):
        m.call(sym['asp_tick'], ctrl)
        audio.u.mem_write(0x800, bytes(m.u.mem_read(0x10000800, 0x400)))
        audio.call(sym_audio['asp_amp'])
        m.u.mem_write(0x10000800, bytes(audio.u.mem_read(0x800, 0x400)))
        turns += m.r32(owner) == 2
    assert turns and m.r32(owner) in (0, 2)
    got = struct.unpack('>16I', m.u.mem_read(sym['report'], 64))
    now = audio.report()
    assert got[0] == now[0] and got[5:] == now[5:] and 0 < now[BLOCKS] - got[BLOCKS] < 60, (got, now)
    m.call(sym['asp_draw'], bmp, ctrl)
    picture = [''.join('#' if screen.get((x, y)) else '.' for x in range(128)) for y in range(63, -1, -1)]
    m.w32(event + 12, 13, 1)
    assert m.call(sym['asp_key'], 0, event) == 1 and m.r32(owner) == 0
    m.w32(event + 12, 13, 0)
    assert m.call(sym['asp_key'], 0, event) == 1 and m.call(sym['asp_key'], 0, event) == 0
    return picture


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--cc', default='m68k-elf-gcc')
    p.add_argument('--show', action='store_true', help='print the page')
    args = p.parse_args()
    image, sym_audio = build(args.cc, 'audio')
    audio = check_boot(image, sym_audio)
    page = Audio(image, sym_audio)
    page.call(sym_audio['asp_audio_init'])
    check_blocks(audio)
    check_faults(image, sym_audio)
    main_image, main_sym = build(args.cc, 'main')
    picture = check_page(main_image, main_sym, page, args.cc)
    if args.show:
        print('\n'.join(picture))
    print('PASS: boot measurements, faults, occupied and changed zone, live blocks, mailbox and page')
