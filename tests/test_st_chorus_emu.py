"""The chorus in Unicorn: core 1.2's mixer-event stubs, and chorus-st's mono path.

A. mods/core-st/fx-send.s, assembled and linked alone, at each of its three
   sites: with no subscriber and with two, the registers, stack and EMAC
   state reaching the stock continuation equal the stock instructions' own.
   The track site fills the send table row by row and calls each subscriber
   once a block, at track 11, with the table (and the native mute bits).
B. chorus-st's real bank kernels against numeric oracles: the mono send mix
   (ramps, write-back), the decimator, the HPF and the two-tap delay.
C. The whole mono chorus against Synfact's V56 (compiled from its pinned
   sources in syntakt-work) fed the same signal on both sides: its modulation
   (now once a block) must follow V56's delay trajectory, and the wet must
   keep V56's level and shape. With WDTH 0 both sides are equal. Instruction
   counts are reported. Not bit-exact: the send is mono (chorus 0.2).

Run with the Unicorn build and toolchain from docs/SYNTAKT-BUILD.md:
  SYNTAKT_WORK=... "$PY" -B tests/test_st_chorus_emu.py \\
      --bank <bank with chorus-st> --digitone <Digitone OS 1.44 .syx> [--blocks 300]
SYNTAKT_WORK is optional: without it test C is reported as SKIPPED.
"""
import argparse
import re
import json
import math
import hashlib
import importlib.util
import os
import random
import struct
import subprocess
import sys
import tempfile
import types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT))
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import *                                         # noqa: E402
from elekloader import formats                                           # noqa: E402
from elekloader.sdk import elf                                           # noqa: E402
from elekloader.devices.syntakt import DEVICE                            # noqa: E402

# V56 is a build of Synfact's chorus (test C). It is an input the repository does not include;
# without that variable test C is skipped and says so (see docs/SETUP.md).
_SYNTAKT_WORK = os.environ.get('SYNTAKT_WORK')
V56 = Path(_SYNTAKT_WORK) / 'loader-v14r56-chorus-fast' if _SYNTAKT_WORK else None
PINNED = {
    'chorus_dsp.c': '01ee4296d042a16183e65881bd362559c39e459e228a752312c404165a26dd54',
    'chorus_mix.c': 'bc7fcc68ab102990acd5e9fe51fc757dcdc322215db7643b5b882436d91b8bee',
    'chorus_params.c': '82e5437fa719d494029227e795132f7c5a0d847fcf1be5150f693c9c45eadd08',
    'chorus24.h': '8dbd56689d2b9fb412979851e0d4abfdd889cfc0e351a50f0802042916f17eda',
    'chorus24_kernels.py': 'faa7bc23bd35456d9b5f8ba0ca0090ff62c9db92f9998c94c320f92f2f71d5f8',
    'chorus24_design.json': 'bf4d3cd8de472c789ebb56bca93228b8c154474797a04e904b10ef7498f692cf'}
BANK_BASE, V56_BASE, STUB_BASE = 0x46000000, 0x4a400000, 0x46000000
SRAM, STACK, RETURN, DATA = 0x80000000, 0x48010000, 0x4f000000, 0x49000000
FX_POINTER, KIT_POINTER, SEND_BUS, TRACK_BUS = 0x800030bc, 0x800030b8, 0x8000dbd0, 0x8000dad0
FX_RECORD, MIX_RECORDS = DATA, DATA + 0x1000
PREFIX = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
CFLAGS = DEVICE.toolchain['cflags']


def run(cmd):
    subprocess.run(cmd, check=True)


class Cpu:
    def __init__(self):
        self.uc = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, size in ((SRAM, 0x20000), (STACK - 0x10000, 0x20000), (RETURN, 0x1000), (DATA, 0x10000)):
            u.mem_map(at, size)
        u.mem_write(RETURN, b'\x4e\x71' * 8)
        self.count = 0
        u.hook_add(UC_HOOK_CODE, self._count)

    def _count(self, u, at, size, user):
        self.count += 1

    def map(self, at, data):
        self.uc.mem_map(at, (len(data) + 0x1ffff) & ~0xffff)
        self.uc.mem_write(at, data)

    def call(self, fn, *args):
        sp = STACK - 4 * len(args) - 4
        self.uc.mem_write(sp, struct.pack('>%dI' % (len(args) + 1), RETURN, *[a & 0xffffffff for a in args]))
        self.uc.reg_write(UC_M68K_REG_A7, sp)
        self.uc.emu_start(fn, RETURN, count=2000000)
        if self.uc.reg_read(UC_M68K_REG_PC) != RETURN:
            raise AssertionError('call to %x did not return' % fn)
        return self.uc.reg_read(UC_M68K_REG_D0)

    def write(self, at, words, fmt='i'):
        self.uc.mem_write(at, struct.pack('>%d%s' % (len(words), fmt), *words))

    def read(self, at, n, fmt='i'):
        return struct.unpack('>%d%s' % (n, fmt), bytes(self.uc.mem_read(at, n * struct.calcsize(fmt))))


# ---- A: the core's stubs -------------------------------------------------------------
STUB_LIST, SUB_A, SUB_B, TABLE = DATA + 0x8000, DATA + 0x8100, DATA + 0x8200, DATA + 0x9000
STOCK = {'track': (0x4008f418, 'ae000900ae810900', 0x4008f420),
         'delay': (0x4008f8a0, '4eb940096908', 0x40096908),
         'reverb': (0x4008f9ca, '4eb940096eb4', 0x40096eb4)}


def link_stubs(folder):
    obj, out = folder / 'fx-send.o', folder / 'fx-send.elf'
    run([PREFIX + 'as', *DEVICE.toolchain['asflags'], '-o', str(obj), str(ROOT / 'mods/core-st/fx-send.s')])
    run([PREFIX + 'ld', '--section-start=.run=0x%x' % STUB_BASE, '--section-start=.bss=0x%x' % TABLE,
         '-e', 'core_track_send',
         *['--defsym=ev_%s=0x%x' % (n, STUB_LIST) for n in ('track_send', 'delay_in', 'reverb_in')],
         '-o', str(out), str(obj)])
    e = elf.Elf.load(out)
    return bytes(e.section('.run').data), {s.name: s.value for s in e.symbols if s.name}


def stub_machine(code, kind):
    c = Cpu()
    c.map(STUB_BASE, code)
    c.uc.mem_map(0x40000000, 0x200000)
    at, stock, cont = STOCK[kind]
    c.uc.mem_write(at, bytes.fromhex(stock))
    for a in (cont, SUB_A, SUB_B):
        c.uc.mem_write(a, b'\x4e\x75')                      # rts
    return c


EMAC_SET = bytes.fromhex('a93c000000a0a1c4a3c4')     # MACSR=0xa0, clear ACC0/ACC1 (D4 scratch)
EMAC_GET = bytes.fromhex('a180a381a982')                 # D0=ACC0, D1=ACC1, D2=MACSR
SNIPPET = RETURN + 0x100


def snippet(c, code):
    c.uc.mem_write(SNIPPET, code)
    c.uc.emu_start(SNIPPET, SNIPPET + len(code), count=16)


