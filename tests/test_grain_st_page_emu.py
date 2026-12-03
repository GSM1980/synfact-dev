# SPDX-License-Identifier: GPL-2.0-or-later
"""SP GRAIN's SYN pages (mods/grain-st/page.c), executed in Unicorn on the
stock OS 1.42 MAIN image: the bank's own grain_draw/grain_idle with the
native fill routine. Fixture boundaries: the parameter values and locks
(40039160), the track (4001ff74), the page indicator (4003a1c2), the text
call (recorded, drawn by the test in the PNGs) and the UI API 10 (a waveform
cache entry, AUDIO's cursor record and display marks). Optional PNGs are
enlarged LCD captures. No device IO.

    python tests/test_grain_st_page_emu.py --stock "$SYNTAKT_STOCK" --bank <bank>.smz4 [--out <folder>]
"""
import argparse
import math
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader import formats  # noqa: E402
from elekloader.sdk import elf  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

BASE_ID = 0x1f9 + 9 * 32
API, HOOKS, WAVE, CURSOR, MARKS = 0x49000000, 0x4f001000, 0x49000800, 0x49000400, 0x49000600
PCM, FRAMES = 0x44100000, 96000
FONT = {
    '.': ['0', '0', '0', '0', '1'],
    'A': ['010', '101', '111', '101', '101'], 'C': ['011', '100', '100', '100', '011'],
    'D': ['110', '101', '101', '101', '110'], 'E': ['111', '100', '110', '100', '111'],
    'F': ['111', '100', '110', '100', '100'], 'G': ['011', '100', '101', '101', '011'],
    'H': ['101', '101', '111', '101', '101'], 'I': ['111', '010', '010', '010', '111'],
    'L': ['100', '100', '100', '100', '111'], 'M': ['101', '111', '111', '101', '101'],
    'N': ['110', '101', '101', '101', '101'], 'O': ['010', '101', '101', '101', '010'],
    'P': ['110', '101', '110', '100', '100'], 'R': ['110', '101', '110', '101', '101'],
    'S': ['011', '100', '010', '001', '110'], 'T': ['111', '010', '010', '010', '010'],
    'U': ['101', '101', '101', '101', '111'], 'V': ['101', '101', '101', '101', '010'],
    'W': ['101', '101', '111', '111', '101'], 'Y': ['101', '101', '010', '010', '010'],
    'Z': ['111', '001', '010', '100', '111'], 'K': ['101', '101', '110', '101', '101'],
    'B': ['110', '101', '110', '101', '110'], ' ': ['000'] * 5,
    '+': ['000', '010', '111', '010', '000'], '-': ['000', '000', '111', '000', '000'],
    '0': ['111', '101', '101', '101', '111'], '1': ['010', '110', '010', '010', '111'],
    '2': ['110', '001', '010', '100', '111'], '3': ['110', '001', '010', '001', '110'],
    '4': ['101', '101', '111', '001', '001'], '5': ['111', '100', '110', '001', '110'],
    '6': ['011', '100', '111', '101', '111'], '7': ['111', '001', '010', '010', '010'],
    '8': ['111', '101', '111', '101', '111'], '9': ['111', '101', '111', '001', '110']}


def wave_entry(stereo):
    """A waveform cache entry (machines.h st_machine_wave): 96 bins a channel."""
    lo, hi, lo_r, hi_r = [], [], [], []
    for b in range(96):
        env = 0.25 + 0.7 * abs(math.sin(b / 96 * 5.5)) * (1 - b / 140)
        env_r = 0.2 + 0.75 * abs(math.cos(b / 96 * 4.1)) * (1 - b / 160)
        lo.append(int(-env * 30000)); hi.append(int(env * 28000))
        lo_r.append(int(-env_r * 29000)); hi_r.append(int(env_r * 30000))
    return struct.pack('>3I96h96hI96h96h', 7, FRAMES, 1, *lo, *hi, 2 if stereo else 1, *lo_r, *hi_r)


