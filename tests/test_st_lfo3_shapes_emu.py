#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""LFO3 2.1's shapes compiled for the unit, run in Unicorn against stock MAIN.

shapes.c and shapes.s are built with the bank's compiler and flags, linked
at a fixed address and run on the ColdFire model with the stock OS 1.42 MAIN
image mapped (lfo3_shapes_init reads the stock wave tables from it):

- lfo3_shapes_init: entries 0..6 of the four tables are the stock ones,
  entries 7..14 call lfo3_wave_entry, and the latched values are the shapes'
  own (DK: fully ducked at both ends of the cycle);
- lfo3_wave_entry, called the way render.s calls a native wave (phase pushed,
  the engine's frame after it with word 5 at offset 44, wave in D3, the
  increment in D5), returns what lfo3_shape returns, and keeps D2..D7/A2..A6;
- the target build of lfo3_shape agrees exactly with the host build that
  tests/test_st_lfo3_shapes.py checks, over phases, waves, speeds and SLEW.

The renderer itself uses EMAC, which Unicorn does not run; it is unchanged
except for the four table addresses, the WAVE clamp and the DK phase reset.

    python tests/test_st_lfo3_shapes_emu.py --stock <Syntakt OS 1.42 .syx>

Needs m68k-elf-gcc (ELEKLOADER_CROSS/GCC_EXEC_PREFIX as for the bank), a host
C compiler and Unicorn. No device access.
"""
import argparse
import ctypes
import os
import pathlib
import random
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from elekloader import syx  # noqa: E402
from elekloader.devices import syntakt  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

LFO3 = ROOT / 'mods' / 'lfo3-st'
BASE, CODE, STACK, RETURN = 0x40000400, 0x47000000, 0x48010000, 0x4f000000
CYCLE = 0x5265c000
DUCK = -0x7fffffff & 0xffffffff


def toolchain():
    prefix = os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-')
    flags = None
    for value in vars(syntakt).values():
        tc = getattr(value, 'toolchain', None)
        if isinstance(tc, dict) and 'cflags' in tc:
            flags = tc['cflags']
            break
    assert flags, 'no Syntakt toolchain flags in elekloader/devices/syntakt.py'
    return prefix, flags


def build_target(tmp):
    prefix, cflags = toolchain()
    objs = []
    for src in ('shapes.c', 'shapes.s'):
        obj = pathlib.Path(tmp) / (src + '.o')
        tool = prefix + ('gcc' if src.endswith('.c') else 'as')
        flags = cflags if src.endswith('.c') else ['-mcpu=54415']
        subprocess.run([tool, *flags, *(['-c'] if src.endswith('.c') else []), '-o', str(obj), str(LFO3 / src)], check=True)
        objs.append(str(obj))
    elf = pathlib.Path(tmp) / 'shapes.elf'
    subprocess.run([prefix + 'ld', '-Ttext=%#x' % CODE, '-e', 'lfo3_shape', '-o', str(elf), *objs], check=True)
    out = subprocess.run([prefix + 'nm', str(elf)], check=True, capture_output=True, text=True).stdout
    symbols = {line.split()[2]: int(line.split()[0], 16) for line in out.splitlines() if len(line.split()) == 3}
    image = pathlib.Path(tmp) / 'shapes.bin'
    subprocess.run([prefix + 'objcopy', '-O', 'binary', str(elf), str(image)], check=True)
    return image.read_bytes(), symbols


def build_host(tmp):
    cc = shutil.which('cc') or shutil.which('gcc') or shutil.which('clang')
    lib = pathlib.Path(tmp) / 'host.so'
    stub = pathlib.Path(tmp) / 'entry.c'
    stub.write_text('void lfo3_wave_entry(void){}\n')
    subprocess.run([cc, '-O2', '-shared', '-fPIC', '-w', '-o', str(lib), str(LFO3 / 'shapes.c'), str(stub)], check=True)
    so = ctypes.CDLL(str(lib))
    so.lfo3_shape.restype = ctypes.c_int32
    so.lfo3_shape.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int32, ctypes.c_int32]
    return so


class Target:
    def __init__(self, main, code, symbols):
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.mem_map(0x40000000, (len(main) + 0x103ff) & ~0xffff)
        u.mem_write(BASE, main)
        u.mem_map(CODE, (len(code) + 0x20000) & ~0xffff)
        u.mem_write(CODE, code)
        u.mem_map(STACK - 0x10000, 0x20000)
        u.mem_map(RETURN, 0x1000)
        u.mem_write(RETURN, b'\x4e\x71' * 8)
        self.sym = symbols

    def call(self, at, args=(), regs=None, frame=b''):
        u = self.u
        sp = STACK - 0x100 - len(frame)
        u.mem_write(sp, frame)
        data = b''.join(struct.pack('>I', a & 0xffffffff) for a in args)
        sp -= len(data)
        u.mem_write(sp, data)
        sp -= 4
        u.mem_write(sp, struct.pack('>I', RETURN))
        keep = {}
        for i, r in enumerate((UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6,
                               UC_M68K_REG_D7, UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4, UC_M68K_REG_A5,
                               UC_M68K_REG_A6)):
            keep[r] = 0x13570000 + i
            u.reg_write(r, keep[r])
        for r, v in (regs or {}).items():
            keep[r] = v & 0xffffffff
            u.reg_write(r, keep[r])
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(at, RETURN, count=200000)
        assert u.reg_read(UC_M68K_REG_A7) == sp + 4, 'stack not balanced'
        for r, v in keep.items():
            assert u.reg_read(r) == v, 'callee-saved register changed'
        return u.reg_read(UC_M68K_REG_D0)

    def words(self, name, n):
        return list(struct.unpack('>%dI' % n, bytes(self.u.mem_read(self.sym[name], 4 * n))))


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--stock', type=pathlib.Path, required=True)
    p.add_argument('--cases', type=int, default=4000)
    a = p.parse_args()
    main_image = syx.Syx(a.stock.read_bytes()).section(3)
    fails = 0

    def check(ok, what):
        nonlocal fails
        if not ok:
            fails += 1
            print('FAIL:', what)

    with tempfile.TemporaryDirectory() as tmp:
        code, sym = build_target(tmp)
        host = build_host(tmp)
        t = Target(main_image, code, sym)

        def stock(addr, n):
            return list(struct.unpack('>%dI' % n, main_image[addr - BASE:addr - BASE + 4 * n]))

        t.call(sym['lfo3_shapes_init'])
        table, half = t.words('lfo3_wave_table', 15), t.words('lfo3_wave_half', 15)
        end, start = t.words('lfo3_wave_end', 15), t.words('lfo3_wave_start', 15)
        check(table[:7] == stock(0x40245b58, 7), 'waves 0..6 are the stock waves')
        check(half[:7] == stock(0x40245b04, 7) and end[:7] == stock(0x40245b20, 7) and start[:7] == stock(0x40245b3c, 7),
              'values 0..6 are the stock values')
        check(table[7:] == [sym['lfo3_wave_entry']] * 8, 'waves 7..14 call lfo3_wave_entry')
        check(end[7:11] == [DUCK] * 4 and start[7:11] == [DUCK] * 4, 'DK cycles end ducked both ways')
        for w in range(7, 15):
            check(half[w] == host.lfo3_shape(0x80000000, w, 1, 0) & 0xffffffff, 'half value of wave %d' % w)
            if w >= 11:
                check(end[w] == host.lfo3_shape(0xffffffff, w, 1, 0) & 0xffffffff
                      and start[w] == host.lfo3_shape(0, w, -1, 0) & 0xffffffff, 'end values of wave %d' % w)

        rng = random.Random(14)
        speeds = [CYCLE // n for n in (192000, 24000, 3000, 1500, 375, 125)]
        for case in range(a.cases):
            wave = 7 + case % 8
            inc = rng.choice(speeds) * rng.choice((1, -1))
            phase = rng.choice((0, 0xffffffff, 0x80000000, rng.getrandbits(32), 0xffffffff - rng.getrandbits(26)))
            word5 = rng.choice((0, 0x3f00, 0x7f00, rng.randrange(0, 0x7f01)))
            want = host.lfo3_shape(phase, wave, inc, word5) & 0xffffffff
            direct = t.call(sym['lfo3_shape'], (phase, wave, inc, word5))
            # as render.s: push the phase, the engine frame follows; D3 wave, D5 increment
            frame = bytearray(96)
            struct.pack_into('>i', frame, 44, word5)
            through = t.call(table[wave], (phase,), {UC_M68K_REG_D3: wave, UC_M68K_REG_D5: inc}, bytes(frame))
            if not (direct == want == through):
                check(False, 'wave %d phase %#x inc %d word5 %#x: host %#x target %#x entry %#x'
                      % (wave, phase, inc, word5, want, direct, through))
                if fails > 10:
                    break
    if fails:
        print('%d checks failed' % fails)
        return 1
    print('PASS: stock tables kept, waves 7..14 through lfo3_wave_entry; %d target cases equal the host model; '
          'no device access' % a.cases)
    return 0


if __name__ == '__main__':
    sys.exit(main())
