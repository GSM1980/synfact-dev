"""filter-st's AUDIO side in analog-emu's cfbench, which models the EMAC.

Built with the bank's compiler and flags and linked after a core build's AUDIO
image (audio.bin), so that the stock filter it is measured against is the
device's own. Checks: every type's cost against the stock types'; the responses
of BP, NO, LP1, HP1, HP4 and the small-signal OB4 and OB2 against their
formulas; COMB's tuning and decay, VOWL and BANK's peaks; FOLD, CRSH, RING, PHAS
and FLNG against their formulas, and what FOLD and CRSH alias;
full-scale noise, sweeps and impulses at the largest RESO; silence in, silence
out; the step at a change of type; the stock types word for word; the
initializer; and stereo tracks against two mono runs. Instruction counts, not
cycles.

  python tests/test_st_filters_cfbench.py --core <core build folder> --cfbench <cfbench executable>
"""
import argparse, os, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk import elf

LOAD, HARNESS, FS = 0x40000400, 0x40100000, 48000
STOCK = ['LP', 'HP', 'EQ 1', 'EQ 2', 'EQ 3', 'EQ 4', 'EQ 5', 'OFF']
NEW = ['BP', 'NO', 'LP1', 'HP1', 'HP4', 'OB4', 'OB2', 'COMB', 'VOWL', 'BANK', 'FOLD', 'CRSH', 'RING', 'PHAS', 'FLNG']
TYPE = {n: i for i, n in enumerate(STOCK + NEW)}