def emac(c):
    """(ACC0, ACC1, MACSR), read without disturbing them."""
    snippet(c, EMAC_GET)
    return tuple(c.uc.reg_read(r) for r in (UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2))


def regs(c):
    names = [getattr(sys.modules['unicorn.m68k_const'], 'UC_M68K_REG_%s%d' % (r, i)) for r in 'DA' for i in range(8)]
    return [c.uc.reg_read(n) for n in names]


def stub_case(code, symbols, kind, subscribers, rnd, delay_context=True):
    """Stock bytes vs the stub (entered as the patched site would) -> same state at the continuation."""
    at, stock, cont = STOCK[kind]
    calls = []
    states = []
    values = [rnd.getrandbits(32) for _ in range(16)]
    values[3] = rnd.choice((11, rnd.randrange(12)))         # D3 track
    values[2] = 4 * values[3]                               # D2 = 4 x track
    values[11] = MIX_RECORDS + 142 * values[3]              # A3 mixer record
    values[14] = STACK - 0x400                              # A6 frame
    values[15] = STACK - 0x800                              # A7
    mute = rnd.getrandbits(32)
    args = [rnd.getrandbits(32) for _ in range(3)]
    for patched in (False, True):
        c = stub_machine(code, kind)
        c.write(STUB_LIST, subscribers + [0], 'I')
        if patched:
            for s in subscribers:
                c.uc.hook_add(UC_HOOK_CODE, lambda u, a, size, x: calls.append(
                    struct.unpack('>6I', bytes(u.mem_read(u.reg_read(UC_M68K_REG_A7), 24)))), begin=s, end=s)
        snippet(c, EMAC_SET)
        c.write(values[14] - 508, [mute], 'I')
        for i, v in enumerate(values):
            c.uc.reg_write(getattr(sys.modules['unicorn.m68k_const'], 'UC_M68K_REG_%s%d' % ('DA'[i // 8], i % 8)), v)
        c.write(values[15], args, 'I')
        if kind == 'track':
            entry = symbols['core_track_send'] if patched else at
        else:                                               # the site's JSR has pushed its return
            sp = values[15] - 4
            c.write(sp, [at + 6], 'I')
            c.uc.reg_write(UC_M68K_REG_A7, sp)
            entry = symbols['core_%s_in' % kind] if patched else int(stock[4:], 16)
            if not patched:
                c.uc.mem_write(entry, b'\x4e\x75')
        stop = cont if kind == 'track' else int(stock[4:], 16)
        c.uc.emu_start(entry, stop, count=10000)
        assert c.uc.reg_read(UC_M68K_REG_PC) == stop, (kind, patched)
        stack = bytes(c.uc.mem_read(values[15] - (0 if kind == 'track' else 4), 16))   # live words only
        state = regs(c) + [stack, emac(c)]
        states.append(state)
    a, b = states
    # D0/A0 are scratch at the delay/reverb calls (C calls follow); D1/A1 at all three
    # sites are dead or rewritten by the stock code before use, except D0/D1 at track.
    keep = [i for i in range(16) if (kind == 'track' and i not in (8, 9)) or i not in (0, 1, 8, 9)]
    for i in keep:
        assert a[i] == b[i], (kind, 'register %s%d' % ('DA'[i // 8], i % 8), hex(a[i]), hex(b[i]))
    assert a[16:] == b[16:], (kind, subscribers, a[16:], b[16:])
    if kind == 'track':
        if subscribers:                                     # the track's row, then the block's call
            row = struct.unpack('>4I', bytes(c.uc.mem_read(TABLE + 16 * values[3], 16)))
            assert row == (values[0], values[1], values[11], 0), row
        assert len(calls) == (len(subscribers) if values[3] == 11 else 0), calls
        for call in calls:
            assert call[1] == TABLE and struct.unpack('>I', bytes(c.uc.mem_read(TABLE + 192, 4)))[0] == mute
    else:
        assert len(calls) == len(subscribers)
        if kind == 'delay' and delay_context:
            assert all(call[1:3] == (values[10], mute) for call in calls)
    return dict(instructions_including_emac_fixture=c.count,track=values[3],subscribers=len(subscribers))


def test_stubs(folder, rnd):
    code, symbols = link_stubs(folder)
    n = 0
    for kind in STOCK:
        for subscribers in ([], [SUB_A], [SUB_A, SUB_B]):
            for _ in range(40):
                stub_case(code, symbols, kind, subscribers, rnd); n += 1
    print('A: fx-send.s, %d cases at 3 sites, 0/1/2 subscribers: PASS' % n)


# ---- B: chorus-st against V56 ---------------------------------------------------------
def load_bank(bank):
    raw = bank.read_bytes()
    size, nrel = struct.unpack_from('>2I', raw, 52)
    image = bytearray(raw[80 + 4 * nrel:80 + 4 * nrel + size])
    for off in struct.unpack_from('>%dI' % nrel, raw, 80):
        struct.pack_into('>I', image, off, struct.unpack_from('>I', image, off)[0] + BANK_BASE)
    e = elf.Elf.load(bank.parent / (bank.stem + '.work') / 'main.elf')
    return bytes(image), {s.name: s.value + BANK_BASE for s in e.symbols if s.name}


def build_v56(folder, digitone):
    for name, digest in PINNED.items():
        if hashlib.sha256((V56 / name).read_bytes()).hexdigest() != digest:
            raise SystemExit('V56 source changed: %s' % name)
    parsed, dev, rel = formats.load(digitone)
    if dev.key != 'digitone-mk1' or rel.version != '1.44':
        raise SystemExit('--digitone must be the Digitone OS 1.44')
    native = types.ModuleType('chorus_native')
    native.BASE, native.STATE_BEGIN, native.HPF = 0x40000400, 0x8000cbc8, 0x402344a4
    native.source = lambda: parsed.section(3)
    sys.modules['chorus_native'] = native
    spec = importlib.util.spec_from_file_location('chorus24_kernels_v56', V56 / 'chorus24_kernels.py')
    kernels = importlib.util.module_from_spec(spec); spec.loader.exec_module(kernels)
    work = folder / 'v56'; work.mkdir()
    for name in PINNED:
        (work / name).write_bytes((V56 / name).read_bytes())
    (work / 'native.s').write_text(kernels.assembly())
    objs = []
    for name in ('chorus_dsp.c', 'chorus_mix.c', 'chorus_params.c', 'native.s'):
        obj = work / (name + '.o'); objs.append(str(obj))
        if name.endswith('.c'):
            run([PREFIX + 'gcc', *CFLAGS, '-fno-jump-tables', '-fno-tree-switch-conversion', '-DCHORUS_SRAM=1',
                 '-I', str(work), '-c', str(work / name), '-o', str(obj)])
        else:
            run([PREFIX + 'as', *DEVICE.toolchain['asflags'], '-o', str(obj), str(work / name)])
    out = work / 'v56.elf'
    run([PREFIX + 'ld', '-Ttext=0x%x' % V56_BASE, '-e', 'chorus_dsp_render', '-o', str(out), *objs])
    run([PREFIX + 'objcopy', '-O', 'binary', str(out), str(work / 'v56.bin')])
    e = elf.Elf.load(out)
    return (work / 'v56.bin').read_bytes(), {s.name: s.value for s in e.symbols if s.name}


def settings_record(values):
    words = [0] * 71
    words[0] = 0x4332
    for slot, v in zip((0x1a, 0x24, 0x27, 0x29, 0x2a, 0x37, 0x46), values):
        words[slot] = 0x8000 | v
    return words


def clamp(x):
    return max(-2**31, min(2**31 - 1, x))


def wrap(x):
    return (x + 2**31) % 2**32 - 2**31


PCM = [0x80003d50 + 128 * k if k < 8 else 0x80003950 + 128 * (k - 8) for k in range(12)]
# MACSR = 0xa0 (saturating fractional, as ev_delay_in leaves it), all four accumulators clear.
EMAC_CLEAR = bytes.fromhex('a93c000000a07000a100a300a500a700')


def kernel(c, fn, state, **regs):
    """A kernel of hot.s/kernels.s: A6 = the state block, other inputs in registers."""
    snippet(c, EMAC_CLEAR)
    for name, value in regs.items():
        c.uc.reg_write(getattr(sys.modules['unicorn.m68k_const'], 'UC_M68K_REG_' + name.upper()), value & 0xffffffff)
    c.uc.reg_write(UC_M68K_REG_A6, state)
    return c.call(fn)


def bank_rate(bank):
    image, symbols = load_bank(bank)
    if 'chorus_sample_rate' not in symbols:
        return 24000
    return struct.unpack_from('>I', image, symbols['chorus_sample_rate'] - BANK_BASE)[0]


def test_delay(c, symbols, st, ring, out, frames, rnd):
    """Compare both delay paths and the interpolation oracle at either rate."""
    ring_size, mirror = (256, 48) if frames == 16 else (512, 64)
    rate_scale = frames // 16
    shift = frames.bit_length() - 1
    direct = symbols.get('chorus_delay_slow', symbols.get('chorus24_delay'))
    out2, positions = DATA + 0x3000, DATA + 0x4000
    worst = 0
    for case in range(120):
        samples = [rnd.randrange(-2**29, 2**29) for _ in range(ring_size)]
        c.write(ring, samples + samples[:mirror])
        w = frames * rnd.randrange(16)
        nodes = []
        for _ in range(2):
            lo, hi = 60 * rate_scale << 22, 240 * rate_scale << 22
            start = rnd.randrange(100 * rate_scale << 22, 200 * rate_scale << 22)
            limit = frames << 22
            delta = (rnd.randrange(-4*limit,4*limit) if case % 4 == 3 else
                     rnd.choice((rnd.randrange(-limit+frames,limit-frames),
                                 rnd.randrange(-2**22,2**22),limit-frames,-limit)))
            target = min(hi, max(lo, start + delta))
            nodes.extend([start, target])
        c.write(st + 200, nodes)
        c.write(st + 216, [w])
        kernel(c, symbols['chorus_k_delay'], st)
        actual = c.read(out, 2 * frames)
        c.write(positions, nodes)
        c.call(direct, out2, ring, positions, w)
        assert c.read(out2, 2 * frames) == actual, ('delay differs from slow path', case, nodes)
        for ch in range(2):
            pos, step = nodes[2 * ch], (nodes[2 * ch + 1] - nodes[2 * ch]) >> shift
            for frame in range(frames):
                pos += step
                index, frac = (w + frame - (pos >> 22)) % ring_size, (pos & 0x3fffff) / 2**22
                ref = clamp(round(2 * ((1 - frac) * samples[(index + 1) % ring_size] + frac * samples[index])))
                worst = max(worst, abs(actual[2 * frame + ch] - ref))
    assert worst <= 8, worst
    return worst


def test_kernels(bank, rnd):
    """chorus-st 1.2's kernels, called on the DDR state block (the SRAM copies are the same bytes)."""
    image, s = load_bank(bank)
    c = Cpu(); c.map(BANK_BASE, image)
    c.uc.mem_write(s['chorus_sync'], b'\x4e\x75')
    c.call(s['chorus_place']); c.call(s['chorus_dsp_reset'])
    st, ring, inp, up, wet = s['chorus_ddr_state'], s['chorus_ring'], s['chorus_in'], s['chorus_up'], s['chorus_wet']
    worst = {}
    # The mono send mix: the records from target/current gains (chorus_k_build), then the
    # stable or ramping kernel: dst = sat(-sum gain*x), gains stepping (t - c) >> 5 a sample.
    for case in range(60):
        n, ramp = rnd.randrange(1, 13), rnd.random() < 0.5
        tracks = sorted(rnd.sample(range(12), n))
        srcs = {k: [rnd.randrange(-2**31, 2**31) if case % 7 == 0 else rnd.randrange(-2**28, 2**28) for _ in range(32)]
                for k in tracks}
        target = [0] * 12; current = [0] * 12; mask = 0
        for k in tracks:
            target[k] = rnd.randrange(-2**31, 2**31)
            current[k] = target[k] - (rnd.randrange(-2**26, 2**26) if ramp else rnd.randrange(32))
            current[k] = wrap(current[k]); mask |= 1 << k
            c.write(PCM[k], srcs[k])
        c.write(st, target + current); c.write(st + 96, [mask, mask], 'I')
        kernel(c, s['chorus_k_build'], st, d7=mask)
        moving = c.read(st + 116, 1)[0] != 0                           # S_RAMP
        kernel(c, s['chorus_k_mixr' if moving else 'chorus_k_mixs'], st)
        got, expect = c.read(inp + 96, 32), []
        for i in range(32):
            acc = 0
            for k in tracks:
                step = (target[k] - current[k]) >> 5 if moving else 0
                acc -= wrap(current[k] + (i + 1) * step) * srcs[k][i]
            expect.append(clamp(acc >> 31))
        worst['mix'] = max(worst.get('mix', 0), max(abs(x - y) for x, y in zip(got, expect)))
        assert worst['mix'] <= n + 1, (case, n, moving, worst)
        assert list(c.read(st + 48, 12)) == target, 'current gains are not the targets'
        if any(((target[k] - current[k]) >> 5) for k in tracks) != moving:
            raise AssertionError('ramp flag')
        recs = c.read(st + 268, 42)                                    # S_REC: the pointers came back
        groups = (n + 3) // 4
        first = 4 * groups - n
        slots = [(g, j) for g in range(groups) for j in range(first if g == 0 else 0, 4)]
        for (g, j), k in zip(slots, tracks):
            assert recs[14 * g + 4 + j] & 0xffffffff == PCM[k], ('record pointer', g, j)
    # The decimator: y[j] = sum c_k x[2j - p_k] (Q30), into the ring at write_pos.
    positions = json.loads((ROOT / 'mods/chorus-st/design.json').read_text())['decimator']['positions']
    coeff = c.read(s['chorus24_decimator_coeffs'], 16)
    for case in range(40):
        x = ([rnd.randrange(-2**28, 2**28) for _ in range(56)] if case < 32 else
             [(-2**31 if (i + case) % 3 else 2**31 - 1) for i in range(56)])
        w = 16 * rnd.randrange(16)
        c.write(inp, x); c.write(st + 216, [w])
        kernel(c, s['chorus_k_dec'], st)
        expect = [clamp(round(sum(coeff[k] * x[24 + 2 * j - positions[k]] for k in range(16)) / 2**30))
                  for j in range(16)]
        worst['decimate'] = max(worst.get('decimate', 0), max(abs(a - b) for a, b in zip(c.read(ring + 4 * w, 16), expect)))
    assert worst['decimate'] <= 10, worst
    worst['delay'] = test_delay(c, s, st, ring, up + 64, 16, rnd)
    # The reconstructor: odd frames the halfband's eight taps, even frames a copy; fused,
    # each output returned at once (bus + g x wet, as chorus_k_ret on the wet).
    cu = c.read(s['chorus24_up_coeffs'], 8)
    bus = DATA + 0x5000
    for case in range(40):
        u = [rnd.randrange(-2**30, 2**30) if case % 5 else rnd.choice((-2**31, 2**31 - 1)) for _ in range(48)]
        c.write(up, u)
        kernel(c, s['chorus_k_up'], st, a1=0)
        got = c.read(wet, 64)
        for j in range(16):
            for ch in (0, 1):
                e = clamp(round(sum(cu[k] * u[2 * (8 + j - k) + ch] for k in range(8)) / 2**31))
                worst['upsample'] = max(worst.get('upsample', 0), abs(got[4 * j + ch] - e))
                assert got[4 * j + 2 + ch] == u[2 * (8 + j - 3) + ch], 'identity phase'
        g = rnd.randrange(-2**31, 2**31)
        b0 = [rnd.randrange(-2**31, 2**31) for _ in range(64)]
        c.write(bus, b0)
        kernel(c, s['chorus_k_ret'], st, a1=bus, d0=g)
        separate = c.read(bus, 64)
        for i in range(64):
            assert abs(separate[i] - clamp(b0[i] + ((g * got[i]) >> 31))) <= 1, 'stable return'
        c.write(bus, b0)
        kernel(c, s['chorus_k_up'], st, a1=bus, d0=g)
        assert c.read(bus, 64) == separate, ('fused return differs', case)
    assert worst['upsample'] <= 8, worst
    print('B: kernels against oracles, max error in Q31 units: %s; delay = 1.1\'s loop, '
          'fused return = wet + return: PASS' % worst)


def hot(c, s, fields):
    """Chorus hot-state words by chorus24_layout index (the position index - 2 words: previous delay)."""
    layout = c.read(s['chorus24_layout'], 11, 'I')
    base = c.read(s['chorus_ch'], 1, 'I')[0] if 'chorus_ch' in s else 0x80007340
    return {name: c.read(base + layout[index] + delta, count) for name, (index, delta, count) in fields.items()}


def test_chain(bank, digitone, folder, rnd, blocks):
    image, port = load_bank(bank)
    v56_image, v56 = build_v56(folder, digitone)
    fields = {'delay': (8, -8, 2)}
    report, cost = [], [0, 0]
    for values in ((0x7f00, 0x2000, 0, 0x7f00, 0, 0, 0x6400), (0x4000, 0x6000, 0x3000, 0x3000, 0, 0, 0x7f00),
                   (0x7f00, 0x7f00, 0x1000, 0, 0, 0, 0x6400), (0x2000, 0x1000, 0, 0x7f00, 0, 0, 0x6400)):
        a, b = Cpu(), Cpu()
        a.map(BANK_BASE, image); b.map(V56_BASE, v56_image)
        a.uc.mem_write(port['chorus_sync'], b'\x4e\x75')      # the emulator has no CACR
        assert a.call(port['chorus_place']) == 7              # state, kernels and per-block code in SRAM
        a.call(port['chorus_dsp_reset']); b.call(v56['chorus_dsp_reset'])
        record = settings_record(values)
        tracks = {t: (-rnd.randrange(2**29, 2**31), 0x7f00 if t < 4 else 0x3000) for t in range(6)}
        for c in (a, b):
            c.write(FX_RECORD, record, 'H'); c.write(FX_POINTER, [FX_RECORD], 'I'); c.write(KIT_POINTER, [0], 'I')
        wet, drift, phase = [[], []], 0.0, rnd.random()
        for block in range(blocks):
            pcm = [[int(2**27 * math.sin(2 * math.pi * (440 + 110 * t) * (32 * block + i) / 48000 + phase))
                    for i in range(32)] for t in range(12)]
            for c, s, is_port in ((a, port, True), (b, v56, False)):
                for t in range(12):
                    c.write(0x80003d50 + 128 * t if t < 8 else 0x80003950 + 128 * (t - 8), pcm[t])
                c.write(TRACK_BUS, [0] * 64)
                start = c.count
                if is_port:
                    rows = []
                    for t in range(12):
                        g, send = tracks.get(t, (0, 0))
                        c.write(MIX_RECORDS + 142 * t + 106, [send], 'H')
                        rows += [g & 0xffffffff, g & 0xffffffff, MIX_RECORDS + 142 * t, 0]
                    c.write(TABLE, rows + [0], 'I')
                    c.call(s['chorus_sends'], TABLE)
                else:
                    for t in range(12):
                        g, send = tracks.get(t, (0, 0))
                        c.call(s['chorus_track'], t, g, g, send, 0)
                c.call(s['chorus_before_delay']); c.call(s['chorus_before_reverb']); c.call(s['chorus_master_return'])
                cost[is_port] += c.count - start
                if block >= 60:
                    wet[is_port].append(c.read(TRACK_BUS, 64))
            if block >= 60:
                da, db = hot(a, port, fields)['delay'], hot(b, v56, fields)['delay']
                drift = max(drift, max(abs(x - y) for x, y in zip(da, db)) / 2**22)
        mono, ref = [v for blk in wet[1] for v in blk], [v for blk in wet[0] for v in blk]
        rms = lambda v: math.sqrt(sum(x * x for x in v) / len(v))
        ratio = 20 * math.log10(rms(mono) / rms(ref))
        corr = sum(x * y for x, y in zip(mono, ref)) / math.sqrt(sum(x * x for x in mono) * sum(y * y for y in ref))
        same = all(blk[0::2] == blk[1::2] for blk in wet[1]) if values[3] == 0 else None
        report.append((values, ratio, corr, drift, same))
    print('C: mono chorus against V56 fed L = R, %d blocks per setting:' % blocks)
    for values, ratio, corr, drift, same in report:
        print('   DPTH %3d SPD %3d HPF %3d WDTH %3d: level %+.2f dB, correlation %.3f, delay drift %.3f samples%s'
              % (values[0] >> 8, values[1] >> 8, values[2] >> 8, values[3] >> 8, ratio, corr, drift,
                 ', L = R' if same else ''))
    print('   instructions per block (6 sends, VOL): chorus-st %.0f, V56 %.0f'
          % (cost[1] / blocks / len(report), cost[0] / blocks / len(report)))
    for values, ratio, corr, drift, same in report:
        assert abs(ratio) < 1.0 and corr > 0.9 and drift < 0.5 and same in (None, True), (values, ratio, corr, drift)
    print('   PASS')


def test_span(bank):
    """hot.s's and kernels.s's spans, copied to SRAM, keep no PC-relative reference outside themselves."""
    e = elf.Elf.load(bank.parent / (bank.stem + '.work') / 'main.elf')
    s = {x.name: x.value for x in e.symbols if x.name}
    spans = {'hot.s': ('chorus_hot_c', 'chorus_hot_c_end'), 'kernels.s': ('chorus_hot_code', 'chorus_hot_code_end')}
    inside = lambda name: any(s[lo] <= s[name] < s[hi] for lo, hi in spans.values())
    for name in ('chorus_hot_sends', 'chorus_hot_before_delay', 'chorus_hot_before_reverb', 'chorus_hot_master_return'):
        assert s['chorus_hot_c'] <= s[name] < s['chorus_hot_c_end'], name
    for name in ('chorus_k_mixs', 'chorus_k_dec', 'chorus_k_delay', 'chorus_k_up', 'chorus_k_ret', 'chorus_k_mod'):
        assert inside(name), name + ' runs every active block: in an SRAM span'
    report = []
    for file, (begin, end) in spans.items():
        lo, hi = s[begin], s[end]
        dump = subprocess.run([PREFIX + 'objdump', '-d', '--start-address=%d' % lo, '--stop-address=%d' % hi,
                               str(bank.parent / (bank.stem + '.work') / 'main.elf')],
                              capture_output=True, text=True, check=True).stdout
        relative = 0
        for line in dump.splitlines():
            m = re.search(r'\t(j\w+|b\w+|lea|pea|move\w*)\s.*%pc@\(([0-9a-f]+)', line) or \
                re.search(r'\t(b\w+|bra\w*|jbsr)\s+([0-9a-f]+) <', line)
            if m:
                target = int(m.group(2), 16)
                relative += 1
                assert lo <= target < hi, (file, line)
        report.append('%s %d bytes, %d PC-relative references' % (file, hi - lo, relative))
    size = int(re.search(r'STATE_SIZE,(\d+)', (ROOT / 'mods/chorus-st/state.inc').read_text()).group(1))
    assert 0x800077c0 + size + s['chorus_hot_c_end'] - s['chorus_hot_c'] <= 0x80008000,         'the state and hot.s outgrew the first SRAM window'
    assert 0x8000fc20 + s['chorus_hot_code_end'] - s['chorus_hot_code'] <= 0x8000ff94, 'kernels.s outgrew the second'
    lfo3 = ''
    if 'lfo3_render' in s:                                  # a full bank: LFO3's kernel still fits before the chorus
        n = s['lfo3_render_end'] - s['lfo3_render']
        assert n <= 0x800077c0 - 0x80007340, 'LFO3 kernel %d bytes outgrew its SRAM window' % n
        lfo3 = ', LFO3 kernel %d of 1152 bytes' % n
    print('D: %s, all inside; both fit their SRAM windows%s: PASS' % ('; '.join(report), lfo3))


def test_reference(bank, reference, rnd, blocks, repeat=False):
    """The same arithmetic as a reference bank's chorus: bit-identical buses."""
    image, port = load_bank(bank)
    rimage, ref = load_bank(reference)
    a, b = Cpu(), Cpu()
    a.map(BANK_BASE, image); b.map(BANK_BASE, rimage)
    a.uc.mem_write(port['chorus_sync'], b'\x4e\x75'); b.uc.mem_write(ref['chorus_sync'], b'\x4e\x75')
    assert a.call(port['chorus_place']) == 7 and b.call(ref['chorus_place']) in (3, 7)   # test d: code in DDR; test e: in SRAM
    a.call(port['chorus_dsp_reset']); b.call(ref['chorus_dsp_reset'])
    if repeat:
        host, api, replacing = DATA + 0x3000, DATA + 0x3100, DATA + 0x3200
        a.write(host, [26], 'I')
        a.write(host + 132, [api], 'I')
        a.write(api, [0, replacing, 0], 'I')
        a.call(port['chorus_bind_main_output'], host)
    held_savings = []
    sends, gains, record, silent = [0] * 12, [0] * 12, None, 0
    for block in range(blocks):
        if block % 23 == 0:                                 # settings move: returns ramp
            record = settings_record([rnd.choice((0, 0x2000, 0x4000, 0x7f00, rnd.randrange(0x7f01))) for _ in range(7)])
        if block % 5 == 0:
            for k in range(12):
                sends[k] = rnd.choice((0, 0, 0x3000, 0x7f00, rnd.randrange(0x7f01)))
                gains[k] = rnd.randrange(-2**31, 0)
        if block % 97 == 0:
            silent = rnd.randrange(0, 90)                   # long silences put the chorus to sleep
        outputs, costs = [], []
        held = repeat and 16 <= block % 160 < 120
        if repeat:
            a.write(replacing, [int(held)], 'I')
            if block < 80:
                # VOL is initially the only return, including a moving gain.
                record = settings_record([0x7f00,0x2000,0,0x7000,0,0,0x6400 if block<40 else 0x3f00])
                sends[0], gains[0], silent = 0x7f00, -0x70000000, 0
        muted = rnd.getrandbits(12) if block % 41 == 0 else 0
        for c, s in ((a, port), (b, ref)):
            c.write(FX_RECORD, record, 'H'); c.write(FX_POINTER, [FX_RECORD], 'I'); c.write(KIT_POINTER, [0], 'I')
            pcm = random.Random(block)
            for k in range(12):
                c.write(0x80003d50 + 128 * k if k < 8 else 0x80003950 + 128 * (k - 8),
                        [0 if silent else pcm.randrange(-2**29, 2**29) for _ in range(32)])
            rows = []
            for k in range(12):
                c.write(MIX_RECORDS + 142 * k + 106, [sends[k]], 'H')
                rows += [gains[k] & 0xffffffff, (gains[k] >> 1) & 0xffffffff, MIX_RECORDS + 142 * k, 0]
            c.write(TABLE, rows + [muted], 'I')
            bus = random.Random(-block)
            c.write(SEND_BUS, [bus.randrange(-2**30, 2**30) for _ in range(64)])
            c.write(TRACK_BUS, [bus.randrange(-2**30, 2**30) for _ in range(64)])
            c.call(s['chorus_sends'], TABLE); c.call(s['chorus_before_delay'])
            d = c.read(SEND_BUS, 64); c.write(SEND_BUS, [bus.randrange(-2**30, 2**30) for _ in range(64)])
            c.call(s['chorus_before_reverb']); r = c.read(SEND_BUS, 64)
            previous = c.read(TRACK_BUS, 64)
            start = c.count
            c.call(s['chorus_master_return'])
            costs.append(c.count-start)
            vol = c.read(TRACK_BUS, 64)
            if held and c is a:
                assert vol==previous, ('VOL while replacing',block)
            outputs.append((d, r, vol))
        if held:
            assert outputs[0][:2]==outputs[1][:2], ('DEL/REV while replacing',block)
            assert a.read(port['chorus_up'],16)==b.read(ref['chorus_up'],16), ('history',block)
            assert a.read(port['chorus_ring'],304)==b.read(ref['chorus_ring'],304), ('ring',block)
            held_savings.append(costs[1]-costs[0])
            silent = max(0, silent - 1)
            continue
        if outputs[0] != outputs[1]:
            for k, name in enumerate(('delay bus', 'reverb bus', 'FX-track bus')):
                diff = [(i, x, y) for i, (x, y) in enumerate(zip(outputs[0][k], outputs[1][k])) if x != y]
                if diff:
                    print('  block %d %s: %d samples differ, first %s, max %d' % (block, name, len(diff), diff[0],
                          max(abs(x - y) for i, x, y in diff)))
        assert outputs[0] == outputs[1], 'block %d differs from the reference' % block
        silent = max(0, silent - 1)
    if repeat:
        assert max(held_savings)>300,held_savings
        print('F: Chorus VOL gate, %d held and %d live blocks. DEL, REV, ring, history and live VOL exact. '
              'Max VOL saving: %d instructions: PASS' % (len(held_savings),blocks-len(held_savings),max(held_savings)))
    else:
        print('E: per-block code in SRAM = reference bank, bit for bit, over %d blocks: PASS' % blocks)


def routed_blocks(bank, route, input_send, fx_send, delay_post=1, reverb_post=1,
                  delay_to_reverb=0, cross_sends=False, ddr=False, tracks=True,
                  channels=(True,True,True,True), playing_lock=False):
    image, symbols = load_bank(bank)
    c = Cpu()
    c.map(BANK_BASE, image)
    c.uc.mem_write(symbols['chorus_sync'], b'\x4e\x75')
    if ddr:
        c.write(0x80007ff0, [1])
        c.write(0x8000ff90, [1])
    assert c.call(symbols['chorus_place']) == (0 if ddr else 7)
    c.call(symbols['chorus_dsp_reset'])
    host, mixer = DATA+0x3000, DATA+0x4000
    direct_bus = 0x8000dfd0
    c.write(host, [28], 'I')
    c.call(symbols['chorus_bind_main_output'], host)
    c.write(mixer+0x6f2, [delay_to_reverb], 'H')
    c.write(mixer+0x6f6, [delay_post], 'H')
    c.write(mixer+0x708, [reverb_post, 0x7f00, 0, 0x4000], 'H')
    c.write(mixer+0x746, [0x4000, 0x7f00], 'H')
    record = settings_record([0x7f00, 0x2000, 0, 0x7000, 0x4000 if cross_sends else 0,
                              0x4000 if cross_sends else 0, 0x6400])
    if route or input_send or fx_send:
        record[0] = 0x8000 | route << 14 | fx_send << 7 | input_send
    c.write(FX_RECORD, record, 'H')
    if playing_lock:
        # The native FX record may change under a sequencer lock. The
        # active Kit retains the unlocked IN/FX gains and PRE/POST controls.
        kit = DATA+0x5000
        c.write(kit+0xdce, record, 'H')
        c.write(KIT_POINTER, [kit], 'I')
        record[0] = 0x4332
        c.write(FX_RECORD, record, 'H')
    c.write(FX_POINTER, [FX_RECORD], 'I')
    result = []
    for block in range(32):
        x = [int(math.sin((32*block+i)*0.17) * 2**27) for i in range(32)]
        y = [int(math.sin((32*block+i)*0.29) * 2**27) for i in range(32)]
        for active, at, signal in zip(channels, (0x80003b50,0x80003bd0,0x80003c50,0x80003cd0), (x,x,y,y)):
            c.write(at, signal if active else [0]*32)
        # Keep one existing track active in all cases to measure incremental
        # cost when the shared Chorus is already drawing CPU.
        c.write(0x80003d50, x)
        c.write(MIX_RECORDS+106, [0x6000 if tracks else 0], 'H')
        rows = [0xc0000000, 0xc0000000, MIX_RECORDS, 0]
        for track in range(1,12):
            rows.extend([0, 0, MIX_RECORDS+142*track, 0])
        c.write(TABLE, rows + [0xffe], 'I')
        for at in (SEND_BUS, TRACK_BUS, direct_bus):
            c.write(at, [0]*64)
        start = c.count
        c.call(symbols['chorus_sends'], TABLE)
        c.call(symbols['chorus_before_delay'], mixer, 0)
        delay = c.read(SEND_BUS, 64)
        c.write(SEND_BUS, [0]*64)
        c.call(symbols['chorus_before_reverb'])
        reverb = c.read(SEND_BUS, 64)
        c.call(symbols['chorus_master_return'])
        result.append((delay, reverb, c.read(TRACK_BUS, 64), c.read(direct_bus, 64), c.count-start))
    return result


def test_native_usb_mix(core, direct):
    """Run the exact stock USB sum. Its second input is ADC+256 (DIRECT),
    even though the source and destination arguments both name ADC."""
    data = core.read_bytes()
    base, page, combine = 0x40000400, 0x4008e000, 0x4008eef8
    c = Cpu()
    c.map(page, data[page-base:page-base+4096])
    adc_bus, direct_bus = 0x8000ded0, 0x8000dfd0
    adc = [(i-31)*993 for i in range(64)]
    c.write(adc_bus, adc)
    c.write(direct_bus, direct)
    c.write(DATA, [-2**31, -2**31])  # native unity, inverted
    c.write(DATA+8, [0, 0])
    snippet(c, EMAC_SET)
    c.call(combine, adc_bus, adc_bus, DATA, DATA+8)
    expected = tuple(min(2**31-1,max(-2**31,a+b)) for a,b in zip(adc,direct))
    assert c.read(adc_bus,64) == expected


def test_native_adc_to_main(core, bank):
    """Decode one physical lane, apply a Kit edit and render the codec pair.
    The actual analog block is represented by its independently fed ADC slots.
    """
    from test_st_chorus_ui_emu import Machine, init, kit, W, SP, INPUT_SEND, FX_SEND, CHORUS_ID

    m = Machine(core, bank)
    init(m)
    kit(m)
    mixer, frame, packed, codec = W+0x8000, W+0x9000, W+0xa000, W+0xb000
    m.u.mem_write(m.sym['chorus_sync'], b'\x4e\x75')
    m.call('chorus_place')
    m.call('chorus_bind_main_output', m.cs['core:core_machine_host_api'])
    for offset in (0x70e,0x746):
        m.u.mem_write(mixer+offset, struct.pack('>H',0x4000))
    m.w(m.cs['core:core_delay_in_table']+2, W+0x6100)
    m.w(W+0x6100, m.sym['chorus_before_delay'])
    m.u.mem_write(0x40096908, b'\x4e\x75')  # native delay processor is outside this signal path
    m.u.mem_write(W+0x6400, bytes.fromhex('a93c000000a0a1c0a3c04e75'))
    m.w(W+0x6500, 0)  # mute the other native mixer sources in the codec loop
    assert m.call('chorus_route_pre') == 0
    m.call(0x4000da32,W,CHORUS_ID+6,0x7f00,0,0)
    for slot, pid in ((18,INPUT_SEND), (19,INPUT_SEND), (14,FX_SEND), (15,FX_SEND)):
        m.call('chorus_dsp_reset')
        m.call(0x4000da32,W,INPUT_SEND,0 if pid==FX_SEND else 0x7f00,0,0)
        m.call(0x4000da32,W,FX_SEND,0 if pid==INPUT_SEND else 0x7f00,0,0)
        for block in range(32):
            pcm = [0]*640
            for i in range(32):
                pcm[i*20+slot] = int(math.sin((32*block+i)*0.17) * 2**27)
            m.u.mem_write(packed, struct.pack('>640i',*pcm))
            m.call(0x4008ee86,0x80003950,packed)  # codec lanes to native ADC planes
            m.u.mem_write(0x8000dfd0, bytes(256))
            m.u.reg_write(UC_M68K_REG_A2,mixer)
            m.u.reg_write(UC_M68K_REG_A6,frame)
            m.u.reg_write(UC_M68K_REG_A7,SP)
            m.u.emu_start(0x4008f8a0,0x4008f8a6,count=30000)
            assert m.u.reg_read(UC_M68K_REG_PC)==0x4008f8a6
            assert m.u.reg_read(UC_M68K_REG_A7)==SP
            m.call('chorus_before_reverb')
            m.call('chorus_master_return')
        wet = struct.unpack('>64i',m.read(0x8000dfd0,256))
        assert max(map(abs,wet)) > 2**23, (slot,pid)
        m.u.mem_write(codec,bytes(1024))
        m.call(W+0x6400)
        m.u.reg_write(UC_M68K_REG_D3,codec)
        m.u.reg_write(UC_M68K_REG_D4,0)
        m.u.reg_write(UC_M68K_REG_D5,0x80000000)
        m.u.reg_write(UC_M68K_REG_D0,W+0x6500)
        m.u.reg_write(UC_M68K_REG_A3,W+0x9800)
        m.u.emu_start(0x4008fd9a,0x4008fde2,count=10000)
        assert m.u.reg_read(UC_M68K_REG_PC)==0x4008fde2
        words=struct.unpack('>256i',m.read(codec,1024))
        assert [words[i*8+j] for i in range(32) for j in (5,3)] == [(-x)>>8 for x in wet], slot
    print('   Native ADC decoder, DELAY_IN bridge and physical MAIN codec words: PASS (four isolated inputs)')


def test_native_delay_reverb_sends(core, bank):
    """Check the native send busses with ADC planes and the real Chorus subscriber.
    Stub the effects after sampling their inputs to keep their tails independent.
    """
    from test_st_chorus_ui_emu import Machine, init, kit, W, SP, RET, INPUT_SEND, FX_SEND

    m = Machine(core, bank)
    init(m)
    kit(m)
    m.u.mem_map(0xfc045000,0x1000)
    for at in (0x40096908,0x4009748c,m.sym['chorus_sync']):
        m.u.mem_write(at,b'\x4e\x75')
    m.call('chorus_place')
    m.call('chorus_bind_main_output',m.cs['core:core_machine_host_api'])
    for name in ('track_send','delay_in','reverb_in'):
        m.w(m.cs['core:core_'+name+'_table']+2,W+0x4400)
    m.w(W+0x4400,m.sym['chorus_before_delay'])
    m.w(m.cs['core:core_track_send_table']+2,W+0x4410)
    m.w(m.cs['core:core_reverb_in_table']+2,W+0x4410)
    m.u.mem_write(W+0x4200,bytes.fromhex('a93c000000a04ef94008f242'))  # MACSR, native mixer
    m.u.mem_write(0x454e4c18,struct.pack('>16I',*[0x7fffffff]*16))  # native unity ADC gains
    assert m.call('chorus_route_pre') == 0
    mixer = W+0x5000
    controls = {0x18:0x7f00, 0x6f6:1, 0x708:1, 0x70a:0x6800, 0x70e:0x4000,
                0x710:0x7f00, 0x714:0x7f00, 0x742:0x7f00, 0x744:0x7f00,
                0x746:0x4000, 0x748:0x6800}
    delay = ()
    def capture(u,pc,size,user):
        nonlocal delay
        delay = struct.unpack('>64i',m.read(SEND_BUS,256))
    m.u.hook_add(UC_HOOK_CODE,capture,begin=0x40096908,end=0x40096908)

    def send_buses(pcm, route, chorus_send, overrides):
        m.call('chorus_dsp_reset')
        m.call(0x4000da32,W,INPUT_SEND,chorus_send,0,0)
        m.call(0x4000da32,W,FX_SEND,chorus_send,0,0)
        m.u.mem_write(mixer,bytes(0x800))
        for off,raw in (controls | {0x71a:route} | overrides).items():
            m.u.mem_write(mixer+off,struct.pack('>H',raw))
        m.u.mem_write(0x80006220,bytes(0x200))
        m.u.mem_write(0x80003950,bytes(0x800))
        m.u.mem_write(pcm,struct.pack('>32i',*[2**25]*32))
        for _ in range(3):
            m.u.mem_write(0x8000dad0,bytes(0x800))
            m.u.reg_write(UC_M68K_REG_SR,0x2700)
            m.u.reg_write(UC_M68K_REG_A7,SP)
            m.u.mem_write(SP,struct.pack('>4I',RET,0,0,mixer))
            m.u.emu_start(W+0x4200,0x4008f9ca,count=40000)
            assert m.u.reg_read(UC_M68K_REG_PC)==0x4008f9ca
        return delay,struct.unpack('>64i',m.read(SEND_BUS,256))

    for pcm,route in ((0x80003b50,0),(0x80003bd0,0),(0x80003c50,1),(0x80003cd0,1)):
        nominal=send_buses(pcm,route,0,{})
        assert all(any(bus) for bus in nominal)
        assert send_buses(pcm,route,0x7f00,{}) == nominal
        faders=(0x18,0x748) if route else (0x70a,)
        for fader in faders:
            assert not any(any(bus) for bus in send_buses(pcm,route,0x7f00,{fader:0}))
            assert m.word(m.sym['chorus_input_live']) == 1
        if route:
            assert tuple(map(any,send_buses(pcm,route,0,{0x6f6:0}))) == (False,True)
            assert tuple(map(any,send_buses(pcm,route,0,{0x708:0}))) == (True,False)
    print('   Native IN/FX ADC DEL and REV busses preserve faders and PRE protection with Chorus: PASS')


def test_native_48(bank, rnd):
    image, s = load_bank(bank)
    c = Cpu()
    c.map(BANK_BASE, image)
    c.uc.mem_write(s['chorus_sync'], b'\x4e\x75')
    assert c.call(s['chorus_place']) == 7
    c.call(s['chorus_dsp_reset'])
    st, ring = c.read(s['chorus_ch'], 1, 'I')[0], s['chorus_ring']
    inp = c.read(s['chorus_samples_in'], 1, 'I')[0]
    wet = c.read(s['chorus_samples_wet'], 1, 'I')[0]
    assert 0x800077c0 <= inp < wet == inp + 128 <= 0x80007f00
    assert c.read(s['chorus_ring_words'], 1, 'I') == (576,)
    error = test_delay(c, s, st, ring, wet, 32, rnd)
    c.call(s['chorus_dsp_reset'])
    # With one source and an empty ring, the first HPF block directly
    # matches the donor's 48 kHz one-pole recurrence, without a FIR stage.
    coefficients = (ROOT / 'mods/chorus-st/imported/hpf.bin').read_bytes()
    position = 51
    a = struct.unpack_from('>i', coefficients, 4 * position)[0]
    c.write(FX_POINTER, [FX_RECORD], 'I')
    c.write(FX_RECORD, settings_record([0x7f00, 0x2000, position << 8, 0x7f00, 0, 0, 0x6400]), 'H')
    c.write(s['chorus_input_live'], [1])
    signal = [rnd.randrange(-2**26, 2**26) for _ in range(32)]
    c.write(s['chorus_adc_input'], signal)
    c.write(st + 104, [0])       # The ADC send has woken the chorus.
    before_delay = c.read(s['chorus_e'] + 4, 1, 'I')[0]
    c.call(before_delay)
    assert c.read(st + 156, 1) == (a,)
    assert c.read(st + 216, 1) == (32,)
    x_prev = y_prev = 0
    weight = (a >> 1) + (1 << 30)
    for x, actual in zip(signal, c.read(ring,32)):
        ref = ((x - x_prev)*weight + y_prev*a) >> 31
        assert abs(actual-ref) <= 3, (x,actual,ref)
        x_prev,y_prev = x,actual
    c.write(s['chorus_input_live'], [0])
    reverb, master = c.read(s['chorus_e'] + 8, 2, 'I')
    for _ in range(192):
        c.call(before_delay)
        c.call(reverb)
        c.call(master)
    assert c.read(st+104,1) == (1,), 'the 48 kHz tail must sleep'
    # Both the digital track mix and the ADC-only path are exact with
    # either SRAM placement or DDR fallback.
    for tracks in (True,False):
        fast = routed_blocks(bank,1,96,96,cross_sends=True,tracks=tracks)
        fallback = routed_blocks(bank,1,96,96,cross_sends=True,ddr=True,tracks=tracks)
        assert [x[:4] for x in fast] == [x[:4] for x in fallback]
        assert any(fast[-1][3])
    print(f'B: 48 kHz tap oracle within {error} Q31 LSB, native HPF, tails, ADC-only path and SRAM/DDR exact: PASS')


def test_routes(bank, reference, core=None):
    legacy = routed_blocks(bank, 0, 0, 0)
    external = routed_blocks(bank, 0, 96, 0)
    fx_pre = routed_blocks(bank, 0, 0, 96)
    post = routed_blocks(bank, 1, 0, 0)
    fx_post = routed_blocks(bank, 1, 0, 96)
    both = routed_blocks(bank, 1, 96, 96)
    assert [b[:4] for b in legacy] == [b[:4] for b in fx_pre]
    assert external[-1][2] != legacy[-1][2]
    assert fx_post[-1][3] != post[-1][3] and both[-1][3] != fx_post[-1][3]
    assert not any(both[-1][2]) and any(both[-1][3])
    assert [b[2] for b in legacy] == [b[3] for b in post]
    if 'chorus_kit_routing' in load_bank(bank)[1]:
        for ch in range(4):
            ext, fx = (127,0) if ch < 2 else (0,127)
            channels = tuple(i == ch for i in range(4))
            pre = routed_blocks(bank, 0, ext, fx, tracks=False, channels=channels, playing_lock=True)
            after = routed_blocks(bank, 1, ext, fx, tracks=False, channels=channels, playing_lock=True)
            assert any(pre[-1][2]) == (ch < 2) and not any(pre[-1][3])
            assert any(after[-1][3]) and not any(after[-1][2])
            unlocked = routed_blocks(bank, 1, ext, fx, tracks=False, channels=channels)
            assert [b[:4] for b in after] == [b[:4] for b in unlocked]
        print('   Each ADC lane reaches Chorus by itself, including with a separate native FX lock record: PASS')
    if core:
        test_native_usb_mix(core,both[-1][3])
        print('   Native USB mix adds the same direct return exactly once: PASS')
        if 'chorus_kit_routing' in load_bank(bank)[1]:
            test_native_adc_to_main(core,bank)
            test_native_delay_reverb_sends(core,bank)
    else:
        print('   Native USB sum SKIPPED: supply --core main.bin')
    for dp, rp, dtr, expected in ((1,1,1,(True,True)), (0,1,0,(False,True)),
                                    (1,0,0,(True,False)), (1,0,1,(False,False))):
        rendered = routed_blocks(bank, 1, 0, 96, dp, rp, dtr, cross_sends=True)
        assert tuple(any(bus) for bus in rendered[-1][:2]) == expected
    print('G: IN L/R, FX ADC, PRE gate, destination switch and direct/transitive feedback gates: PASS')
    if reference and bank_rate(reference) == bank_rate(bank):
        for tracks in (True,False):
            current = both if tracks else routed_blocks(bank,1,96,96,tracks=False)
            prior = routed_blocks(reference,1,96,96,tracks=tracks)
            assert [b[:4] for b in current] == [b[:4] for b in prior]
        print('   The new ADC merge matches the previous bank with and without track sends')
    old = routed_blocks(reference, 0, 0, 0) if reference else legacy
    def mean(blocks):
        return sum(b[4] for b in blocks[-8:])/8
    assert abs(mean(post)-mean(legacy))<=8, 'POST alone should only switch the destination'
    print('   Chorus instructions per 32 frames with one existing track send. '
          'Reference %.0f, PRE+0 %.0f, IN %.0f, POST+0 %.0f, POST+FX %.0f, POST+both %.0f.'
          % tuple(mean(b) for b in (old, legacy, external, post, fx_post, both)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--bank', type=Path, required=True)
    p.add_argument('--digitone', type=Path, required=True)
    p.add_argument('--blocks', type=int, default=300)
    p.add_argument('--reference', type=Path, help='a bank with the same arithmetic (chorus test d)')
    p.add_argument('--core', type=Path, help='linked main.bin for the native USB sum test')
    a = p.parse_args()
    rnd = random.Random(56)
    native_48 = bank_rate(a.bank) == 48000
    with tempfile.TemporaryDirectory() as tmp:
        test_stubs(Path(tmp), rnd)
        if native_48:
            test_native_48(a.bank, rnd)
        else:
            test_kernels(a.bank, rnd)
        chain_ran = not native_48 and V56 is not None and V56.is_dir()
        if chain_ran:
            test_chain(a.bank, a.digitone, Path(tmp), rnd, a.blocks)
        test_span(a.bank)
        if 'chorus_adc_mix' in load_bank(a.bank)[1]:
            core = a.core or a.bank.with_name('main.bin')
            test_routes(a.bank, a.reference, core if core.exists() else None)
        if a.reference and not native_48:
            test_reference(a.bank, a.reference, rnd, 4 * a.blocks)
            if 'chorus_bind_main_output' in load_bank(a.bank)[1]:
                test_reference(a.bank, a.reference, rnd, 4 * a.blocks, repeat=True)
    if chain_ran or native_48:
        print('ALL PASS; no device access')
    else:
        print('PASS (A, B, D); C SKIPPED: set SYNTAKT_WORK to the folder with loader-v14r56-chorus-fast; no device access')


if __name__ == '__main__':
    main()
