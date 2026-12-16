"""The 128-step prototype in Unicorn, over the stock OS 1.42 MAIN.

Builds main.c and sites.s at a fixed address and checks: turning 128 on takes
only 64-step tracks of a per-track pattern and refuses a site that is not
stock; the shadow is a copy (FILL EMPTY clears its trigs); every stock
instruction a site covers gives what the stock gives for the tracks and
patterns that are not chosen; a chosen track counts to 128 and its steps 65..128
go to the trig preparation as step - 64 with the shadow, and to the UI and the
LEDs as step - 64; turning it off puts the stock words back and moves a track
past 64 to the same step of the first half.

    python tools/probes/seq128-proto-st/test_proto_emu.py --stock <Syntakt OS 1.42 .syx>

$SGDK_BIN must hold SGDK 2.11's m68k toolchain (docs/SYNTAKT-BUILD.md).
"""
import argparse
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))
from elekloader import syx  # noqa: E402
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

LOAD = 0x47700000
RETURN = 0x47f00000
STACK = 0x47e00000
API = 0x47d00000
PATTERNS, SIZE, TRACK = 0x40a39b34, 0x2138c, 0x499
P = PATTERNS + 2 * SIZE
Q = PATTERNS + 5 * SIZE
SHADOW = 0x45dd0000
STEP, LAST, LOOP = 0x43bd83fc, 0x43bd8416, 0x43bd853c
NOW = 0x43bd8430
SITES = {0x4008d178: (0x1232, 0x1800, 0x660c), 0x4008cf78: (0x2f05, 0x42a7, 0x7396),
         0x4008cf8c: (0x2f05, 0x42a7, 0x7396), 0x4008c27c: (0x2f00, 0x2f08, 0x2f39),
         0x4008d230: (0x139e, 0x0800, 0x2247), 0x4008b7be: (0x41f9, 0x43bd, 0x8414)}
KEPT = (UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_A2, UC_M68K_REG_A3,
        UC_M68K_REG_A6)


