# SPDX-License-Identifier: GPL-2.0-or-later
"""SY ACID (mods/acid-st): the engine built for the host, its output bound,
filter, accent (and the accent capacitor's climb), slide and decay; with
--coldfire also built with the bank's flags and run in Unicorn's ColdFire
V4e, bit for bit against the host, with the instructions per block. No
device, no firmware.

    python tests/test_acid_st.py [--cc gcc] [--coldfire] --out out/<new folder>
"""
import argparse
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
BLOCK = 32
FIELDS = ('pitch', 'wave', 'cutoff', 'reso', 'envmod', 'decay', 'accent',
          'slide_time', 'drive', 'level', 'trig', 'accented', 'slide', 'dist', 'tone')
BASE = dict(pitch=36 * 256, wave=0, cutoff=40, reso=100, envmod=70, decay=50, accent=100,
            slide_time=40, drive=20, level=100, trig=0, accented=0, slide=0, dist=0, tone=127)
failures = []


def check(ok, what):
    print(('ok      ' if ok else 'FAIL    ') + what)
    if not ok:
        failures.append(what)


def host_build(cc, out):
    exe = out / 'acid_host'
    subprocess.run([cc, '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'mods/acid-st'), '-o', str(exe),
                    str(ROOT / 'tests/acid_st_host.c'), str(ROOT / 'mods/acid-st/engine.c')], check=True)
    return exe


