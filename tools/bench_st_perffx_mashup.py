"""Count the ColdFire instructions of one MASHUP block (Performance FX page 2).

Builds mods/perffx-st/mashup/mashup.c with the Beat Repeat ring at its
production capacity and tests/st_perffx_mashup_probe.c, then runs one block
per case on analog-emu's cfbench. No device IO.

Needs SGDK_BIN, ELEKLOADER_CROSS (empty for SGDK's unprefixed tools),
GCC_EXEC_PREFIX and CFBENCH. Counts are instructions, not cycles or a CPU
percentage; the cases are the probe's (see its comment).

    python tools/bench_st_perffx_mashup.py --out <new folder>
"""
import argparse
import json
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
CASES = ('armed (live)', '1/16 repeat', '1/16 repeat, replacement block', 'PITCH DOWN 1/8', 'SCRAMBLE',
         'BACKSPIN', 'HALF TIME', '1/16 + FILTER, CRUSH, MIX 70', 'REV 1/16', 'start of a 1/16 (crossfade)')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cfbench', default=os.environ.get('CFBENCH'), required=not os.environ.get('CFBENCH'))
    p.add_argument('--out', type=Path, required=True)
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

    objects = []
    for i, source in enumerate(('mods/perffx-st/beat-repeat/engine.c', 'mods/perffx-st/mashup/mashup.c',
                                'tests/st_perffx_mashup_probe.c')):
        obj = a.out / f'c{i}.o'
        run([tool('gcc'), *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-c', source, '-o', obj])
        objects.append(obj)
    for i, source in enumerate(('mods/perffx-st/beat-repeat/kernels.s', 'mods/perffx-st/mashup/steady.s')):
        obj = a.out / f's{i}.o'
        run([tool('as'), '-mcpu=54415', '--defsym', 'BR_CAPACITY=1310720', source, '-o', obj])
        objects.append(obj)
    script = a.out / 'image.ld'
    script.write_text(f'SECTIONS {{ .image {BASE:#x} : ' + '{ *(.text*) *(.rodata*) *(.data*) '
                      'BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) } }\n')
    exe, binary = a.out / 'image.elf', a.out / 'image.bin'
    run([tool('ld'), '-T', script, '-o', exe, *objects])
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', exe, binary])
    symbols = {s.name: s.value for s in Elf.load(exe).symbols if s.name}

    counts = {}
    for case, label in enumerate(CASES):
        native = 0 if case == 2 else 1
        out = run([a.cfbench, binary, f'{BASE:x}', f"{symbols['mu_probe_prepare']:x}:{case:x}",
                   f"{symbols['mu_probe_block']:x}:{native:x}"])
        values = [(int(v, 16), int(n)) for v, n in re.findall(r'-> d0 ([0-9a-f]+): (\d+) instructions', out)]
        assert len(values) == 2, out
        assert values[0][0] != 0xbad, label
        counts[label] = values[1][1]
        print(f'{label:34} {values[1][1]:6} instructions a block', flush=True)
    (a.out / 'results.json').write_text(json.dumps(dict(ok=True, instructions_per_block=counts, device_access=False,
        limits=['Instructions of mu_block only; not cycles, cache misses or a CPU percentage.']), indent=2) + '\n')


if __name__ == '__main__':
    main()