def run(stock, bank, out):
    firmware, device, release = formats.load(stock)
    assert release.version == '1.42'
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    u.reg_write(UC_M68K_REG_SR, 0x2700)
    for at, n in [(0x40000000, 0x400000), (0x44000000, 0x1000000), (0x47000000, 0x100000),
                  (0x48000000, 0x20000), (0x49000000, 0x1000000), (0x4f000000, 0x10000)]:
        u.mem_map(at, n)
    u.mem_write(0x40000400, formats.main_image(firmware, device))
    raw = bank.read_bytes()
    n, rels = struct.unpack_from('>2I', raw, 52)
    image = bytearray(raw[80 + 4 * rels:80 + 4 * rels + n])
    for offset in struct.unpack_from('>%dI' % rels, raw, 80):
        struct.pack_into('>I', image, offset, struct.unpack_from('>I', image, offset)[0] + 0x47000000)
    u.mem_write(0x47000000, bytes(image))
    symbols = {s.name: 0x47000000 + s.value for s in elf.Elf.load(bank.with_suffix('.work') / 'main.elf').symbols if s.name}

    def w(at, *values):
        u.mem_write(at, struct.pack('>%dI' % len(values), *values))

    def read(at):
        return struct.unpack('>I', u.mem_read(at, 4))[0]

    def args(k):
        return struct.unpack('>%dI' % k, u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4 * k))

    state = dict(values={}, locked=set(), cursor=None, marks=None, wave=None, track=2, steps=0)
    texts = []

    def ret(value=0):
        u.reg_write(UC_M68K_REG_D0, value & 0xffffffff)
        if state.get('stub'):
            return                      # the fixture's API stubs are a real rts
        sp = u.reg_read(UC_M68K_REG_A7)
        u.reg_write(UC_M68K_REG_A7, sp + 4)
        u.reg_write(UC_M68K_REG_PC, read(sp))

    def hook(uc, at, size, _):
        state['steps'] += 1
        state['stub'] = HOOKS <= at < HOOKS + 64
        if at == 0x40039160:                                       # value and lock of a parameter
            view, pid, locked = args(3)
            index = pid - BASE_ID
            assert 0 <= index < 15 and index not in (6, 13), hex(pid)
            u.mem_write(locked, bytes((1 if index in state['locked'] else 0,)))
            ret(state['values'].get(index, 0))
        elif at == 0x4001ff74:
            ret(state['track'])
        elif at == 0x4003a1c2:                                     # the native page indicator
            view, ctx, pages, page, x = args(5)
            assert pages == 2 and page in (0, 1) and x == 7
            ret()
        elif at == 0x400f8bd0:                                     # text: recorded
            ctx, font, x, y, align, fmt, value = args(7)
            assert bytes(u.mem_read(fmt, 3)) == b'%s\x00' and font == 0x443db230
            data = bytearray()
            while u.mem_read(value + len(data), 1) != b'\x00':
                data.extend(u.mem_read(value + len(data), 1))
            texts.append((x - (1 << 32) if x >> 31 else x, y - (1 << 32) if y >> 31 else y, data.decode('ascii'), align))
            ret()
        elif at == HOOKS:                                          # wave(slot)
            slot, = args(1)
            if state['wave'] is None:
                ret(0)
            else:
                u.mem_write(WAVE, state['wave'])
                ret(WAVE)
        elif at == HOOKS + 4:                                      # wave_idle(slot, budget)
            ret()
        elif at == HOOKS + 8:                                      # cursor(track, slot)
            track, slot = args(2)
            c = state['cursor']
            if c is not None and track == state['track']:
                w(CURSOR, PCM, FRAMES, c, 1)
                ret(CURSOR)
            else:
                ret(0)
        elif at == HOOKS + 12:                                     # marks(track, slot)
            track, slot = args(2)
            m = state['marks']
            if m is not None and track == state['track']:
                w(MARKS, PCM, FRAMES)
                u.mem_write(MARKS + 8, struct.pack('>16H', *(m + [0] * (16 - len(m)))))
                ret(MARKS)
            else:
                ret(0)
    u.hook_add(UC_HOOK_CODE, hook)

    def call(fn, *values):
        sp = 0x4801f000 - 4 * (len(values) + 1)
        w(sp, 0x4f000000, *values)
        u.reg_write(UC_M68K_REG_A7, sp)
        try:
            u.emu_start(symbols.get(fn, fn), 0x4f000000, count=20000000)
        except Exception as error:
            pc = u.reg_read(UC_M68K_REG_PC)
            near = max((v, k) for k, v in symbols.items() if v <= pc) if pc >= 0x47000000 else (0, 'firmware')
            raise RuntimeError((fn, hex(pc), near[1], hex(pc - near[0]))) from error
        assert u.reg_read(UC_M68K_REG_PC) == 0x4f000000, hex(u.reg_read(UC_M68K_REG_PC))
        return u.reg_read(UC_M68K_REG_D0)

    # UI API 10: version, wave, wave_idle, sample_name, cursor, context, edit, clear,
    # bind_input, bind_codec, host, sample_channels, wavetable_level, sample_wavetable,
    # sample_read, marks.
    w(API, 10, HOOKS, HOOKS + 4, 0, HOOKS + 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, HOOKS + 12)
    for k in range(4):
        u.mem_write(HOOKS + 4 * k, b'\x4e\x71\x4e\x75')
    bitmap, pixels, view = 0x49001000, 0x49002000, 0x49003000
    machine = symbols['grain_machine']
    w(view, 0x401ca37c)
    w(view + 0x88, 0x14)
    w(view + 0x74, 0x49003800)
    w(view + 0x90, 0)
    widths = bytes(u.mem_read(0x402aa128, 256))

    def width(text):
        return sum(widths[ord(c)] + 1 for c in text) - 1

    def frame(page, name):
        texts.clear()
        u.mem_write(pixels, bytes(1024))
        call(0x400f72be, bitmap, 128, 64, pixels, 0)
        before = state['steps']
        call('grain_draw', API, machine, view, bitmap, page)
        steps = state['steps'] - before
        words = struct.unpack('>256I', u.mem_read(pixels, 1024))
        on = {(x, y) for x in range(128) for y in range(64) if words[2 * x + y // 32] & (1 << (31 - y % 32))}
        assert all(19 <= x <= 124 and y <= 51 for x, y in on), sorted(p for p in on if not (19 <= p[0] <= 124 and p[1] <= 51))[:8]
        for x, y, text, align in texts:
            left = x - width(text) // 2 if align == 2 else x
            assert 19 <= left and left + width(text) <= 124 and 0 <= y <= 46, (x, y, text)
        if out and name:
            out.mkdir(parents=True, exist_ok=True)
            shown = set(on)
            for x, y, text, align in texts:
                left = x - width(text) // 2 if align == 2 else x
                for ch in text:
                    for r, bits in enumerate(FONT.get(ch, ['111'] * 5)):
                        for c, bit in enumerate(bits):
                            if bit == '1':
                                shown ^= {(left + c, y + 4 - r)}
                    left += widths[ord(ch)] + 1
            rows = bytearray()
            for y in reversed(range(64)):
                row = bytearray(b'\0')
                for x in range(128):
                    lit = (x, y) in shown
                    edge = x < 19 or y > 51 or x > 124
                    row.extend((bytes((218, 240, 235)) if lit else bytes((44, 44, 52)) if edge else bytes((20, 26, 28))) * 5)
                rows.extend(row * 5)

            def chunk(kind, data):
                return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
            png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', 640, 320, 8, 2, 0, 0, 0))
            (out / name).write_bytes(png + chunk(b'IDAT', zlib.compress(bytes(rows))) + chunk(b'IEND', b''))
        return on, list(texts), steps

    def mark(at, pan):
        return 0x8000 | pan << 10 | at

    base = {0: 0x4000, 1: 0x4000, 2: 0x4000, 3: 0x0400, 4: 0x3000, 5: 0x4800, 14: 0x2000, 7: 0x5000,
            8: 0x0400, 9: 0x7f00, 10: 0x7f00, 11: 0x4000, 12: 0}
    results = {}

    def vals(changes):
        return {**base, **changes}
    # SYN 1, a stereo sample, the playhead at 40 % and five grains across L, centre and R.
    state.update(values=dict(base), wave=wave_entry(True), cursor=FRAMES * 2 // 5,
                 marks=[mark(380, 1), mark(420, 16), mark(400, 31), mark(470, 8), mark(330, 24)])
    on, t, steps = frame(0, 'syn1-stereo-grains.png')
    results['syn1 stereo'] = steps
    assert {s for _, _, s, _ in t} >= {'DENS', 'SIZE', 'POS', 'SCAN', 'SPRD', 'PAN', '0', '5'}, t
    head = 23 + (FRAMES * 2 // 5) * 99 // FRAMES
    assert (head, 6) in on and (head, 7) not in on and (head, 38) in on and (head, 41) not in on, 'dotted playhead'
    for at, pan in ((380, 1), (420, 16), (400, 31)):
        x, y = 23 + at * 99 // 1023, 33 - (pan - 1) * 18 // 30
        ring = {(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)} - {(x, y)}
        assert ring <= on and (x, y) not in on, ('grain square', at, pan)
    # A mono sample, no AUDIO record: the playhead at POS, no grains.
    state.update(wave=wave_entry(False), cursor=None, marks=None, values=vals({4: 0x7f00 // 4}))
    on, t, steps = frame(0, 'syn1-mono-pos.png')
    results['syn1 mono'] = steps
    x = 23 + (0x7f00 // 4) * 99 // 0x7f00
    assert (x, 6) in on and (x, 38) in on
    # Locks on DENS and POS, TUNE +12, another slot; an empty slot.
    state.update(locked={1, 4}, values=vals({0: 0x4c00, 3: 0x1f00}))
    frame(0, 'syn1-locks.png')
    state.update(locked=set(), wave=None)
    on, t, steps = frame(0, 'syn1-empty.png')
    assert 'NO SAMPLE' in {s for _, _, s, _ in t}
    # TUNE's box: whole semitones between dots only when exact, else hundredths
    # (tenths past 10 semitones), so that it shows what plays.
    for word, text, dots in ((0x4000, '0', True), (0x4700, '+7', True), (0x2800, '-24', True),
                             (0x4027, '+0.15', False), (0x46ba, '+6.72', False), (0x4001, '+0.01', False),
                             (0x3fd9, '-0.15', False), (0x2803, '-23.9', False), (0x4c01, '+12.1', False)):
        state.update(values=vals({0: word}))
        on, t, steps = frame(0, None)
        assert t[0][2] == text, ('TUNE box', hex(word), t[0][2])
        assert ((22, 46) in on) == dots, ('TUNE dots', hex(word))
    # SYN 2: the defaults (AMNT 4, DIR 100 %, FADE 127, SHAP 64, RAND), then the
    # other modes and windows.
    for name, values in (('syn2-defaults.png', {}),
                         ('syn2-sync-pluck.png', {8: 0x0700, 9: 0x3f80, 10: 0x7f00, 11: 0x0500, 12: 0x0100, 7: 0}),
                         ('syn2-osc-half.png', {8: 0x0100, 9: 0, 10: 0x3f80, 11: 0x7f00, 12: 0x0200}),
                         ('syn2-fade1.png', {10: 0x0100, 12: 0x0200})):
        state.update(values=vals(values), locked={9} if 'sync' in name else set())
        on, t, steps = frame(1, name)
        results[name] = steps
        mode = ('RAND', 'SYNC', 'OSC')[vals(values)[12] >> 8]
        assert {s for _, _, s, _ in t} == {'AMNT', 'DIR', 'FADE', 'SHAP', 'MODE', mode}, t
    # The window's top is flat at FADE 1 (its minimum).
    state.update(values=vals({10: 0x0100}), locked=set())
    on, _, _ = frame(1, 'syn2-fade1.png')
    assert all((x, 49) in on for x in range(72, 121)), 'FADE 1: a flat top'
    # AMNT's grains: the ones that can sound, AMNT, at most 4 with PAN above 0.
    squares = ((-5, 47), (4, 49), (-3, 42), (5, 43), (-6, 37), (3, 38), (-4, 32))
    for amnt, pan, want in ((7, 0, 7), (7, 0x5000, 4), (3, 0x5000, 3), (1, 0, 1)):
        state.update(values=vals({8: amnt << 8, 7: pan}), locked=set())
        on, t, steps = frame(1, None)
        shown = sum((31 + dx, dy) in on for dx, dy in squares)
        assert shown == want, ('SYN 2 grains', amnt, pan, shown)
    # Idle: a redraw when the grains move, at most every other call.
    state.update(values=dict(base), wave=wave_entry(True), cursor=FRAMES // 2, marks=[mark(500, 16)])
    w(view + 0x90, 0)
    call('grain_idle', API, machine, view, 0)
    assert not call('grain_idle', API, machine, view, 0), 'nothing moved'
    state['marks'] = [mark(510, 16)]
    first = call('grain_idle', API, machine, view, 0)
    state['marks'] = [mark(520, 16)]
    second = call('grain_idle', API, machine, view, 0)
    assert first and not second, (first, second)
    assert call('grain_idle', API, machine, view, 0), 'the held move is drawn'
    state['wave'] = wave_entry(False)
    return results


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', required=True, type=Path)
    p.add_argument('--bank', required=True, type=Path)
    p.add_argument('--out', type=Path)
    a = p.parse_args()
    results = run(a.stock, a.bank, a.out)
    print('PASS: SP GRAIN SYN pages in the content area (stereo with grains, mono at POS, locks, empty, TUNE exact or in hundredths; '
          'SYN 2 in every mode and window, its grains 7, or 4 with PAN), the dotted playhead, grain squares by balance, idle on moving grains;'
          ' instructions per draw', results)


if __name__ == '__main__':
    main()