def run_host(exe, blocks):
    text = '\n'.join(' '.join(str(b[f]) for f in FIELDS) for b in blocks)
    r = subprocess.run([str(exe)], input=text.encode(), capture_output=True)
    if r.returncode:
        return None
    return list(struct.unpack('<%di' % (len(r.stdout) // 4), r.stdout))


def note(n=173, **kw):
    """One 16th at 130 BPM (173 blocks), the trig on its first block."""
    blocks = []
    for b in range(n):
        d = dict(BASE, **kw)
        d['trig'] = 1 if b == 0 else 0
        blocks.append(d)
    return blocks


def rms(x):
    return (sum((v / 2 ** 30) ** 2 for v in x) / max(1, len(x))) ** 0.5


def peak(x):
    return max(abs(v) for v in x) / 2 ** 30


def highs(x):
    """Share of the signal's energy in its sample-to-sample differences: a
    rough brightness measure, enough to order filter settings."""
    d = [x[i] - x[i - 1] for i in range(1, len(x))]
    return rms(d) / max(1e-12, rms(x))


def random_blocks(seed, n=3000):
    rnd = random.Random(seed)
    cur = dict(BASE)
    blocks = []
    for _ in range(n):
        cur['trig'] = 1 if rnd.random() < 0.02 else 0
        if cur['trig']:
            cur['pitch'] = rnd.randint(0, 131 * 256)
            cur['accented'] = rnd.random() < 0.4
            cur['slide'] = rnd.random() < 0.3
        if rnd.random() < 0.05:
            k = rnd.choice(FIELDS[1:10] + ('dist', 'tone'))
            cur[k] = (rnd.randint(0, 3) if k == 'wave' else rnd.randint(0, 6) if k == 'dist'
                      else rnd.choice([0, 127, rnd.randint(0, 200)]))
        blocks.append(dict(cur, accented=int(cur['accented']), slide=int(cur['slide'])))
    return blocks


def host_checks(exe):
    silent = run_host(exe, [dict(BASE) for _ in range(50)])
    check(silent is not None and not any(silent), 'silent before the first trig')
    for seed in range(4):
        out = run_host(exe, random_blocks(seed))
        check(out is not None, 'random controls, seed %d: every sample under 2^30' % seed)
    extremes = []
    for wave in range(3):
        for reso in (0, 127):
            for drive in (0, 127):
                for dist in range(5):
                    extremes += note(200, wave=wave, cutoff=127, reso=reso, envmod=127, drive=drive, level=127,
                                     accented=1, accent=127, pitch=131 * 256 if drive else 0, dist=dist,
                                     tone=0 if dist == 4 else 127)
    check(run_host(exe, extremes) is not None, 'extreme settings: every sample under 2^30')
    bright = [highs(run_host(exe, note(600, cutoff=c, reso=0, envmod=0))[4800:]) for c in (20, 50, 80, 110)]
    check(all(a < b for a, b in zip(bright, bright[1:])), 'the cutoff opens the filter: %s' % ['%.3f' % b for b in bright])
    plain, acc = run_host(exe, note()), run_host(exe, note(accented=1))
    check(peak(acc) > 1.3 * peak(plain), 'an accent is louder: %.3f vs %.3f' % (peak(acc), peak(plain)))
    run = run_host(exe, sum([note(cutoff=20, reso=60, envmod=30, accented=1) for _ in range(4)], []))
    peaks = [peak(run[i * 173 * BLOCK:(i + 1) * 173 * BLOCK]) for i in range(4)]
    check(peaks[3] > peaks[0] * 1.05, 'consecutive accents climb: %s' % ['%.3f' % p for p in peaks])
    short = run_host(exe, note(400, decay=0, envmod=127, reso=0, cutoff=10))
    long_ = run_host(exe, note(400, decay=127, envmod=127, reso=0, cutoff=10))
    tail = slice(300 * BLOCK, 400 * BLOCK)
    check(highs(long_[tail]) > highs(short[tail]), 'a longer DEC keeps the filter open longer')
    # 0.6.0: DRIV and DTYP change the sound, the triangle has overtones to sweep
    names = ('PRE', 'OVDR', 'DIST', 'FUZZ', 'FOLD')
    def shape(x):
        r = rms(x)
        return [v / 2 ** 30 / r for v in x]
    for dist in range(5):
        lo = run_host(exe, note(600, dist=dist, drive=0))[4800:]
        hi = run_host(exe, note(600, dist=dist, drive=127))[4800:]
        change = rms([(a - b) * 2 ** 30 for a, b in zip(shape(hi), shape(lo))])
        check(change > 0.3, '%s: DRIV 127 changes the waveform (%.2f), level %.3f vs %.3f'
              % (names[dist], change, rms(hi), rms(lo)))
        if dist:
            check(rms(hi) < rms(lo) * 2.2, '%s: and keeps the level within about +7 dB' % names[dist])
        tail = run_host(exe, note(1000, dist=dist, drive=127, accented=1))[16000:]
        mean = sum(tail) / len(tail) / 2 ** 30
        check(abs(mean) < 0.05 * rms(tail), '%s: no DC (mean %.4f, rms %.3f)' % (names[dist], mean, rms(tail)))
    # 0.7.0: RES 127 with the cutoff falling from open to shut in one block
    # does not wrap (a wrap is a full-scale jump between two samples).
    fall = []
    for n in range(8):
        hi = note(60, reso=127, cutoff=127, envmod=127, accented=1, drive=127, wave=n % 2)
        lo = [dict(b, cutoff=0, envmod=0, trig=0) for b in note(60, reso=127, wave=n % 2)]
        fall += hi + lo
    y = run_host(exe, fall)
    jump = max(abs(y[i] - y[i - 1]) for i in range(1, len(y))) / 2 ** 30
    check(jump < 0.5, 'RES 127, cutoff falling fast: largest step %.3f of full scale' % jump)
    # The soft limiter: extreme settings stay under full scale and keep their shape.
    loud = run_host(exe, note(600, level=127, drive=127, reso=127, accent=127, accented=1, dist=2, tone=127))
    check(peak(loud) < 1.0, 'LEV 127 at the extremes stays under full scale: peak %.3f' % peak(loud))
    flat = sum(1 for v in loud if abs(v) > 0.999 * 2 ** 30)
    check(flat == 0, 'and is never flattened at full scale (%d samples)' % flat)
    dark = highs(run_host(exe, note(600, dist=2, drive=100, tone=0))[4800:])
    open_ = highs(run_host(exe, note(600, dist=2, drive=100, tone=127))[4800:])
    check(dark < open_ * 0.7, 'DTON darkens the distortion: %.3f vs %.3f' % (dark, open_))
    tri = [highs(run_host(exe, note(600, wave=2, cutoff=c, reso=0, envmod=0))[4800:]) for c in (20, 110)]
    check(tri[1] > tri[0] * 1.25, 'the cutoff is heard on the triangle (0.5: none): %.3f -> %.3f' % tuple(tri))
    a = note(100, pitch=36 * 256) + note(100, pitch=48 * 256, slide=1, slide_time=100)
    b = note(100, pitch=36 * 256) + note(100, pitch=48 * 256, slide=0)
    sa, sb = run_host(exe, a), run_host(exe, b)
    check(sa[100 * BLOCK:102 * BLOCK] != sb[100 * BLOCK:102 * BLOCK], 'a slide glides instead of jumping')


def coldfire_checks(exe, out):
    from elekloader.devices.syntakt import DEVICE
    from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE
    from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_PC
    prefix = os.environ.get('ACID_CROSS', 'm68k-elf-')
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables']
    objs = []
    for name, src in (('engine', 'mods/acid-st/engine.c'), ('driver', 'tests/acid_st_cf.c')):
        obj = out / (name + '.o')
        subprocess.run([prefix + 'gcc', *flags, '-c', str(ROOT / src), '-o', str(obj)], check=True)
        objs.append(str(obj))
    script = out / 'image.ld'
    script.write_text('SECTIONS { . = 0x10000; .text : { *(.text*) *(.rodata*) } . = 0x40000; '
                      '.data : { *(.data*) *(.bss*) *(COMMON) } }\n')
    elf = out / 'acid-cf.elf'
    subprocess.run([prefix + 'ld', '-T', str(script), '-o', str(elf), *objs], check=True)
    nm = subprocess.run([prefix + 'nm', str(elf)], check=True, capture_output=True, text=True).stdout
    sym = {line.split()[2]: int(line.split()[0], 16) for line in nm.splitlines() if len(line.split()) == 3}
    for kind in ('.text', '.data'):
        pass
    text = out / 'text.bin'
    data = out / 'data.bin'
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.text', str(elf), str(text)], check=True)
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.data', str(elf), str(data)], check=True)
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    u.mem_map(0, 0x100000)
    u.mem_write(0x10000, text.read_bytes())
    u.mem_write(0x40000, data.read_bytes())
    stop = 0xff000
    count = [0]
    u.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: count.__setitem__(0, count[0] + 1))

    def call(fn):
        sp = 0xf0000
        u.mem_write(sp, struct.pack('>I', stop))
        u.reg_write(UC_M68K_REG_A7, sp)
        count[0] = 0
        u.emu_start(sym[fn], stop, count=5_000_000)
        return count[0]
    blocks = random_blocks(7, 2000) + note(400, wave=1, reso=127, accented=1, cutoff=127, envmod=127, drive=127)
    want = run_host(exe, blocks)
    call('acid_cf_init')
    got, costs = [], []
    for b in blocks:
        u.mem_write(sym['acid_cf_in'], struct.pack('>%di' % len(FIELDS), *[int(b[f]) for f in FIELDS]))
        costs.append(call('acid_cf_block'))
        got += struct.unpack('>32i', bytes(u.mem_read(sym['acid_cf_acc'], 4 * BLOCK)))
    check(got == want, 'ColdFire build matches the host bit for bit over %d blocks' % len(blocks))
    print('        instructions per block: max %d, mean %d' % (max(costs), sum(costs) // len(costs)))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cc', default='gcc')
    p.add_argument('--coldfire', action='store_true')
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=False)
    exe = host_build(a.cc, a.out)
    host_checks(exe)
    if a.coldfire:
        coldfire_checks(exe, a.out)
    print('%d failed' % len(failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
