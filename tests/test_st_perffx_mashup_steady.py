"""MASHUP's steady block on ColdFire: the assembly against the C.

Builds tests/st_perffx_mashup_steady.c with mods/perffx-st/mashup/mashup.c
three times (mashup/steady.s; steady() in C, MU_NO_ASM; and frame by frame,
MU_FRAME_BY_FRAME), runs random page-2 play on analog-emu's cfbench, playing
and stopped, with tempo changes and replacement blocks, and requires the same
checksum of every output frame and of the engine's state after every block.
Then it runs beat-repeat/hot.s's br_hot_grid, the grid phase the steady
block gets, against module.c's grid_phase() on random sequencer clocks
(tests/st_perffx_hot_grid.c). No device IO.

Needs SGDK_BIN, ELEKLOADER_CROSS (empty for SGDK's unprefixed tools),
GCC_EXEC_PREFIX and CFBENCH.

    python tests/test_st_perffx_mashup_steady.py --out <new folder> [--seeds N]
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk.elf import Elf

BASE = 0x41000000
BUILDS = (('assembly', []), ('C', ['-DMU_NO_ASM']), ('frame by frame', ['-DMU_FRAME_BY_FRAME']))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cfbench', default=os.environ.get('CFBENCH'), required=not os.environ.get('CFBENCH'))
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--seeds', type=int, default=12)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=False)
    prefix = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
    sgdk = Path(os.environ['SGDK_BIN'])

    def run(cmd):
        r = subprocess.run([str(x) for x in cmd], cwd=ROOT, capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(f'{cmd[0]}: {r.stdout}\n{r.stderr}')
        return r.stdout

    def tool(name):
        return sgdk / (prefix + name + ('.exe' if os.name == 'nt' else ''))

    images = {}
    for name, flags in BUILDS:
        folder = a.out / name.replace(' ', '-')
        folder.mkdir()
        objects = []
        for i, source in enumerate(('mods/perffx-st/beat-repeat/engine.c', 'mods/perffx-st/mashup/mashup.c',
                                    'tests/st_perffx_mashup_steady.c')):
            obj = folder / f'c{i}.o'
            run([tool('gcc'), *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-DMU_COUNT_STEADY', *flags,
                 '-c', source, '-o', obj])
            objects.append(obj)
        for i, source in enumerate(('mods/perffx-st/beat-repeat/kernels.s', 'mods/perffx-st/mashup/steady.s')):
            obj = folder / f's{i}.o'
            run([tool('as'), '-mcpu=54415', '--defsym', 'BR_CAPACITY=1310720', source, '-o', obj])
            objects.append(obj)
        script = folder / 'image.ld'
        script.write_text(f'SECTIONS {{ .image {BASE:#x} : ' + '{ *(.text*) *(.rodata*) *(.data*) '
                          'BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) } }\n')
        exe, binary = folder / 'image.elf', folder / 'image.bin'
        run([tool('ld'), '-T', script, '-o', exe, *objects])
        run([tool('objcopy'), '-O', 'binary', '-j', '.image', exe, binary])
        images[name] = (binary, {s.name: s.value for s in Elf.load(exe).symbols if s.name})

    grid = a.out / 'grid'
    grid.mkdir()
    objects = []
    for i, source in enumerate(('mods/perffx-st/beat-repeat/control.c', 'tests/st_perffx_hot_grid.c')):
        obj = grid / f'c{i}.o'
        run([tool('gcc'), *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-c', source, '-o', obj])
        objects.append(obj)
    obj = grid / 's0.o'
    run([tool('as'), '-mcpu=54415', 'mods/perffx-st/beat-repeat/hot.s', '-o', obj])
    objects.append(obj)
    script = grid / 'image.ld'
    script.write_text(f'SECTIONS {{ .image {BASE:#x} : ' + '{ *(.text*) *(.rodata*) *(.data*) '
                      'BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) } }\n')
    exe, binary = grid / 'image.elf', grid / 'image.bin'
    run([tool('ld'), '-T', script, '-o', exe, *objects])
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', exe, binary])
    symbols = {s.name: s.value for s in Elf.load(exe).symbols if s.name}
    out = run([a.cfbench, binary, f'{BASE:x}', f"{symbols['grid_run']:x}:2545f491,{200000:x}",
               f"{symbols['grid_on']:x}:0"])
    bad, on = [int(v, 16) for v in re.findall(r'-> d0 ([0-9a-f]+):', out)]
    print(f'grid phase: {bad} of 200000 random clocks differ from the C ({on} on the grid)')
    failures = int(bad != 0 or on < 20000)

    kinds = [0] * 10
    for seed in range(1, a.seeds + 1):
        seed_value = (seed * 2654435761) & 0xffffffff
        results = {}
        for name, (binary, symbols) in images.items():
            out = run([a.cfbench, binary, f'{BASE:x}', f"{symbols['mu_steady_run']:x}:{seed_value:x},0",
                       f"{symbols['mu_steady_count']:x}:0",
                       *(f"{symbols['mu_steady_peek']:x}:{i:x}" for i in range(170, 180))])
            values = [int(v, 16) for v in re.findall(r'-> d0 ([0-9a-f]+):', out)]
            assert len(values) == 12, out
            results[name] = values
        sums = {name: v[0] for name, v in results.items()}
        kinds = [k + v for k, v in zip(kinds, results['assembly'][2:])]
        hits = results['assembly'][1]
        same = len(set(sums.values())) == 1
        failures += not same or hits == 0 or results['C'][1] != hits
        print(f"seed {seed}: checksum {' '.join(f'{n} {s:08x}' for n, s in sums.items())}; "
              f"{hits} of 12000 blocks steady (C {results['C'][1]})" + ('' if same else '  DIFFERENT'), flush=True)
    labels = ('forwards', 'REV', 'HALF', 'REV + HALF', 'HALF TIME')
    print('steady blocks: ' + ', '.join(f'{l} {kinds[i]} playing / {kinds[i + 5]} stopped' for i, l in enumerate(labels)))
    if any(kinds[i] == 0 for i in range(5)):
        failures += 1
        print('a voice never played steadily while playing')
    if failures:
        sys.exit(f'FAIL: {failures} seeds differ, or no steady block ran')
    print(f'PASS: the steady block in assembly gives the C and frame-by-frame output and state ({a.seeds} seeds)')


if __name__ == '__main__':
    main()
