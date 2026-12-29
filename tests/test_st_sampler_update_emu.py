"""The samplers' update (mods/samplers-st/audio/sampler.c) in Unicorn: control 6 and the native drive.

A machine's control 6 (LOOP on ONE SHOT, BARS on WERP and REPITCH, GRID on SLICE) is Sound word 0x1a.
The stock IRQ copies it into row word 0x28 every block, where the native drive reads it as its dry/wet
mix (docs/MACHINE-REFERENCE.md, "After the render"). The update has to read control 6 (its cache and the
copy it hands the stock TwinShot update) and then leave the row's word at 0, as SP GRAIN does, so that
the drive stays dry and a stereo track's R takes the engine's dry path (stereo/audio.c, drive_off).

Each of the four update entry points runs three blocks on its own track, with a different control 6 and
a fresh row each block (the IRQ rewrites the row), the stock update replaced by a stand-in that logs the
words it is handed. After every block:
- the row's word 0x1a is 0, and no other word of the row changed (OVER, AENR, ...);
- the track's eight controls are the row's words 0x12..0x17, 0x1a and 0x19 as the update found them;
- the stock update got the row as found, word 0x1a included, except the eight words 0x12..0x19 that the
  machine sets itself.
Without the clear the first check fails.

Usage: test_st_sampler_update_emu.py [--audio <samplers-st/audio folder>]
Needs the m68k compiler on PATH (docs/SYNTAKT-BUILD.md; ELEKLOADER_CROSS='' and GCC_EXEC_PREFIX for
unprefixed binaries) and Unicorn. Without them it prints SKIPPED and exits 2. No firmware, no device access.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk import elf

BASE, STACK, RET = 0x47000000, 0x48010000, 0x4f000000
TRACKS, ROWS, TEMPO, STOCK_UPDATE = 0x80000000, 0x80003c40, 0x80008184, 0x400097dc
SLOTS = (0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19)     # the Sound words of controls 0..7
CONTROLS = 100                                               # offsetof(struct sp_state, control)
UPDATES = ('sp_one_shot_update', 'sp_werp_update', 'sp_repitch_update', 'sp_slice_update')
CONTROL_6 = (0x0300, 0, 0x0200)
STUB = 'int *st_stereo_claim(unsigned int track){(void)track;return 0;}\n'


def skipped(why):
    print('SKIPPED: ' + why)
    sys.exit(2)


def run(command):
    r = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        sys.exit(r.stdout)


def build(audio, work):
    prefix = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
    if not shutil.which(prefix + 'gcc'):
        skipped('no %sgcc on PATH (docs/SYNTAKT-BUILD.md)' % prefix)
    stub = work / 'stub.c'
    stub.write_text(STUB)
    objs = []
    for k, src in enumerate([*sorted(audio.glob('*.c')), stub]):
        obj = work / ('o%d.o' % k)
        run([prefix + 'gcc', *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-I',
             str(ROOT / 'elekloader/sdk/include'), '-c', str(src), '-o', str(obj)])
        objs.append(str(obj))
    script = work / 'image.ld'
    script.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) } '
                      '/DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n' % BASE)
    exe = work / 'image.elf'
    run([prefix + 'ld', '-T', str(script), '-o', str(exe), *objs])
    e = elf.Elf.load(exe)
    sec = e.section('.image')
    return sec.data, {s.name: s for s in e.symbols if s.name and s.shndx == sec.idx}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--audio', default=str(ROOT / 'mods/samplers-st/audio'))
    args = ap.parse_args()
    try:
        from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE
        from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_PC
    except ImportError:
        skipped('no unicorn (docs/SETUP.md)')
    with tempfile.TemporaryDirectory() as tmp:
        image, syms = build(Path(args.audio), Path(tmp))
    stride = syms['voices'].size // 8
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    # The program, the stack, the voice blocks and rows with the tempo word, the stock update's page,
    # and the pool's ABI directory page (zero: no sample, which this check does not need).
    for at, n in ((BASE, (len(image) + 0xfff) & ~0xfff), (STACK - 0x10000, 0x20000), (RET, 0x1000),
                  (TRACKS, 0x10000), (STOCK_UPDATE & ~0xfff, 0x1000), (0x40040000, 0x1000)):
        u.mem_map(at, n)
    u.mem_write(BASE, bytes(image))
    u.mem_write(RET, b'\x4e\x71')
    u.mem_write(STOCK_UPDATE, b'\x4e\x75')
    u.mem_write(TEMPO, struct.pack('>I', 14400))
    handed = []

    def stock_update(uc, at, size, user):
        # the stack holds the return address, the note, the voice, then the words it is handed
        words, = struct.unpack('>I', bytes(uc.mem_read(uc.reg_read(UC_M68K_REG_A7) + 12, 4)))
        handed.append(struct.unpack('>71H', bytes(uc.mem_read(words, 142))))
    u.hook_add(UC_HOOK_CODE, stock_update, begin=STOCK_UPDATE, end=STOCK_UPDATE)
    for track, entry in enumerate(UPDATES):
        params = ROWS + 142 * track + 0x1c            # the scheduler hands a machine row + 0x1c
        for block, control_6 in enumerate(CONTROL_6):
            row = [(0x2000 * track + 0x100 * block + i) & 0xffff for i in range(71)]
            row[0x1a] = control_6
            u.mem_write(params, struct.pack('>71H', *row))
            del handed[:]
            u.mem_write(STACK, struct.pack('>4I', RET, 60 << 16, TRACKS + 0x708 * track, params))
            u.reg_write(UC_M68K_REG_A7, STACK)
            u.emu_start(syms[entry].value, RET, count=2000000)
            assert u.reg_read(UC_M68K_REG_PC) == RET, (entry, block)
            after = struct.unpack('>71H', bytes(u.mem_read(params, 142)))
            assert after[0x1a] == 0, '%s block %d: the drive word (row word 0x28) kept %#x' % (entry, block, after[0x1a])
            assert all(after[i] == row[i] for i in range(71) if i != 0x1a), (entry, block, 'another row word changed')
            controls = struct.unpack('>8H', bytes(u.mem_read(syms['voices'].value + stride * track + CONTROLS, 16)))
            assert list(controls) == [row[slot] for slot in SLOTS], (entry, block, 'controls', controls)
            assert len(handed) == 1, (entry, block, 'the stock update ran %d times' % len(handed))
            assert all(handed[0][i] == row[i] for i in range(71) if not 0x12 <= i <= 0x19), \
                (entry, block, 'the stock update was handed another row')
    print('PASS: %d update entry points x %d blocks: the drive word cleared, the controls cached and '
          'the stock update handed the row as found' % (len(UPDATES), len(CONTROL_6)))


if __name__ == '__main__':
    main()
