#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""LFO3 2.2's shape editor (mods/lfo3-st/editor.c) compiled for the unit, in Unicorn.

editor.c, shapes.c and shapes.s are built with the bank's compiler and flags
and run on the ColdFire model with the stock OS 1.42 MAIN image mapped. The
OS routines the editor calls (the UI controller, the value getter, drawing,
the encoder helpers, the popup) are answered at their entries by this test,
with a fake MainScreen and LFO view; the core's preferences are a dictionary
here. Checks:

- the shapes kept in the preferences replace the bank's at start, and their
  latched values follow; an absent or damaged record keeps the bank's;
- YES on LFO3's page opens the editor only with WAVE on US1..US4, without
  FUNC, without held trigs and with LFO3 on; its release is taken too;
- A..E edit the shape LFO3 plays (point, level, draw, shift, presets),
  F..H are taken and change nothing, LEVEL stays native;
- NO, another key, FUNC, another page or another wave put the shape back;
- YES writes all four shapes to keys 6..8 (24 words that decode to them)
  and says so; a refused write says NOT SAVED;
- drawing stays inside the page (x 20..127, y 0..53) and its texts fit;
- the 6-bit codec round-trips every level, and a code of 63 is refused.

    python tests/test_st_lfo3_editor_emu.py --stock <Syntakt OS 1.42 .syx>