def build(sgdk, work):
    tool = lambda n: str(pathlib.Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    env = dict(os.environ, GCC_EXEC_PREFIX=str(sgdk).rstrip('/\\') + '/', PATH=str(sgdk) + os.pathsep + os.environ['PATH'])
    run = lambda a: subprocess.run([str(x) for x in a], check=True, env=env, capture_output=True, text=True).stdout
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-fkeep-static-functions', '-I', ROOT / 'elekloader/sdk/include']
    run([tool('gcc')] + flags + ['-c', HERE / 'main.c', '-o', work / 'main.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', HERE / 'sites.s', '-o', work / 'sites.o'])
    (work / 'p.ld').write_text('SECTIONS { .image 0x%x : { *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); '
                               '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % LOAD)
    run([tool('ld'), '--no-warn-rwx-segments', '-T', work / 'p.ld', '-o', work / 'p.elf', work / 'main.o', work / 'sites.o'])
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', work / 'p.elf', work / 'p.bin'])
    undefined = [s for s in run([tool('nm'), '-u', work / 'p.elf']).split() if s != 'U']
    assert undefined == [], undefined
    symbols = {}
    for line in run([tool('nm'), work / 'p.elf']).splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    return (work / 'p.bin').read_bytes(), symbols


class Proto:
    def __init__(self, main, image, symbols):
        self.s = symbols
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.reg_write(UC_M68K_REG_SR, 0x2000)
        u.mem_map(0x40000000, 0x08000000)
        u.mem_write(0x40000400, main)
        u.mem_write(LOAD, image)
        self.stops = set()
        self.stopped = None
        self.hooks = {symbols['seq128_code16']: self.code16, symbols['seq128_sync']: lambda: self.ret(0)}
        u.hook_add(UC_HOOK_CODE, self.on_code)
        self.api()

    def w8(self, at, v): self.u.mem_write(at, bytes([v & 0xff]))
    def w16(self, at, v): self.u.mem_write(at, struct.pack('>H', v & 0xffff))
    def w32(self, at, v): self.u.mem_write(at, struct.pack('>I', v & 0xffffffff))
    def r8(self, at): return self.u.mem_read(at, 1)[0]
    def r16(self, at): return struct.unpack('>H', bytes(self.u.mem_read(at, 2)))[0]
    def r32(self, at): return struct.unpack('>I', bytes(self.u.mem_read(at, 4)))[0]
    def var(self, name): return self.r32(self.s[name])

    def api(self):
        smz, ui, host = API, API + 0x10, API + 0x80
        self.w32(smz, 1); self.w32(smz + 4, ui)
        self.w32(ui, 6); self.w32(ui + 40, host)
        self.w32(host, 12)
        assert self.call('proto_initialize', smz) == 0

    def ret(self, value):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.reg_write(UC_M68K_REG_D0, value)
        self.u.reg_write(UC_M68K_REG_A7, sp + 4)
        self.u.reg_write(UC_M68K_REG_PC, self.r32(sp))

    def on_code(self, u, at, size, user):
        if at in self.stops:
            self.stopped = at
            u.emu_stop()
        elif at in self.hooks:
            self.hooks[at]()

    def code16(self):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.code(self.r32(sp + 4), self.r32(sp + 8))
        self.ret(0)

    def code(self, at, half):
        """A code write: Unicorn keeps translated blocks, so drop the ones there."""
        self.w16(at, half)
        self.u.ctl_remove_cache(at & ~0xfff, (at & ~0xfff) + 0x1000)

    def call(self, name, *args):
        sp = STACK - 4 * len(args) - 4
        for i, a in enumerate(args):
            self.w32(sp + 4 + 4 * i, a)
        self.w32(sp, RETURN)
        self.u.reg_write(UC_M68K_REG_A7, sp)
        self.stops = {RETURN}
        self.u.emu_start(self.s[name] if isinstance(name, str) else name, RETURN + 2)
        return self.u.reg_read(UC_M68K_REG_D0)

    def run(self, at, stops, regs):
        """From `at` with `regs` until one of `stops`; the registers after."""
        sp = STACK - 0x100
        base = {UC_M68K_REG_D1: 0x11111111, UC_M68K_REG_D2: 0x22222222, UC_M68K_REG_D3: 0x33333333,
                UC_M68K_REG_D4: 0x44444444, UC_M68K_REG_D5: 0x55555555, UC_M68K_REG_D6: 0x66666666,
                UC_M68K_REG_D7: 0x77777777, UC_M68K_REG_A0: 0x4a0a0a0a, UC_M68K_REG_A1: 0x4a1a1a1a,
                UC_M68K_REG_A2: 0x4a2a2a2a, UC_M68K_REG_A3: 0x4a3a3a3a, UC_M68K_REG_A4: 0x4a4a4a4a,
                UC_M68K_REG_A5: 0x4a5a5a5a, UC_M68K_REG_A6: 0x4a6a6a6a, UC_M68K_REG_A7: sp}
        base.update(regs)
        for r, v in base.items():
            self.u.reg_write(r, v)
        self.stops = set(stops)
        self.stopped = None
        self.u.emu_start(at, 0x7ffffffe)
        assert self.stopped in stops, hex(self.u.reg_read(UC_M68K_REG_PC))
        out = {r: self.u.reg_read(r) for r in base}
        out['at'] = self.stopped
        out['sp0'] = sp
        return out, base


def pattern(p, per_track=1, master=1, lengths=(64, 64, 16), loop=(0, 0, 0)):
    p.w8(P + 0x21379, per_track)
    for at in (P, Q):
        p.w8(at + 0x21379, per_track)
        p.w16(at + 0x21374, master)
        for t in range(13):
            p.w16(at + TRACK * t + 0x3c9, lengths[t] if t < len(lengths) else 0)
            p.w8(at + TRACK * t + 0x458, loop[t] if t < len(loop) else 0)


def advance(p, pat, t, new_step, new_loop):
    """The stock advance after its increments; -> (step kept?, loop wrap?)."""
    p.w8(STEP + t, new_step)
    p.w8(LOOP + t, new_loop)
    out, base = p.run(0x4008d178, {0x4008d1bc, 0x4008d1c6}, {
        UC_M68K_REG_D1: 0x21379, UC_M68K_REG_A2: pat, UC_M68K_REG_A3: pat + TRACK * t, UC_M68K_REG_D2: t,
        UC_M68K_REG_A0: 0x12345600 | new_step, UC_M68K_REG_D0: 0x0000ab00 | new_loop,
        UC_M68K_REG_A4: STEP + t, UC_M68K_REG_A5: LOOP + t})
    for r in KEPT:
        assert out[r] == base[r], r
    return p.r8(STEP + t), out['at'] == 0x4008d1bc


def trig(p, site, back, t, pat, step):
    p.w8(STEP + t, step)
    out, base = p.run(site, {back}, {UC_M68K_REG_D0: pat, UC_M68K_REG_D6: t, UC_M68K_REG_A6: STEP + t,
                                     UC_M68K_REG_D5: 0x5555, UC_M68K_REG_A1: 0x41ad5134})
    sp = out[UC_M68K_REG_A7]
    assert sp == out['sp0'] - 24
    pushed = [p.r32(sp + 4 * i) for i in range(6)]
    assert pushed[0] == t and pushed[2] == 0x41ad5134 and pushed[4] == 0 and pushed[5] == 0x5555, pushed
    for r in (UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D7, UC_M68K_REG_A2,
              UC_M68K_REG_A3, UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6):
        assert out[r] == base[r], r
    return pushed[1], pushed[3]


def mid(p, t, step):
    out, base = p.run(0x4008c27c, {0x4008c288}, {UC_M68K_REG_D0: step, UC_M68K_REG_D2: t, UC_M68K_REG_A0: 0x41ad5134})
    sp = out[UC_M68K_REG_A7]
    assert sp == out['sp0'] - 16
    pushed = [p.r32(sp + 4 * i) for i in range(4)]
    assert pushed[0] == t and pushed[2] == 0x41ad5134, pushed
    for r in (UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D7, UC_M68K_REG_A0) + KEPT:
        assert out[r] == base[r], r
    return pushed[1], pushed[3]


def ui_copy(p, t, last, step):
    p.w8(LAST + t, last); p.w8(STEP + t, step)
    out, base = p.run(0x4008d230, {0x4008d23a}, {
        UC_M68K_REG_D0: t, UC_M68K_REG_D4: p.r32(NOW), UC_M68K_REG_A6: LAST + t, UC_M68K_REG_A5: STEP + t,
        UC_M68K_REG_A1: 0x444e3370, UC_M68K_REG_A4: 0x444e337d + t, UC_M68K_REG_D7: 0x444e33cc})
    assert out[UC_M68K_REG_D0] == t + 1 and out[UC_M68K_REG_A1] == 0x444e33cc
    assert (out[UC_M68K_REG_A6], out[UC_M68K_REG_A5], out[UC_M68K_REG_A4]) == (LAST + t + 1, STEP + t + 1, 0x444e337e + t)
    for r in (UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D7,
              UC_M68K_REG_A2, UC_M68K_REG_A3):
        assert out[r] == base[r], r
    return p.r8(0x444e3370 + t), p.r8(0x444e337d + t)


def shown(p, t, last):
    p.w8(LAST + t, last)
    return p.call(0x4008b7ac, t)


def behaviour(p):
    """Everything the sites decide, for the cases the prototype must keep stock."""
    pattern(p)
    r = []
    for t, s in ((0, 64), (0, 63), (2, 16), (2, 5), (0, 128)):
        r.append(advance(p, Q, t, s, s))
    pattern(p, per_track=0)
    p.w16(P + 0x21374, 32); p.w16(Q + 0x21374, 32)
    r.append(advance(p, P, 0, 32, 32))
    pattern(p, loop=(0, 0, 8))
    r.append(advance(p, P, 2, 9, 8))
    pattern(p)
    for t, pat, s in ((0, Q, 70), (2, P, 70), (0, P, 10)):
        r.append(trig(p, 0x4008cf78, 0x4008cf86, t, pat, s))
        r.append(trig(p, 0x4008cf8c, 0x4008cf9a, t, pat, s))
    p.w32(NOW, P)
    r.append(mid(p, 2, 70)); r.append(mid(p, 0, 10)); r.append(mid(p, 0, 0xffffffc8))
    r.append(ui_copy(p, 2, 70, 71)); r.append(ui_copy(p, 0, 10, 11)); r.append(ui_copy(p, 0, 255, 0))
    r.append(shown(p, 2, 70)); r.append(shown(p, 0, 10)); r.append(shown(p, 13, 0))
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'))
    ap.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    a = ap.parse_args()
    if not a.stock or not a.sgdk:
        print('SKIP: needs --stock and --sgdk (or $SYNTAKT_STOCK, $SGDK_BIN)')
        return 0
    main_image = syx.Syx(pathlib.Path(a.stock).read_bytes()).section(3)
    with tempfile.TemporaryDirectory() as d:
        image, symbols = build(a.sgdk, pathlib.Path(d))
    p = Proto(main_image, image, symbols)
    p.w32(NOW, P)

    stock = behaviour(p)

    # Refusals: not per track, a master length that is not a multiple of 128,
    # no 64-step track, a site that is not stock.
    p.w32(NOW, P)
    pattern(p, per_track=0)
    p.w32(symbols['choice'], 13); p.call('turn_on'); assert p.var('error') == 2 and not p.var('on')
    pattern(p, master=96)
    p.call('turn_on'); assert p.var('error') == 3
    pattern(p, master=256)
    p.w32(symbols['choice'], 3); p.call('turn_on'); assert p.var('error') == 4    # track 3 is 16 steps
    pattern(p)
    p.code(0x4008cf78, 0x4e71)
    p.w32(symbols['choice'], 13); p.call('turn_on'); assert p.var('error') == 5 and not p.var('on')
    assert all(p.r16(at + 2 * k) == w[k] for at, w in SITES.items() if at != 0x4008cf78 for k in range(3))
    p.code(0x4008cf78, 0x2f05)

    # On, FILL EMPTY: tracks 1 and 2 (64 steps); track 3 (16) is not taken.
    for t in range(3):
        p.w16(P + TRACK * t, 0x0001)                  # a trig on step 1
    p.w32(symbols['fill'], 1)
    p.call('turn_on')
    assert p.var('error') == 0 and p.var('on') == 1 and p.var('seq128_mask') == 3, (p.var('error'), p.var('seq128_mask'))
    assert p.var('seq128_pattern') == P and p.var('seq128_shadow') == SHADOW
    for at in SITES:
        assert p.r16(at) == 0x4ef9
    assert bytes(p.u.mem_read(SHADOW + 0x200, 0x100)) == bytes(p.u.mem_read(P + 0x200, 0x100))
    assert p.r16(SHADOW) == 0 and p.r16(SHADOW + TRACK) == 0 and p.r16(SHADOW + 2 * TRACK) == 1

    # What is not chosen stays stock.
    assert behaviour(p) == stock

    # A chosen track: 128 steps, the second half from the shadow.
    pattern(p)
    assert advance(p, P, 0, 64, 64) == (64, False)
    assert advance(p, P, 1, 127, 127) == (127, False)
    assert advance(p, P, 0, 128, 128) == (0, True)              # the A:B count once per 128
    pattern(p, loop=(8, 0, 0))
    assert advance(p, P, 0, 9, 8) == (9, True)                   # a Page Loop still wraps loop[t]
    pattern(p)
    b0 = p.var('seq128_b_trigs')
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 70) == (SHADOW, 6)
    assert trig(p, 0x4008cf8c, 0x4008cf9a, 1, P, 64) == (SHADOW, 0)
    assert trig(p, 0x4008cf78, 0x4008cf86, 1, P, 127) == (SHADOW, 63)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 63) == (P, 63)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 255) == (P, 255)
    p.w32(NOW, P)
    assert mid(p, 0, 70) == (SHADOW, 6)
    assert mid(p, 1, 0xffffffc8) == (P, 0xffffffc8)              # a negative step stays
    assert p.var('seq128_b_trigs') == b0 + 4
    assert ui_copy(p, 0, 70, 71) == (6, 7)
    assert ui_copy(p, 1, 63, 64) == (63, 0)
    assert ui_copy(p, 0, 255, 0) == (255, 0)
    assert shown(p, 0, 100) == 36 and shown(p, 1, 20) == 20
    p.w32(NOW, Q)
    assert ui_copy(p, 0, 70, 71) == (70, 71) and shown(p, 0, 100) == 100
    p.w32(NOW, P)

    # Off: stock words back; a track past 64 goes on from the same step of the first half.
    p.w8(STEP + 0, 101); p.w8(LAST + 0, 100); p.w8(LOOP + 0, 101); p.w8(STEP + 2, 101)
    p.call('turn_off')
    assert not p.var('on') and not p.var('seq128_mask')
    for at, w in SITES.items():
        assert tuple(p.r16(at + 2 * k) for k in range(3)) == w
    assert (p.r8(STEP), p.r8(LAST), p.r8(LOOP), p.r8(STEP + 2)) == (37, 36, 37, 101)
    assert behaviour(p) == stock
    print('PASS: 128-step prototype sites, refusals, shadow, second half, stock elsewhere, off')
    return 0


if __name__ == '__main__':
    sys.exit(main())
