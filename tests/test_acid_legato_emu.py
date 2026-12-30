# SPDX-License-Identifier: GPL-2.0-or-later
"""SY ACID's slide legato (mods/acid-st/audio.c, 0.4.0) at its boundary with
OS 1.42's AUDIO code, in Unicorn's ColdFire V4e: the machine's update and
render with the engine, then the stock AMP stage, one track, as the AUDIO
IRQ orders them (tests/acid_legato_cf.c). Unicorn does not run the stock
EMAC loops (MAC with load) faithfully, so the stock gain ramp (400045a0),
declick (40003d42), mix (400049f4) and AMP stage (4000168e) are hooked at
their entries: the test records what they receive and models only the
AMP's rule from the disassembly: a trig restarts the envelope (40001476,
stage 5) when the row's byte 82h (AENR) is not 0; the gain ramp dips to 0
on a block with the voice's +34h set. It checks that a slide trig over a
sounding note reaches neither restart, that a plain trig and a slide trig
from silence still reach both, and that AENR is touched for the slide
trig's block only. No device access.

    python tests/test_acid_legato_emu.py --stock <Syntakt OS 1.42 .syx> --out out/<new folder>
"""
import argparse
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from elekloader.syx import Syx  # noqa: E402

LOAD, HARNESS, STOP = 0x40000400, 0x40100000, 0x401ff000
AUDIO_CODE, AUDIO_DATA = 7, 4
failed = []


def check(ok, what):
    print(('ok      ' if ok else 'FAIL    ') + what)
    if not ok:
        failed.append(what)


def build(out):
    prefix = os.environ.get('ACID_CROSS', 'm68k-elf-')
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include')]
    objs = []
    for name, src in (('engine', 'mods/acid-st/engine.c'), ('glue', 'tests/acid_legato_cf.c')):
        obj = out / (name + '.o')
        subprocess.run([prefix + 'gcc', *flags, '-c', str(ROOT / src), '-o', str(obj)], check=True)
        objs.append(str(obj))
    script = out / 'legato.ld'
    script.write_text('SECTIONS { .image 0x%x : { *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); '
                      '*(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) } }\n' % HARNESS)
    elf = out / 'legato.elf'
    subprocess.run([prefix + 'ld', '-T', str(script), '-o', str(elf), *objs], check=True)
    raw = out / 'legato.bin'
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.image', str(elf), str(raw)], check=True)
    nm = subprocess.run([prefix + 'nm', str(elf)], check=True, capture_output=True, text=True).stdout
    sym = {p[2]: int(p[0], 16) for p in (line.split() for line in nm.splitlines()) if len(p) == 3}
    return raw.read_bytes(), sym


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', type=Path, default=os.environ.get('SYNTAKT_STOCK'))
    ap.add_argument('--out', type=Path, required=True)
    a = ap.parse_args()
    if not a.stock or not Path(a.stock).is_file():
        print('SKIPPED: no stock OS (--stock or SYNTAKT_STOCK)')
        return 2
    from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN
    from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7
    a.out.mkdir(parents=True, exist_ok=True)
    syx = Syx.load(a.stock)
    code, data = syx.section(AUDIO_CODE), syx.section(AUDIO_DATA)
    image, sym = build(a.out)
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    u.mem_map(0x40000000, 0x200000)
    u.mem_map(0x44000000, 0x100000)
    u.mem_map(0x80000000, 0x20000)
    u.mem_write(LOAD, code)
    u.mem_write(0x80000400, data)
    u.mem_write(HARNESS, image)
    from unicorn import UC_HOOK_CODE
    from unicorn.m68k_const import UC_M68K_REG_PC
    ROWS, TRACK, AMP_STATE = 0x80003c40, 2, 0x800049e0
    seen = {}

    def word(at):
        return struct.unpack('>I', bytes(u.mem_read(at, 4)))[0]

    def ret():
        sp = u.reg_read(UC_M68K_REG_A7)
        u.reg_write(UC_M68K_REG_PC, word(sp))
        u.reg_write(UC_M68K_REG_A7, sp + 4)

    def on_gain(uc, pc, size, user):
        voice = word(uc.reg_read(UC_M68K_REG_A7) + 8)
        seen['dip'] = word(voice + 0x34) != 0
        ret()

    def on_amp(uc, pc, size, user):
        trigs = word(uc.reg_read(UC_M68K_REG_A7) + 12)
        aenr = u.mem_read(ROWS + 142 * TRACK + 0x82, 1)[0]
        seen['restart'] = bool(trigs >> TRACK & 1) and aenr != 0
        if seen['restart']:
            u.mem_write(AMP_STATE + 12 * TRACK, struct.pack('>III', 5, 0, 0))
        ret()
    for at, fn in ((0x400045a0, on_gain), (0x4000168e, on_amp),
                   (0x40003d42, lambda uc, pc, size, user: ret()), (0x400049f4, lambda uc, pc, size, user: ret())):
        u.hook_add(UC_HOOK_CODE, fn, begin=at, end=at)

    def sounding():
        u.mem_write(AMP_STATE + 12 * TRACK, struct.pack('>III', 2, 0, 0x7fffffff))

    def idle():
        u.mem_write(AMP_STATE + 12 * TRACK, struct.pack('>III', 0, 0, 0))

    def call(fn):
        sp = STOP - 0x100
        u.mem_write(sp, struct.pack('>I', STOP))
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(sym[fn], STOP, count=20_000_000)

    def put(name, *words):
        u.mem_write(sym[name], struct.pack('>%dI' % len(words), *words))

    def get(name, n=1):
        return struct.unpack('>%dI' % n, bytes(u.mem_read(sym[name], 4 * n)))

    def block(trig=0, slide=0):
        put('leg_trig', trig)
        put('leg_slide', slide)
        seen.clear()
        call('leg_block')
        return {'aenr': get('leg_aenr_seen')[0], 'legato': get('leg_legato')[0], **seen}

    call('leg_init')
    idle()
    first = block(trig=1)
    check(first['restart'] and first['dip'] and first['aenr'] == 0x0100 and not first['legato'],
          'a trig from silence: AMP restart and gain dip, AENR untouched')
    sounding()
    run = [block() for _ in range(40)]
    check(not any(b['restart'] or b['dip'] for b in run), 'the note sounds on: no restart, no dip')
    s = block(trig=1, slide=1)
    check(s['legato'] == 1 and s['aenr'] == 0, 'a slide trig over it: legato, AENR 0 for its block')
    check(not s['restart'], 'the AMP envelope does not restart')
    check(not s['dip'], 'the gain ramp does not dip to 0')
    after = block()
    check(after['aenr'] == 0x0100 and not after['legato'] and not after['restart'] and not after['dip'],
          'the next block: AENR as MAIN sent it, the note goes on')
    p = block(trig=1)
    check(p['restart'] and p['dip'] and p['aenr'] == 0x0100 and not p['legato'],
          'a plain trig over a sounding note restarts the AMP and dips the gain, as stock')
    sounding()
    put('leg_aenr', 0)
    o = block(trig=1)
    check(not o['restart'] and o['dip'] and not o['legato'], 'AENR off on the AMP page: the stock behaviour stays')
    put('leg_aenr', 0x0100)
    idle()
    [block() for _ in range(40)]
    q = block(trig=1, slide=1)
    check(q['restart'] and q['dip'] and q['aenr'] == 0x0100 and not q['legato'],
          'a slide trig from silence (AMP idle) starts its note like any trig')
    print('%d failed' % len(failed))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