Needs m68k-elf-gcc (ELEKLOADER_CROSS/GCC_EXEC_PREFIX as for the bank) and
Unicorn. No device access.
"""
import argparse
import os
import pathlib
import random
import re
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from elekloader import syx  # noqa: E402
from elekloader.devices import syntakt  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

LFO3 = ROOT / 'mods' / 'lfo3-st'
INCLUDE = ROOT / 'elekloader' / 'sdk' / 'include'
BASE, CODE, STACK, RETURN, FAKE, NATIVE = 0x40000400, 0x47000000, 0x48010000, 0x4f000000, 0x45000000, 0x46000000
LFO3_ID, LFO_VIEW, MAIN_SCREEN = 0x3f9, 0x402403ec, 0x401c849c
KEY_YES, KEY_NO, KEY_UP = 12, 13, 14
UI, VALUE, TRIGS, INVALIDATE, NOTIFY, HELD = 0x4016e044, 0x40039160, 0x400c3582, 0x400ffe22, 0x400c347c, 0x40102f40
FILL, PRINT, DELTA, PRESSED, INCREMENT = 0x400f7fb6, 0x400f8bd0, 0x400f6866, 0x400f6884, 0x400f6a96
PREFS = NATIVE + 0x100
STUB = r'''
typedef unsigned int u32;
#include <syntakt/persist.h>
u32 lfo3_feature_enabled __attribute__((section(".data")))=1;
u32 test_third __attribute__((section(".data")))=1;
struct st_persistence_api test_api __attribute__((section(".data")))={1,0,0,0,0,(void *)%#x};
const struct st_persistence_api *state_persistence __attribute__((section(".data")))=&test_api;
u32 lfo3_page_is_third(void *view){(void)view;return test_third;}
''' % PREFS


def toolchain():
    prefix = os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-')
    for value in vars(syntakt).values():
        tc = getattr(value, 'toolchain', None)
        if isinstance(tc, dict) and 'cflags' in tc:
            return prefix, tc['cflags']
    raise SystemExit('no Syntakt toolchain flags in elekloader/devices/syntakt.py')


def build(tmp):
    prefix, cflags = toolchain()
    stub = pathlib.Path(tmp) / 'stub.c'
    stub.write_text(STUB)
    objs = []
    for src in (LFO3 / 'editor.c', LFO3 / 'shapes.c', LFO3 / 'shapes.s', stub):
        obj = pathlib.Path(tmp) / (src.name + '.o')
        if src.suffix == '.c':
            cmd = [prefix + 'gcc', *cflags, '-fno-jump-tables', '-I', str(INCLUDE), '-I', str(LFO3), '-c']
        else:
            cmd = [prefix + 'as', '-mcpu=54415']
        subprocess.run([*cmd, '-o', str(obj), str(src)], check=True)
        objs.append(str(obj))
    elf = pathlib.Path(tmp) / 'editor.elf'
    subprocess.run([prefix + 'ld', '-Ttext=%#x' % CODE, '-e', 'lfo3_editor_key', '-o', str(elf), *objs], check=True)
    out = subprocess.run([prefix + 'nm', str(elf)], check=True, capture_output=True, text=True).stdout
    symbols = {line.split()[2]: int(line.split()[0], 16) for line in out.splitlines() if len(line.split()) == 3}
    image = pathlib.Path(tmp) / 'editor.bin'
    subprocess.run([prefix + 'objcopy', '-O', 'binary', str(elf), str(image)], check=True)
    return image.read_bytes(), symbols


def s8(b):
    return b - 256 if b > 127 else b


class Unit:
    """Stock MAIN, the editor's code, a fake MainScreen/LFO view and the OS entries it calls."""

    def __init__(self, main, code, sym):
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.mem_map(0x40000000, (len(main) + 0x103ff) & ~0xffff)
        u.mem_write(BASE, main)
        u.mem_map(CODE, (len(code) + 0x20000) & ~0xffff)
        u.mem_write(CODE, code)
        u.mem_map(STACK - 0x10000, 0x20000)
        u.mem_map(RETURN, 0x1000)
        u.mem_write(RETURN, b'\x4e\x71' * 8)
        u.mem_map(FAKE, 0x10000)
        u.mem_map(NATIVE, 0x1000)
        u.mem_write(NATIVE, b'\x4e\x75' * 0x800)          # rts, should a stub be reached
        self.sym = sym
        self.ui, self.view, self.main, self.selection = FAKE, FAKE + 0x400, FAKE + 0x800, FAKE + 0xc00
        self.event = FAKE + 0x1000
        self.put(self.ui + 0x40 + 0x1c, FAKE + 0x200)       # manager node
        self.put(FAKE + 0x200 + 8, self.main)
        self.put(self.main, MAIN_SCREEN)
        self.put(self.main + 0xc0, self.view)
        self.put(self.view, LFO_VIEW)
        self.put(self.view + 0x88, 0x17)
        self.put(self.view + 0x6c, self.selection)
        self.wave, self.trigs, self.func, self.ui_ok = 0xb00, 0, 0, True
        self.prefs, self.pref_fail, self.writes = {}, False, 0
        self.invalidated, self.notes, self.fills, self.texts = 0, [], [], []
        self.answers = {UI: self.a_ui, VALUE: self.a_value, TRIGS: lambda a: self.trigs, INVALIDATE: self.a_inv,
                        NOTIFY: self.a_notify, HELD: lambda a: self.func if a[0] == 1 else 0, FILL: self.a_fill,
                        PRINT: self.a_print, DELTA: lambda a: self.get(a[0] + 20), PRESSED: lambda a: 0,
                        INCREMENT: lambda a: (a[2] * 256) & 0xffffffff, PREFS: self.a_prefs}
        for at in self.answers:
            u.hook_add(UC_HOOK_CODE, self.hook, begin=at, end=at)

    def put(self, at, v):
        self.u.mem_write(at, struct.pack('>I', v & 0xffffffff))

    def get(self, at):
        return struct.unpack('>I', bytes(self.u.mem_read(at, 4)))[0]

    def cstr(self, at):
        out = bytearray()
        while True:
            b = self.u.mem_read(at + len(out), 1)[0]
            if not b:
                return out.decode('latin-1')
            out.append(b)

    def hook(self, u, at, size, _):
        sp = u.reg_read(UC_M68K_REG_A7)
        args = [self.get(sp + 4 + 4 * i) for i in range(12)]
        u.reg_write(UC_M68K_REG_D0, self.answers[at](args) & 0xffffffff)
        u.reg_write(UC_M68K_REG_A7, sp + 4)
        u.reg_write(UC_M68K_REG_PC, self.get(sp))

    def a_ui(self, a):
        return self.ui if self.ui_ok else 0

    def a_value(self, a):
        assert a[0] == self.view and a[1] == LFO3_ID + 4, 'value getter: view and WAVE'
        return self.wave

    def a_inv(self, a):
        self.invalidated += 1
        return 0

    def fmt(self, a, first):
        f, i = self.cstr(a[first]), first + 1
        out = ''
        for m in re.split(r'(%[ds])', f):
            if m == '%d':
                out += str(struct.unpack('>i', struct.pack('>I', a[i]))[0])
                i += 1
            elif m == '%s':
                out += self.cstr(a[i])
                i += 1
            else:
                out += m
        return out

    def a_notify(self, a):
        assert a[0] == self.selection
        self.notes.append(self.fmt(a, 1))
        return 0

    def a_fill(self, a):
        x0, y0, x1, y1 = (struct.unpack('>i', struct.pack('>I', v))[0] for v in a[1:5])
        self.fills.append((x0, y0, x1, y1))
        return 0

    def a_print(self, a):
        self.texts.append((struct.unpack('>i', struct.pack('>I', a[2]))[0], self.fmt(a, 5)))
        return 0

    def a_prefs(self, a):
        key, at, count, write = a[:4]
        assert count == 8 and key in (6, 7, 8), 'LFO3 keys 6..8, eight words'
        if write:
            self.writes += 1
            if self.pref_fail:
                return 0xffffffff
            self.prefs[key] = list(struct.unpack('>8I', bytes(self.u.mem_read(at, 32))))
            return 1
        if key not in self.prefs:
            return 0
        self.u.mem_write(at, struct.pack('>8I', *self.prefs[key]))
        return 1

    def call(self, name, args=()):
        u = self.u
        sp = STACK - 0x100
        data = b''.join(struct.pack('>I', v & 0xffffffff) for v in args)
        sp -= len(data)
        u.mem_write(sp, data)
        sp -= 4
        u.mem_write(sp, struct.pack('>I', RETURN))
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(self.sym[name], RETURN, count=400000)
        assert u.reg_read(UC_M68K_REG_A7) == sp + 4, 'stack not balanced'
        return u.reg_read(UC_M68K_REG_D0)

    def key(self, key, press=True, flags=0):
        self.put(self.event + 12, key)
        self.put(self.event + 16, (1 if press else 0) | flags)
        return self.call('lfo3_editor_key', (0, self.event))

    def tap(self, key, flags=0):
        return self.key(key, True, flags), self.key(key, False, flags)

    def turn(self, knob, delta):
        self.put(self.event + 12, knob)
        self.put(self.event + 20, delta)
        return self.call('lfo3_editor_encoder', (0, self.event))

    def shapes(self):
        return [[s8(b) for b in self.u.mem_read(self.sym['lfo3_user'] + 32 * s, 32)] for s in range(4)]

    def word(self, name, i):
        return self.get(self.sym[name] + 4 * i)

    def poke(self, name, v):
        self.put(self.sym[name], v)


