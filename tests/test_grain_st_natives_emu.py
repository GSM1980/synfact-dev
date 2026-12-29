# SPDX-License-Identifier: GPL-2.0-or-later
"""SP GRAIN's tail (mods/grain-st/tail.c: the sum x 4 saturating, the native
gain ramp and output ramp in one pass) against grain_output and the native
routines 400045a0 / 400049f4 of a core build's AUDIO image, mono and stereo,
word for word, in analog-emu's cfbench (its ColdFire core models EMAC);
then the instructions of each. No device access.

    python tests/test_grain_st_natives_emu.py --core <core build folder> --cfbench <cfbench> [--out <folder>]
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from elekloader.sdk import elf  # noqa: E402

LOAD, HARNESS = 0x40000400, 0x40100000
CASES = 2000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--core', type=Path, required=True)
    ap.add_argument('--cfbench', type=Path, default=os.environ.get('CFBENCH'))
    ap.add_argument('--out', type=Path)
    a = ap.parse_args()
    if not a.cfbench or not Path(a.cfbench).is_file():
        print('SKIPPED: no cfbench (--cfbench or CFBENCH)')
        sys.exit(2)
    prefix = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
    work = a.out or Path(tempfile.mkdtemp())
    work.mkdir(parents=True, exist_ok=True)
    obj, exe, raw = work / 'tail.o', work / 'tail.elf', work / 'tail.bin'
    subprocess.run([prefix + 'gcc', *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'),
                    '-c', str(ROOT / 'tests/st_grain_tail_check.c'), '-o', str(obj)], check=True)
    script = work / 'tail.ld'
    script.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                      '*(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n'
                      % HARNESS)
    subprocess.run([prefix + 'ld', '-T', str(script), '-o', str(exe), str(obj)], check=True)
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.image', str(exe), str(raw)], check=True)
    e = elf.Elf.load(exe)
    sec = e.section('.image')
    syms = {s.name: s.value for s in e.symbols if s.name and s.shndx == sec.idx}
    audio = (a.core / 'audio.bin').read_bytes()
    assert len(audio) <= HARNESS - LOAD, 'the AUDIO image reaches the harness address'
    image = work / 'image.bin'
    image.write_bytes(audio + bytes(HARNESS - LOAD - len(audio)) + raw.read_bytes())

    def cfbench(*steps):
        out = subprocess.run([str(a.cfbench), str(image), '%x' % LOAD, *steps], capture_output=True, text=True, timeout=600)
        assert not out.returncode, out.stderr
        return re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions', out.stdout)
    result = int(cfbench('%x:%x,%x' % (syms['check_tail'], CASES, 0x5eed))[0][0], 16)
    assert result & 0xffff == CASES and not result >> 16, ('mismatching words', result >> 16)
    costs = {}
    for kind in ('1', '2'):
        native = int(cfbench('%x' % syms['bench_native' + kind])[0][1])
        fused = int(cfbench('%x' % syms['bench_tail' + kind])[0][1])
        costs['mono' if kind == '1' else 'stereo'] = (native, fused)
    print('PASS: SP GRAIN tail equals grain_output + 400045a0 + 400049f4 word for word (%d cases, mono and stereo, '
          '4 MACSR modes, ACC0 left set or clear); instructions native -> one pass: %s' % (CASES, costs))
    if not a.out:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
