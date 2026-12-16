# SPDX-License-Identifier: GPL-2.0-or-later
"""ACID GEN's line generator (mods/acid-gen-st/gen.c), built for the host: lines
stay in the scale and the range, DENS/ACC%/SLD%/OCT%/MUT% do what they say,
the same seed gives the same line, slides follow trigs, and long tracks
repeat a 16-step cell. No device, no firmware.

    python tests/test_acid_gen.py [--cc gcc] --out out/<new folder>
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MINOR = 0x5ad
PHRYGIAN = (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10)
failures = []


def check(ok, what):
    print(('ok      ' if ok else 'FAIL    ') + what)
    if not ok:
        failures.append(what)


def build(cc, out):
    exe = out / 'acid_gen_host'
    subprocess.run([cc, '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'mods/acid-gen-st'), '-o', str(exe),
                    str(ROOT / 'tests/acid_gen_host.c'), str(ROOT / 'mods/acid-gen-st/gen.c')], check=True)
    return exe


def cmd(op, length=16, note=36, mask=0, root=0, density=90, accent=40, slide=30, range_=60,
        octave=20, mutate=40, seed=1):
    return f'{op} {length} {note} {mask} {root} {density} {accent} {slide} {range_} {octave} {mutate} {seed}'


def run(exe, *commands):
    r = subprocess.run([str(exe)], input=('\n'.join(commands) + '\n').encode(), capture_output=True, check=True)
    lines = []
    for text in r.stdout.decode().splitlines():
        body, seed = text.split('|')
        fields = body.split()
        steps = [tuple(int(v) for v in f.split(',')) for f in fields[1:]]
        assert len(steps) == int(fields[0])
        lines.append((steps, int(seed)))
    return lines


def pcs(mask, root):
    return {(root + k) % 12 for k in range(12) if mask >> k & 1}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cc', default='gcc')
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    exe = build(a.cc, out)

    many = [cmd('g', seed=s) for s in range(1, 201)]
    lines = [l for l, _ in run(exe, *many)]
    check(all(len(l) == 16 for l in lines), 'a 16-step track gets 16 steps')
    allowed = pcs(MINOR, 0)
    check(all(n % 12 in allowed for l in lines for t, n, _, _ in l if t),
          'no scale on the pattern: natural minor on the track note')
    check(all(not (s and not l[(i - 1) % 16][0]) for l in lines for i, (_, _, _, s) in enumerate(l)),
          'a slide only follows a trig')
    check(all(not (a_ or s) or t for l in lines for t, _, a_, s in l), 'accents and slides only on trigs')
    check(all(l[0][0] for l in lines), 'step 1 always plays')
    root_share = sum(1 for l in lines for t, n, _, _ in l if t and n % 12 == 0) / \
        sum(1 for l in lines for t, *_ in l if t)
    check(0.25 < root_share < 0.75, f'lines circle the root ({root_share:.0%} of notes)')
    check(run(exe, cmd('g', seed=7))[0] == run(exe, cmd('g', seed=7))[0], 'same seed, same line')
    check(run(exe, cmd('g', seed=7))[0][0] != run(exe, cmd('g', seed=8))[0][0], 'another seed, another line')

    ph = [l for l, _ in run(exe, *[cmd('g', mask=PHRYGIAN, root=2, note=40, seed=s) for s in range(1, 101)])]
    allowed = pcs(PHRYGIAN, 2)
    check(all(n % 12 in allowed for l in ph for t, n, _, _ in l if t), "the pattern's scale and root are followed")
    check(sum(1 for l in ph if l[0][1] % 12 == 2) > 50, 'step 1 starts on the root mostly')

    def density(d):
        ls = [l for l, _ in run(exe, *[cmd('g', density=d, seed=s) for s in range(1, 101)])]
        return sum(t for l in ls for t, *_ in l) / (16 * len(ls)), ls
    d0, ls0 = density(0)
    d40, _ = density(40)
    d127, _ = density(127)
    check(d0 == 0, 'DENS 0: no trigs')
    check(0.2 < d40 < 0.5, f'DENS 40: {d40:.0%} of steps')
    check(d127 > 0.8, f'DENS 127: {d127:.0%} of steps')

    def count(field, **kw):
        ls = [l for l, _ in run(exe, *[cmd('g', seed=s, **kw) for s in range(1, 101)])]
        trigs = sum(t for l in ls for t, *_ in l)
        return sum(st[field] for l in ls for st in l) / trigs
    check(count(2, accent=0) == 0, 'ACC% 0: no accents')
    a100 = count(2, accent=127)
    check(a100 > 0.7, f'ACC% 127: {a100:.0%} of trigs accented')
    check(count(3, slide=0) == 0, 'SLD% 0: no slides')
    s100 = count(3, slide=127, density=127)
    check(s100 > 0.8, f'SLD% 127: {s100:.0%} of trigs slide')

    narrow = [l for l, _ in run(exe, *[cmd('g', range_=0, octave=0, seed=s) for s in range(1, 51)])]
    check(all(n == 36 for l in narrow for t, n, _, _ in l if t), 'RNGE 0, OCT% 0: every note is the root')
    wide = [l for l, _ in run(exe, *[cmd('g', range_=127, octave=0, seed=s) for s in range(1, 51)])]
    notes = [n for l in wide for t, n, _, _ in l if t]
    check(min(notes) >= 31 and max(notes) <= 60, f'RNGE 127: notes {min(notes)}..{max(notes)} (root 36)')
    check(max(notes) - min(notes) >= 17, 'RNGE 127 uses the range')
    jumps = [l for l, _ in run(exe, *[cmd('g', range_=0, octave=127, seed=s) for s in range(1, 51)])]
    notes = {n for l in jumps for t, n, _, _ in l if t}
    check(notes <= {24, 36, 48} and 48 in notes, 'OCT% jumps whole octaves')
    high = [l for l, _ in run(exe, *[cmd('g', note=120, range_=127, octave=127, seed=s) for s in range(1, 51)])]
    check(all(0 <= n <= 127 for l in high for _, n, _, _ in l), 'notes stay within 0..127')

    for length in (1, 7, 12, 24, 64):
        l = run(exe, cmd('g', length=length))[0][0]
        check(len(l) == length, f'length {length}')
    check(run(exe, cmd('g', length=0))[0][0] == [] and run(exe, cmd('g', length=65))[0][0] == [],
          'length 0 or over 64: nothing')
    l64 = run(exe, cmd('g', length=64, mutate=0))[0][0]
    check(all(l64[i] == l64[i % 16] for i in range(64)), 'MUT% 0: 64 steps repeat the 16-step cell')
    varied = [l for l, _ in run(exe, *[cmd('g', length=64, mutate=127, seed=s) for s in range(1, 21)])]
    same = sum(l[i] == l[i % 16] for l in varied for i in range(16, 64)) / (48 * len(varied))
    check(0.6 < same < 1, f'MUT% 127: later bars keep {same:.0%} of the cell')

    pairs = run(exe, cmd('g', seed=3), cmd('m', mutate=0, seed=9))
    check(pairs[0][0] == pairs[1][0], 'MUTATE with MUT% 0 changes nothing')
    changed = []
    for s in range(1, 101):
        (a_, _), (b, _) = run(exe, cmd('g', seed=s), cmd('m', mutate=64, seed=s + 1000))
        changed.append(sum(x != y for x, y in zip(a_, b)) / 16)
    mean = sum(changed) / len(changed)
    check(0.05 < mean < 0.4, f'MUTATE with MUT% 64 changes {mean:.0%} of steps')
    m = [run(exe, cmd('g', seed=s, mask=PHRYGIAN, root=2, note=40),
             cmd('m', mutate=127, seed=s + 5, mask=PHRYGIAN, root=2, note=40))[1][0] for s in range(1, 51)]
    check(all(n % 12 in pcs(PHRYGIAN, 2) for l in m for t, n, _, _ in l if t), 'a mutated line stays in the scale')
    check(all(not (s and not l[(i - 1) % 16][0]) for l in m for i, (_, _, _, s) in enumerate(l)),
          'a mutated line: a slide only follows a trig')
    check(all(any(t for t, *_ in l) for l in m), 'a mutated line keeps at least one trig')

    print(f'{len(failures)} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