def level(p):
    n = p * 31
    return (n + 63) // 127 if n >= 0 else -((-n + 63) // 127)


def point(lv):
    lv = max(-31, min(31, lv))
    return (lv * 127 + 15) // 31 if lv >= 0 else -((-lv * 127 + 15) // 31)


def pack(shapes):
    bits = ''.join('{:06b}'.format(level(p) + 31) for s in shapes for p in s)
    return [int(bits[i:i + 32], 2) for i in range(0, 768, 32)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', type=pathlib.Path, required=True)
    a = ap.parse_args()
    main_image = syx.Syx(a.stock.read_bytes()).section(3)
    fails = 0

    def check(ok, what):
        nonlocal fails
        if not ok:
            fails += 1
            print('FAIL:', what)

    with tempfile.TemporaryDirectory() as tmp:
        code, sym = build(tmp)
        t = Unit(main_image, code, sym)
        bank = t.shapes()
        t.call('lfo3_shapes_init')
        half_bank = [t.word('lfo3_wave_half', 11 + s) for s in range(4)]

        # the codec: every level, both ways; 63 is refused
        for lv in range(-31, 32):
            check(level(point(lv)) == lv, 'level %d round-trips' % lv)
        rng = random.Random(22)
        mine = [[point(rng.randrange(-31, 32)) for _ in range(32)] for _ in range(4)]
        words = pack(mine)
        t.u.mem_write(FAKE + 0x2000, struct.pack('>24I', *words))
        check(t.call('lfo3_user_unpack', (FAKE + 0x2000, FAKE + 0x3000)) == 1, 'unpack accepts a packed record')
        got = [[s8(b) for b in t.u.mem_read(FAKE + 0x3000 + 32 * s, 32)] for s in range(4)]
        check(got == mine, 'unpack gives the packed shapes')
        t.call('lfo3_user_pack', (FAKE + 0x3000, FAKE + 0x4000))
        check(list(struct.unpack('>24I', bytes(t.u.mem_read(FAKE + 0x4000, 96)))) == words, 'pack matches the model')
        bad = list(words)
        bad[5] |= 0x3f << 8                         # a point's code at 63
        t.u.mem_write(FAKE + 0x2000, struct.pack('>24I', *bad))
        t.u.mem_write(FAKE + 0x3000, b'\x11' * 128)
        if any((''.join('{:032b}'.format(w) for w in bad)[6 * i:6 * i + 6]) == '111111' for i in range(128)):
            check(t.call('lfo3_user_unpack', (FAKE + 0x2000, FAKE + 0x3000)) == 0, 'a code of 63 is refused')
            check(bytes(t.u.mem_read(FAKE + 0x3000, 128)) == b'\x11' * 128, 'a refused record writes nothing')

        # start: absent, partial, damaged, then a kept record
        t.call('lfo3_user_load')
        check(t.shapes() == bank, 'no record: the bank shapes')
        t.prefs = {6: words[0:8], 7: words[8:16]}
        t.call('lfo3_user_load')
        check(t.shapes() == bank, 'two of three keys: the bank shapes')
        t.prefs = {6: bad[0:8], 7: bad[8:16], 8: bad[16:24]}
        t.call('lfo3_user_load')
        check(t.shapes() == bank, 'a damaged record: the bank shapes')
        t.prefs = {6: words[0:8], 7: words[8:16], 8: words[16:24]}
        t.call('lfo3_user_load')
        check(t.shapes() == mine, 'a kept record replaces the bank shapes')
        half_kept = [t.word('lfo3_wave_half', 11 + s) for s in range(4)]
        check(half_kept != half_bank and all(h == ((m[16] * 256) << 16) & 0xffffffff for h, m in zip(half_kept, mine)),
              'the latched values follow the kept shapes')

        # opening: only with WAVE on US1..US4, without FUNC or held trigs, LFO3 on
        for wave in (0x000, 0x600, 0x700, 0xa00, 0xb80):
            t.wave = wave
            check(t.tap(KEY_YES) == (0, 0), 'WAVE %#x: YES stays native' % wave)
        t.wave = 0xc00
        t.trigs = 1
        check(t.tap(KEY_YES) == (0, 0), 'held trigs: YES stays native')
        t.trigs = 0
        check(t.tap(KEY_YES, 2) == (0, 0), 'FUNC + YES stays native')
        t.poke('lfo3_feature_enabled', 0)
        check(t.tap(KEY_YES) == (0, 0), 'LFO3 off: YES stays native')
        t.poke('lfo3_feature_enabled', 1)
        t.poke('test_third', 0)
        check(t.tap(KEY_YES) == (0, 0), 'LFO1/LFO2 page: YES stays native')
        t.poke('test_third', 1)
        check(t.turn(1, 1) == 0, 'closed: encoders stay native')

        # US2: open, edit, NO puts it back
        before = t.shapes()
        check(t.tap(KEY_YES) == (1, 1), 'US2: YES opens the editor, its release is taken')
        check(t.turn(9, 1) == 0, 'LEVEL stays native')
        check(t.turn(1, 3) == 1 and t.turn(2, 5) == 1, 'A and B are taken')
        s = t.shapes()
        check(s[1][3] == point(level(before[1][3]) + 5) and s[1][:3] == before[1][:3] and s[1][4:] == before[1][4:],
              'B sets the level of point 4 only')
        check(t.word('lfo3_wave_half', 12) == ((s[1][16] * 256) << 16) & 0xffffffff, 'the latched value follows')
        for knob in (6, 7, 8):
            check(t.turn(knob, 4) == 1 and t.shapes() == s, 'knob %d is taken and changes nothing' % knob)
        t.turn(2, 100)
        check(t.shapes()[1][3] == 127, 'the level stops at 31')
        t.turn(3, 5)                                       # draw from point 4 to point 9 at that level
        s = t.shapes()
        check(s[1][4:9] == [127] * 5 and s[1][9:] == before[1][9:], 'C draws the level over the points it passes')
        t.turn(4, 1)
        check(t.shapes()[1] == s[1][-1:] + s[1][:-1], 'D turns the cycle by a point')
        for n in range(12):
            t.turn(5, 1)
            sh = t.shapes()[1]
            check(all(-127 <= p <= 127 for p in sh), 'preset %d in range' % n)
        t.turn(5, -100)
        check(t.shapes()[1] == bank[1], 'preset BANK is the bank shape')
        t.fills.clear()
        t.texts.clear()
        t.call('lfo3_editor_draw', (t.view, FAKE + 0x5000, 0))
        check(t.fills and all(20 <= x0 <= x1 <= 127 and 0 <= y0 <= y1 <= 53 for x0, y0, x1, y1 in t.fills),
              'drawing stays inside the page: %r' % [f for f in t.fills if not (20 <= f[0] <= f[2] <= 127 and 0 <= f[1] <= f[3] <= 53)][:3])
        check(len(t.texts) == 2 and all(len(x) <= 19 for _, x in t.texts), 'two texts that fit: %r' % t.texts)
        t.call('lfo3_editor_draw', (FAKE + 0x6000, FAKE + 0x5000, 0))
        check(len(t.texts) == 2, 'another view: nothing drawn')
        writes = t.writes
        check(t.tap(KEY_NO) == (1, 1), 'NO is taken')
        check(t.shapes() == before and t.writes == writes, 'NO puts the shape back and writes nothing')
        check(t.turn(2, 1) == 0, 'closed again: encoders native')

        # leaving any other way puts it back
        for how in ('key', 'func', 'page', 'wave', 'view'):
            t.tap(KEY_YES)
            t.turn(2, -7)
            check(t.shapes() != before, '%s: edited' % how)
            if how == 'key':
                check(t.key(KEY_UP) == 0, 'another key passes')
            elif how == 'func':
                check(t.key(KEY_YES, True, 2) == 0, 'FUNC + YES passes')
                t.key(KEY_YES, False, 2)
            elif how == 'page':
                t.poke('test_third', 0)
                t.call('lfo3_editor_tick')
                t.poke('test_third', 1)
            elif how == 'wave':
                t.wave = 0xd00
                check(t.turn(2, 1) == 0, 'another wave: the encoder passes')
                t.wave = 0xc00
            else:
                t.ui_ok = False
                t.call('lfo3_editor_tick')
                t.ui_ok = True
            check(t.shapes() == before, '%s puts the shape back' % how)
            check(t.turn(2, 1) == 0, '%s closes the editor' % how)

        # YES keeps all four shapes
        t.prefs = {}
        t.notes.clear()
        t.tap(KEY_YES)
        t.turn(1, -40)
        t.turn(2, 9)
        kept = t.shapes()
        check(t.tap(KEY_YES) == (1, 1), 'YES is taken')
        check(sorted(t.prefs) == [6, 7, 8] and t.prefs[6] + t.prefs[7] + t.prefs[8] == pack(kept),
              'YES writes the four shapes to keys 6..8')
        check(t.notes == ['US2 KEPT'], 'says so: %r' % t.notes)
        check(t.shapes() == kept and t.turn(2, 1) == 0, 'the shape stays, the editor closes')
        t.call('lfo3_user_load')
        check(t.shapes() == [[point(level(p)) for p in sh] for sh in kept], 'and comes back at the next start')
        t.pref_fail = True
        t.notes.clear()
        t.tap(KEY_YES)
        t.turn(2, 3)
        t.tap(KEY_YES)
        check(t.notes == ['US2 NOT SAVED'], 'a refused write says so: %r' % t.notes)
    if fails:
        print('%d checks failed' % fails)
        return 1
    print('PASS: shape editor: start, open, A..E, NO and leaving, YES and the preferences, drawing; no device access')
    return 0


if __name__ == '__main__':
    sys.exit(main())
