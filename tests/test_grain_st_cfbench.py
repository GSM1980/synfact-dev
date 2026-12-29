# SPDX-License-Identifier: GPL-2.0-or-later
"""SP GRAIN on cfbench (analog-emu's ColdFire V4e): the instructions of one
track's 32-frame block of grains, by scenario, AMNT, mono or PAN spread, mono
or stereo sample, at a few notes: the mean and the worst block of a run.
Built with the bank's flags. Instructions only: no cache stalls, not a
hardware CPU percentage, and not the native tail (declick, gains) or a stereo
track's R pass. No device access.

    python tests/test_grain_st_cfbench.py --cfbench <cfbench.exe> --out out/<new folder> [--blocks N]
"""
import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from elekloader.sdk.elf import Elf  # noqa: E402

SCENARIOS = ('osc steady', 'rand texture', 'osc bursts', 'sync 1/64', 'rand short sample')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cfbench', type=Path, required=True)
    p.add_argument('--sgdk-bin', type=Path, default=os.environ.get('SGDK_BIN'))
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--blocks', type=int, default=300)
    p.add_argument('--c-runs', action='store_true', help='the C runs instead of grains.s')
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    assert a.sgdk_bin, 'SGDK_BIN'
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-I', 'elekloader/sdk/include']

    def run(args):
        return subprocess.run([str(x) for x in args], check=True, capture_output=True, text=True, cwd=ROOT)
    objects = []
    sources = [('engine', 'mods/grain-st/engine.c'), ('driver', 'tests/st_grain_cfbench.c')]
    if a.c_runs:
        flags = flags + ['-DGRAIN_C_RUNS']
    else:
        sources.append(('grains', 'mods/grain-st/grains.s'))
    for name, src in sources:
        obj = (a.out / (name + '.o')).resolve()
        run([a.sgdk_bin / 'gcc.exe', *flags, '-c', src, '-o', obj])
        objects.append(obj)
    script = a.out / 'image.ld'
    script.write_text('SECTIONS { .image 0x40001000 : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                      '*(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n')
    exe, binary = (a.out / 'image.elf').resolve(), (a.out / 'image.bin').resolve()
    run([a.sgdk_bin / 'ld.exe', '-T', script.resolve(), *objects, '-o', exe])
    run([a.sgdk_bin / 'objcopy.exe', '-O', 'binary', '-j', '.image', exe, binary])
    syms = {s.name: s.value for s in Elf.load(exe).symbols if s.name}
    if not a.c_runs:
        # grains.s against the C runs, word for word, on the target.
        out = run([a.cfbench, binary, '40001000', f'{syms["check_runs"]:x}:{2000:x}']).stdout
        bad = [int(v, 16) for v, _ in re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions', out)]
        assert bad == [0], ('grains.s differs from the C runs', out[-400:])
        print('grains.s equals the C runs: 2000 random runs of the eight kinds (four interpolating, four whole-step), accumulators and cursor')
        out = run([a.cfbench, binary, '40001000', f'{syms["check_jobs"]:x}:{1000:x}']).stdout
        bad = [int(v, 16) for v, _ in re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions', out)]
        assert bad == [0], ('grains.s job lists differ from grain_jobs_c', out[-400:])
        print('grains.s job lists equal grain_jobs_c: 1000 random lists of 1..16 jobs, the four kinds, odd and even, whole and interpolating')
    costs = {}
    for scenario, name in enumerate(SCENARIOS):
        # AMNT goes to 7, and to 4 with PAN above 0 (engine.h): the most a track plays.
        for amnt, cases in ((4, (('mono', 0), ('pan', 1 << 16), ('pan stereo sample', 3 << 16))),
                            (7, (('mono', 0), ('mono stereo sample', 2 << 16)))):
            for case, bits in cases:
                for note in (60, 67):   # 60: a whole step (unity), 67: a fifth, interpolated
                    arg = f'{note * 256 | bits | amnt << 20 | scenario << 24:x}'   # cfbench reads hexadecimal
                    steps = [f'{syms["setup_grain"]:x}:{arg}'] + [f'{syms["render_grain"]:x}:{arg}'] * a.blocks
                    out = run([a.cfbench, binary, '40001000', *steps]).stdout
                    counts = [int(n) for _, n in re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions', out)][1:]
                    assert len(counts) == a.blocks, out[-400:]
                    costs.setdefault(name, {}).setdefault(f'AMNT {amnt} {case}', {})[note] = dict(
                        mean=round(sum(counts) / len(counts)), max=max(counts))
        print(name + ':')
        for k, v in costs[name].items():
            print('   ', k.ljust(26), '  '.join(f'note {n}: mean {c["mean"]:6d} max {c["max"]:6d}' for n, c in v.items()))
    (a.out / 'results.json').write_text(json.dumps(dict(ok=True, block_instructions=costs, hardware_cycles=False),
                                                   indent=2) + '\n')
    print('PASS: instruction counts written; no device access')


if __name__ == '__main__':
    main()