class Image:
    def __init__(self, work, audio, tool, main, extra):
        work.mkdir()
        self.tool, self.image = tool, work / 'image.bin'
        prefix = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
        objects = []
        for i, src in enumerate([main, *extra]):
            obj = work / ('%d.o' % i)
            if src.endswith('.c'):
                subprocess.run([prefix + 'gcc', *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-Wno-array-bounds',
                                '-Wno-unused', '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(ROOT / src), '-o', str(obj)], check=True)
            else:
                subprocess.run([prefix + 'as', *DEVICE.toolchain['asflags'], str(ROOT / src), '-o', str(obj)], check=True)
            objects.append(str(obj))
        script, exe, raw = work / 'x.ld', work / 'x.elf', work / 'x.bin'
        script.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                          '*(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n' % HARNESS)
        subprocess.run([prefix + 'ld', '--no-warn-rwx-segments', '-T', str(script), '-o', str(exe), *objects], check=True)
        subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.image', str(exe), str(raw)], check=True)
        self.sym = {s.name: s.value for s in elf.Elf.load(exe).symbols if s.name}
        assert len(audio) <= HARNESS - LOAD
        self.image.write_bytes(audio + bytes(HARNESS - LOAD - len(audio)) + raw.read_bytes() + bytes(0x10000))

    def run(self, *steps):
        """[(d0, instructions)] of the calls, and the 32-bit dumps."""
        text = []
        for step in steps:
            if isinstance(step, str): text.append(step); continue
            name, *args = step
            text.append('%x' % self.sym[name] + (':' + ','.join('%x' % (v & 0xffffffff) for v in args) if args else ''))
        r = subprocess.run([str(self.tool), str(self.image), '%x' % LOAD, *text], capture_output=True, text=True, timeout=100)
        if r.returncode: raise SystemExit('cfbench failed: ' + r.stderr.strip())
        calls = [(int(a, 16), int(b)) for a, b in re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instr', r.stdout)]
        dumps = [[int(v) for v in m.split(';')[1].replace('...', '').split()] for m in re.findall(r'dump32 .*', r.stdout)]
        return calls, dumps

    def play(self, name, u, r, blocks, kind, amp, x1=-1):
        """The output, 1.0 full scale. u is FREQ 0..127, r RESO 0..127."""
        _, (h, l) = self.run(('play', TYPE[name], min(int(u * 2 ** 24), 0x7fffffff), min(int(r * 256), 0x7fff), blocks, kind, amp, x1),
                             *('dump32:%x:%d' % (self.sym[n], 32 * blocks) for n in ('hi', 'lo')))
        assert len(h) == len(l) == 32 * blocks
        return np.array([(a << 16) | (b & 0xffff) for a, b in zip(h, l)], float) / 2 ** 31


def hertz(u): return min(5 * np.exp(.0656065 * u), 20000)
def damping(r): return 2 * np.exp(-.0295 * r)


def model(name, u, r, f):
    s = 1j * np.tan(np.pi * f / FS) / np.tan(np.pi * hertz(u) / FS)
    k, p = damping(r), 1 / (1 + s)
    if name == 'BP': return k * s / (s * s + k * s + 1)
    if name == 'NO': return (s * s + 1) / (s * s + k * s + 1)
    if name == 'LP1': return p
    if name == 'HP1': return s * p
    if name == 'HP4': return s * s / (s * s + k * s + 1) * s * s / (s * s + s + 1)
    k = 10 * (r / 127) ** 2
    if k > 4: k = 4.25 - .375 / (k - 2.5)
    return (p ** 4 if name == 'OB4' else p ** 2) / (1 + k * p ** 4)


def costs(im):
    def one(t):
        c, _ = im.run(('prepare', t, 0x3000), *[('one', 0x50000000)] * 6, *[('one', 0x50000000 + 0x100000 * i) for i in range(1, 5)])
        c = [x[1] for x in c]
        return c[1], c[6], c[-1]
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(one, range(23)))
    print('instructions per track and block (32 frames): first / still / cutoff moving')
    for n, row in zip(STOCK + NEW, rows): print('  %-5s %5d %5d %5d' % (n, *row))
    limit = min(max(row[1:]) for row in rows[:7])
    assert all(max(row[1:]) <= limit for row in rows[8:]), 'a type costs more than the cheapest stock type'
    assert all(row[0] <= limit * 1.25 for row in rows[8:]), 'a first block'
    return limit


def responses(im):
    n, amp = 8192, 0x20000000
    f = np.maximum(np.fft.rfftfreq(n, 1 / FS), 1e-6)
    limits = {'BP': .015, 'NO': .015, 'LP1': .002, 'HP1': .002, 'HP4': .015, 'OB4': .03, 'OB2': .03}
    points = ((50, 0), (64, 64), (90, 30), (110.5, 75), (127, 20), (80, 60))

    def one(job):
        name, (u, r) = job
        got, want = np.fft.rfft(im.play(name, u, r, n // 32, 0, amp)) * 2 ** 31 / amp, model(name, u, r, f)
        return name, np.abs(got - want).max() / max(1, np.abs(want).max())
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(one, [(k, p) for k in limits for p in points]))
    for name, limit in limits.items():
        worst = max(e for k, e in rows if k == name)
        print('  %-4s response error %.2f %% of its peak' % (name, 100 * worst))
        assert worst < limit, name


def peaks(im, name, u, r, floor):
    n = 8192
    h = np.abs(np.fft.rfft(im.play(name, u, r, n // 32, 0, 0x20000000)))
    k = [i for i in range(1, len(h) - 1) if h[i] > h[i - 1] and h[i] >= h[i + 1] and h[i] > floor * h.max()]
    return [i * FS / n for i in k]


def comb(im):
    """Its peaks, in tune; one decay time over the keyboard, shorter for treble; the level."""
    n = 16384
    def one(u):
        y = im.play('COMB', u, 127, n // 32, 0, 0x40000000)
        f = hertz(u)
        spectrum = np.abs(np.fft.rfft(y * np.hanning(n), 8 * n))
        cents = []
        for h in (1, 3):
            k = int(h * f * 8 * n / FS)
            k = np.argmax(spectrum[int(k * .97):int(k * 1.03) + 2]) + int(k * .97)
            a, b, c = np.log(spectrum[k - 1:k + 2])
            cents.append(1200 * np.log2((k + (a - c) / (a - 2 * b + c) / 2) * FS / 8 / n / (h * f)))
        def seconds(low, high):                 # to fall 60 dB, from two windows 8192 samples apart
            w = np.hanning(8192)
            a, b = (np.abs(np.fft.rfft(y[i:i + 8192] * w)) ** 2 for i in (0, 8192))
            k = np.arange(4097) * FS / 8192
            k = (k > low) & (k < high)
            return 60 / (10 * np.log10(a[k].sum() / b[k].sum())) * 8192 / FS
        return u, cents, seconds(f * .7, f * 1.3), seconds(5000, 9000)
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(one, (45, 60, 72, 86)))
    for u, cents, low, high in rows:
        assert max(map(abs, cents)) < 4, 'COMB tuning %s %s' % (u, cents)
        assert 2.4 < low < 4.6 and high < .7 * low, 'COMB decay %s: %.2f s, treble %.2f s' % (u, low, high)
    dry, wet = im.play('COMB', 60, 0, 256, 1, 0x20000000), [im.play('COMB', 60, r, 256, 1, 0x20000000).std() for r in (32, 64, 96, 127)]
    assert all(.6 < w / dry.std() < 1.5 for w in wet), 'COMB level %s' % (wet / dry.std())
    # The top corner of both knobs, where the table's index is largest, is as its neighbour.
    corner, beside = (im.play('COMB', u, r, 512, 1, 0x40000000).std() for u, r in ((127.999, 127.99), (126.5, 126.5)))
    assert .8 < corner / beside < 1.25, 'COMB at the top of FREQ and RESO: %.4f, beside it %.4f' % (corner, beside)
    print('  COMB: %.1f cents at most, %s s to fall 60 dB at %s Hz' % (
        max(abs(c) for row in rows for c in row[1]), ', '.join('%.1f' % row[2] for row in rows), ', '.join('%.0f' % hertz(row[0]) for row in rows)))


def aliasing(im):
    """The energy below 16 kHz where a folded or held sine has none, dB."""
    n = 8192
    f, window, found = np.fft.rfftfreq(n, 1 / FS), np.blackman(n), []
    def rest(y, lines, width):
        s, own = np.abs(np.fft.rfft(y * window)) ** 2, np.zeros(n // 2 + 1, bool)
        for line in lines: own |= np.abs(f - line) < width
        return 10 * np.log10(s[~own & (f < 16000)].sum() / s[own & (f < 16000)].sum())
    def played(name, u, k): return im.play(name, u, 0, 512, 0x80000000 | k * 2 ** 32 // n, 0x73000000)[-n:]
    for u, k in ((32, 75), (64, 75), (127, 75), (64, 225)):
        drive, harmonics = 1 + 7.055 * u / 128, k * FS / n * np.arange(1, 200)
        v = (drive * .8984 * np.sin(2 * np.pi * k * np.arange(n) / n) + 1) / 4 % 1 * 4
        plain, got = rest(np.where(v < 2, v, 4 - v) - 1, harmonics, 24), rest(played('FOLD', u, k), harmonics, 24)
        found.append(plain - got)
        assert got < plain - 7, 'FOLD aliases at %d, %d: %.1f dB, %.1f without the correction' % (u, k, got, plain)
    for u, k in ((60, 37), (80, 75), (100, 151)):
        rate = FS * 32 ** (u / 127 - 1)
        got = rest(played('CRSH', u, k), [abs(m * rate + g * k * FS / n) for m in range(64) for g in (1, -1)], 24)
        assert got < -55, 'CRSH at %d: %.1f dB beside its images' % (u, got)
    print('  FOLD aliases %.0f to %.0f dB less than a plain folder; CRSH leaves nothing but its images' % (min(found), max(found)))


TENOR = [(290, 1870, 2800, 3250), (400, 1700, 2600, 3200), (650, 1080, 2650, 2900), (400, 800, 2600, 2800), (350, 600, 2700, 2900)]


def effects(im):
    near = lambda got, want, tolerance: all(min(abs(g - w) for g in got) <= tolerance * w + 6 for w in want)
    for u, r in ((40, 64), (70, 64), (90, 100)):
        assert near(peaks(im, 'COMB', u, r, .3), [hertz(u) * i for i in (1, 2, 3)], .015), 'COMB %s' % u
    for i, formants in enumerate(TENOR):
        got = peaks(im, 'VOWL', i * 32 if i < 4 else 127, 127, .01)
        assert near(got, formants, .03), 'VOWL %d: %s, not %s' % (i, got, formants)
    assert near(peaks(im, 'BANK', 64, 100, .1), [250, 500, 1000, 2000], .04), 'BANK'
    amp, step = 0x40000000, 9842000
    saw = np.array([((i + 1) * step + 2 ** 31) % 2 ** 32 - 2 ** 31 for i in range(2048)], float) / 2 ** 31 * amp / 2 ** 31
    late = np.r_[0, saw[:-1]]                   # FOLD and CRSH are one sample late
    for u, r in ((0, 0), (60, 0), (127, 64)):
        y, bias = im.play('FOLD', u, r, 64, step, amp), r / 128
        w = late * (1 + 7.055 * u / 128) + bias + 1
        want = (np.where(w % 4 < 2, w % 4, 4 - w % 4) - 1 - bias) / (1 + bias)
        slope = np.floor(w / 2)                 # a corner bends the samples on both sides of it, no other
        straight = np.r_[False, slope[1:] == slope[:-1]] & np.r_[slope[:-1] == slope[1:], False]
        straight[:200] = False
        gain = (y * want)[straight].sum() / (want * want)[straight].sum()
        assert abs(gain - 1) < .01 and np.abs(y - gain * want)[straight].max() < .001, 'FOLD %s %s' % (u, r)
        assert straight.sum() > 1000 and np.abs(y).max() <= np.abs(want).max() + .005, 'FOLD %s %s overshoots' % (u, r)
    coarse, fine = (im.play('CRSH', 127, r, 64, step, amp) for r in (127, 0))
    assert len(set(coarse)) <= 3 and np.abs(fine - late).max() < 2 ** -15, 'CRSH: %d levels, off by %g' % (len(set(coarse)), np.abs(fine - late).max())
    # A step takes two samples at most: at 1500 Hz most of the 32 between two are still.
    assert (np.diff(im.play('CRSH', 0, 0, 64, step, amp)) != 0).sum() < 70 * 3, 'CRSH rate'
    n = np.arange(1, 2049)
    for u, r in ((80, 127), (120, 127), (80, 64), (80, 0)):
        wet = r / 128
        want = saw * (1 - wet + wet * np.sin(2 * np.pi * min(hertz(u), 8000) * (n + 256) / FS))
        assert np.abs(im.play('RING', u, r, 64, step, amp) - want)[64:].max() < .01, 'RING %s %s' % (u, r)
    # At RESO 0 nothing moves: PHAS is six all-passes at the middle of its range, FLNG a 128-sample delay.
    f = np.fft.rfftfreq(8192, 1 / FS)
    t, z = np.tan(np.pi * 150 * 40 ** .5 / FS), np.exp(-2j * np.pi * f / FS)
    a = (1 - t) / (1 + t)
    for name, want in (('PHAS', (1 + ((z - a) / (1 - a * z)) ** 6) / 2), ('FLNG', (1 + z ** 128) / 2)):
        got = np.fft.rfft(im.play(name, 64, 0, 256, 0, 0x40000000)) * 2
        assert np.abs(got - want).max() < .01, '%s: off by %.3f' % (name, np.abs(got - want).max())
    # Full depth and feedback: PHAS keeps its three notches, wherever they are.
    h = np.abs(np.fft.rfft(im.play('PHAS', 0, 127, 256, 0, 0x40000000))) * 2
    notches = [i * FS / 8192 for i in range(1, len(h) - 1) if h[i] < h[i - 1] and h[i] <= h[i + 1] and h[i] < .05]
    assert len(notches) == 3, 'PHAS notches %s' % notches
    print('  COMB, VOWL, BANK peaks; FOLD, CRSH, RING, PHAS, FLNG against their formulas')


def stress(im):
    def one(name):
        worst = 0
        for r in (0, 64, 127.99):
            for kind, x0, x1 in ((1, 0, 0x7fffffff), (4294967, 0x7fffffff, -1), (2147483647, 0x10000000, 0x7fffffff)):
                worst = max(worst, np.abs(im.play(name, x0 / 2 ** 24, r, 256, kind, 0x7fffffff, x1)).max())
        tail = np.abs(im.play(name, 0x50, 127, 512, 0, 0x7fffffff)[-1000:]).max()
        quiet = np.abs(im.play(name, 0x50, 64, 64, 0, 0)).max()
        return name, worst, tail, quiet
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(one, NEW))
    for name, worst, tail, quiet in rows:
        assert worst <= 1 and quiet < 1e-6, (name, worst, quiet)
        assert tail < 1e-3 or name in ('OB4', 'OB2', 'COMB'), (name, tail)  # two oscillate at the largest RESO; comb() times the third
    print('  full-scale noise, sweeps and impulses: no overflow, tails decay, silence stays silent')


def width_play(im, base, width, q, blocks, kind=0, amp=0x20000000, q1=-1):
    _, (h, l) = im.run(('width_play', base, width, q, blocks, kind, amp, q1),
                       *('dump32:%x:%d' % (im.sym[n], 32 * blocks) for n in ('hi', 'lo')))
    return np.array([(a << 16) | (b & 0xffff) for a, b in zip(h, l)], float) / 2 ** 31


def width_q(im):
    """BASE/WDTH's Q: its cost, both peaks, the untouched sound at Q 0, levels."""
    decibels = lambda v: 20 * np.log10(np.maximum(v, 1e-9))
    cost = {}
    for name, base, width in (('both cutoffs', 0x3000, 0x3000), ('BASE alone', 0x3000, 0x7f00),
                              ('WDTH alone', 0, 0x5000), ('open', 0, 0x7f00)):
        c, _ = im.run(('width_prepare', base, width, 0), ('width_one', 0), ('width_prepare', base, width, 64),
                      *[('width_one', 0)] * 4, ('width_one', 16))
        c = [x[1] for x in c]
        cost[name] = c[1], c[6] - c[1], c[7] - c[1]
        print('  Q, %-12s off %d; adds %d still, %d with a cutoff moving' % (name, *cost[name]))
    assert all(off <= 190 for off, _, _ in cost.values()), 'Q at 0 is one test'
    assert cost['both cutoffs'][2] < 1650 and cost['BASE alone'][1] < 950 and cost['open'][1] < 100, 'cost'

    n = 16384
    f = np.fft.rfftfreq(n, 1 / FS)
    cutoff = lambda x: 5 * np.exp(.0703 * min(x, 0x7f00) / 256)

    def one(job):
        base, width, q = job
        plain, got = (np.abs(np.fft.rfft(width_play(im, base, width, v, n // 32))) * 4 for v in (0, q))
        at = lambda hz: decibels(got[int(round(hz * n / FS))])
        rows = []
        if base >= 0x1800: rows.append(at(cutoff(base)))
        if width < 0x7f00: rows.append(at(cutoff(base + width)))
        # far outside the peaks the stock's slopes stay
        low = f > 20 if base < 0x1000 else (f > 5) & (f < cutoff(base) / 6)
        far = (f > cutoff(base + width) * 6) & (f < 21000)
        drift = max([np.abs(decibels(got[z]) - decibels(plain[z])).max() for z in ((low,) if base >= 0x3000 else ()) + ((far,) if far.sum() > 9 else ())], default=0)
        return job, rows, decibels(got).max(), drift
    jobs = [(b, w, q) for b, w in ((0x1800, 0x4800), (0x3000, 0x3000), (0x4000, 0x1000), (0, 0x5000), (0x5000, 0x7f00)) for q in (32, 64, 127)]
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(one, jobs))
    for (base, width, q), peaks, top, drift in rows:
        low, high = {32: (5.5, 7.2), 64: (10, 11.6), 127: (13.8, 16.6)}[q]
        assert all(low < p < high for p in peaks) and top < 16.6, ('Q peaks', hex(base), hex(width), q, peaks, top)
        assert drift < 1.5, ('Q slopes', hex(base), hex(width), q, drift)

    def level(job):
        base, width, kind, amp = job
        y = width_play(im, base, width, 127, 256, kind, amp)
        return job, np.abs(y).max(), np.abs(y[-500:]).max()
    jobs = [(b, w, k, a) for b, w in ((0x3000, 0x3000), (0x4000, 0), (0, 0x5000), (0x6000, 0x7f00), (0x7f00, 0x7f00))
            for k, a in ((1, 0x7fffffff), (4294967, 0x7fffffff), (0, 0x7fffffff), (0, 0))]
    with ThreadPoolExecutor(4) as pool: rows = list(pool.map(level, jobs))
    for (base, width, kind, amp), top, tail in rows:
        assert top <= 1 and (amp or top < 1e-6), ('Q level', hex(base), hex(width), kind, top)
        if not kind: assert tail < 1e-3, ('Q tail', hex(base), hex(width), tail)
    # No click when Q comes and goes: a low tone, Q swept each block; no step above the tone's own by much.
    tone = lambda q, q1: np.abs(np.diff(width_play(im, 0x3000, 0x3000, q, 128, 4294967 // 2, 0x10000000, q1), 2)).max()
    assert np.isfinite(tone(0, 127)) and tone(0, 127) < 1.5 * max(tone(0, -1), tone(127, -1)), 'Q moving clicks'
    print('  Q: both peaks (+6.5, +11, +16 dB at 32, 64, 127), stock slopes, no overflow, tails decay')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--core', type=Path, required=True)
    p.add_argument('--cfbench', type=Path, default=os.environ.get('CFBENCH'))
    a = p.parse_args()
    if not a.cfbench or not Path(a.cfbench).is_file(): print('SKIPPED: no cfbench'); sys.exit(2)
    if not shutil.which(os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix']) + 'gcc'): print('SKIPPED: no m68k compiler'); sys.exit(2)
    audio = (a.core / 'audio.bin').read_bytes()
    with tempfile.TemporaryDirectory() as work:
        im = Image(Path(work) / 'filters', audio, a.cfbench, 'tests/st_filters_check.c', ['mods/filter-st/kernels.s'])
        costs(im); responses(im); effects(im); comb(im); aliasing(im); stress(im); width_q(im)
        (same, _), (worst, _), (installed, _) = im.run(('stock_same', 400), ('changes',), ('installs',))[0]
        assert same == 0, 'stock types: %d words differ' % same
        assert worst < 0x1800, 'a step of %d / 65536 at a change of type' % worst
        assert installed == 1
        print('  stock types word for word; largest step at a change of type %.3f; initializer' % (worst / 65536))
        st = Image(Path(work) / 'stereo', audio, a.cfbench, 'tests/st_filters_stereo_check.c',
                   ['mods/samplers-st/stereo/multimode.s', 'mods/filter-st/audio.c', 'mods/filter-st/kernels.s'])
        for mode in (0, 1):
            for mask in (0xff, 0x55, 0x80):
                calls, _ = st.run(('check', mode, mask), *[('get_detail', i) for i in range(5)])
                word, detail = calls[0][0], [c[0] for c in calls[1:]]
                assert word >> 16 == 0 and detail[4] > 500 * bin(mask).count('1'), 'stereo mode %d mask %02x: %08x %s' % (mode, mask, word, [hex(d) for d in detail])
        print('  stereo tracks: each channel is its own mono run, with the base-width Q, per track and fused')
        # chain-fast-st in the bank: the module passes the stock types on to it. Fused only:
        # the per-track path is for an image with another fingerprint, where it is not in use.
        plain = st.run(('check', 1, 0xff), ('get_print',), ('get_still',))[0]
        fast = Image(Path(work) / 'fast', audio, a.cfbench, 'tests/st_filters_stereo_check.c',
                     ['mods/samplers-st/stereo/multimode.s', 'mods/filter-st/audio.c', 'mods/filter-st/kernels.s',
                      *('mods/chain-fast-st/' + n for n in ('drive.c', 'multimode.c', 'drive-site.c', 'voices.c', 'kernels.s', 'voices.s'))])
        for mask in (0xff, 0x55, 0x80):
            calls = fast.run(('check', 1, mask), ('get_print',), ('get_still',))[0]
            assert calls[0][0] >> 16 == 0, 'with chain-fast-st, mask %02x: %08x' % (mask, calls[0][0])
            assert calls[1][0] == plain[1][0], 'with chain-fast-st the mono tracks differ'
            assert plain[2][0] == 0 and calls[2][0] > 50, 'no still block'
        print('  with chain-fast-st: the same words, stock and new types on the same tracks; %d still blocks' % calls[2][0])
    print('PASS: filter-st on AUDIO')


if __name__ == '__main__': main()
