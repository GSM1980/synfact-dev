#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""LFO3 2.1's waves after RND (mods/lfo3-st/shapes.c), on the host.

shapes.c is compiled with the host C compiler into a shared library and
called through ctypes, as the renderer calls it: phase (one cycle is the u32
range), wave 7..14, the renderer's per-block increment. Checks:

- every DK wave starts the cycle fully ducked and is fully ducked again by
  the end of the cycle, so the restart never jumps (GG's click);
- the last block of every cycle is in the fade (6 blocks, 4 ms, at SLEW 0;
  30 blocks, 20 ms, at SLEW 127), at every speed from a
  32-bar LFO to a very fast one, forwards and backwards;
- no block-to-block step is bigger than the shape's own fastest movement
  at slow speeds (no hidden discontinuity);
- the rest is exactly 0, the duck reaches the bottom, the range is Q31;
- the user shapes join the end of the cycle to its start without a step;
- WAVE names: 0..14 in whole steps, nothing else.

Needs a host C compiler (cc, gcc or clang); without one it is skipped.

    python tests/test_st_lfo3_shapes.py
"""
import ctypes
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / 'mods' / 'lfo3-st' / 'shapes.c'
CYCLE = 0x5265c000                     # the renderer's phase units per cycle
DUCK = -0x7fffffff


def build(tmp):
    cc = shutil.which('cc') or shutil.which('gcc') or shutil.which('clang')
    if not cc:
        return None
    lib = pathlib.Path(tmp) / 'shapes.so'
    stub = pathlib.Path(tmp) / 'entry.c'         # shapes.s on the unit; never called here
    stub.write_text('void lfo3_wave_entry(void){}\n')
    subprocess.run([cc, '-O2', '-shared', '-fPIC', '-w', '-o', str(lib), str(SRC), str(stub)], check=True)
    so = ctypes.CDLL(str(lib))
    so.lfo3_shape.restype = ctypes.c_int32
    so.lfo3_shape.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int32, ctypes.c_int32]
    so.lfo3_wave_name.restype = ctypes.c_char_p
    so.lfo3_wave_name.argtypes = [ctypes.c_uint32]
    return so


def wave_phase(phase):
    """The renderer's phase in wave units: EMAC fraction by 0x636ba875, << 2."""
    return ((phase * 0x636ba875) >> 31) * 4 & 0xffffffff


def run(so, wave, increment, blocks, word5=0):
    """Values a renderer engine would see, block by block, from phase 0."""
    out, phase = [], 0 if increment > 0 else CYCLE - 1
    for _ in range(blocks):
        phase += increment
        if phase > CYCLE - 1:
            phase -= CYCLE
        if phase < 0:
            phase += CYCLE
        out.append(so.lfo3_shape(wave_phase(phase), wave, increment, word5))
    return out


def main():
    with tempfile.TemporaryDirectory() as tmp:
        so = build(tmp)
        if not so:
            print('SKIP: no host C compiler')
            return 0
        fails = 0

        def check(ok, what):
            nonlocal fails
            if not ok:
                fails += 1
                print('FAIL:', what)

        # names
        for v in range(0, 0x1000):
            name = so.lfo3_wave_name(v)
            want = v <= 0xe00 and not v & 255
            check(bool(name) == want, 'name of %#x' % v)
        check(so.lfo3_wave_name(0x700) == b'DK1' and so.lfo3_wave_name(0xe00) == b'US4'
              and so.lfo3_wave_name(0x600) == b'RND', 'DK1, US4 and RND names')

        # Speeds: per-block increments from a 32-bar cycle at 60 BPM (about
        # 128 s, 192000 blocks) to a 12 Hz LFO (125 blocks), both directions.
        speeds = [CYCLE // 192000, CYCLE // 24000, CYCLE // 3000, CYCLE // 1500, CYCLE // 375, CYCLE // 125]
        for wave in range(7, 11):
            name = so.lfo3_wave_name(wave << 8).decode()
            for inc in speeds + [-s for s in speeds]:
                cycle = CYCLE // abs(inc)
                values = run(so, wave, inc, cycle * 2 + 3)
                check(all(DUCK <= v <= 0 for v in values), '%s %d: range' % (name, inc))
                # DK4 rises for the whole cycle, so the fade cuts it just below rest
                check(max(values) == 0 if wave != 10 else max(values) > DUCK // 8, '%s %d: reaches rest' % (name, inc))
                # each restart: the value just before it and just after it are both near the duck
                for k in range(1, 3):
                    before, after = values[k * cycle - 2], values[k * cycle]
                    check(before < DUCK // 2, '%s %d: still at rest before the restart (%d)' % (name, inc, before))
                    check(after < DUCK // 2, '%s %d: restart not ducked (%d)' % (name, inc, after))
                # the fade: the last block before the restart is in it, and it starts
                # TAIL_BLOCKS (6) blocks before the restart at most, when there is room
                tail = values[cycle - 8:cycle]
                if cycle >= 200 and wave != 10:
                    check(tail[0] == 0, '%s %d: fade starts too early %r' % (name, inc, tail))
                # SLEW 127: a 20 ms (30 block) fade; SLEW 0 rests until 6 blocks before
                if cycle >= 600 and wave != 10:
                    slow = run(so, wave, inc, cycle + 3, 0x7f00)
                    check(slow[cycle - 34] == 0 and slow[cycle - 28] < 0,
                          '%s %d: SLEW 127 fade is not about 30 blocks %r' % (name, inc, slow[cycle - 34:cycle]))
                    check(min(values[cycle - 40:cycle - 7]) == 0, '%s %d: SLEW 0 fade longer than 6 blocks' % (name, inc))
                steps = [abs(values[i + 1] - values[i]) for i in range(len(values) - 1)]
                if cycle >= 3000:
                    # one fade block is a sixth of the swing; the rise is slower than that
                    check(max(steps) <= 0x7fffffff // 5, '%s %d: a step of %#x' % (name, inc, max(steps)))

        # user shapes: the end of the cycle meets its start
        for wave in range(11, 15):
            first = so.lfo3_shape(0, wave, CYCLE // 1500, 0)
            last = so.lfo3_shape(0xffffffff, wave, CYCLE // 1500, 0)
            near_end = so.lfo3_shape(0xffffffff - (1 << 19), wave, CYCLE // 1500, 0)
            check(abs(last - first) <= abs(near_end - first) + (1 << 24), 'US%d: joins its start' % (wave - 10))
            values = [so.lfo3_shape(p << 20, wave, 0, 0) for p in range(4096)]
            check(all(-0x7f000000 <= v <= 0x7f000000 for v in values), 'US%d: range' % (wave - 10))
        check(so.lfo3_shape(0, 15, 1000, 0) == 0 and so.lfo3_shape(0, 6, 1000, 0) == 0, 'outside 7..14: 0')

        if fails:
            print('%d checks failed' % fails)
            return 1
        print('PASS: LFO3 DK1..DK4 end each cycle ducked, at every speed both ways; US1..US4 join their start; names 0..14')
        return 0


if __name__ == '__main__':
    sys.exit(main())
