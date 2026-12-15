"""Build/check the real beat-repeat engine on host and analog-emu; no device IO.

Needs SGDK_BIN, ELEKLOADER_CROSS (empty for SGDK's unprefixed tools),
GCC_EXEC_PREFIX, CFBENCH and --cc (native clang). Outputs stay under --out.
Counts are instructions, never hardware cycles or a claimed CPU percentage.
"""
import argparse
import hashlib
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
from elekloader.sdk.syntakt.audio import audit, audit_functions

# cfbench's stack starts at 0x407f0000. Place both PCM buffers above it.
BASE = 0x41000000


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cc', required=True)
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

    sources = ['mods/perffx-st/beat-repeat/engine.c', 'mods/perffx-st/beat-repeat/control.c', 'tests/test_st_beat_repeat.c']
    host = a.out / 'host.exe'
    run([a.cc, '-O2', '-Wall', '-Wextra', '-Werror', '-DBR_HOST', '-DBR_PORTABLE',
         '-DBR_CAPACITY=256', *sources, '-o', host])
    host_result = run([host]).strip()
    print('PASS host:', host_result, flush=True)

    def build(label, capacity):
        folder = a.out / label
        folder.mkdir()
        objects = []
        for i, source in enumerate(sources):
            obj = folder / f'c{i}.o'
            run([tool('gcc'), *DEVICE.toolchain['cflags'], '-fno-jump-tables',
                 f'-DBR_CAPACITY={capacity}', '-c', source, '-o', obj])
            objects.append(obj)
        for i, source in enumerate(('mods/perffx-st/beat-repeat/kernels.s', 'tests/st_stereo_cfbench.s')):
            obj = folder / f's{i}.o'
            run([tool('as'), '-mcpu=54415', '--defsym', f'BR_CAPACITY={capacity}', source, '-o', obj])
            objects.append(obj)
        script = folder / 'image.ld'
        script.write_text(f'SECTIONS {{ .image {BASE:#x} : ' + '{ *(.text*) *(.rodata*) *(.data*) '
                          'BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) } }\n')
        exe, binary = folder / 'image.elf', folder / 'image.bin'
        run([tool('ld'), '--emit-relocs', '-T', script, '-o', exe, *objects])
        run([tool('objcopy'), '-O', 'binary', '-j', '.image', exe, binary])
        e = Elf.load(exe)
        symbols = {s.name: s.value for s in e.symbols if s.name}
        functions = audit_functions(e, '.image', BASE)
        # Assembly functions also carry sizes; include their actual bytes.
        assert {'br_engine_process', 'br_engine_work', 'br_copy_block', 'br_copy_frames'} <= functions.keys()
        return binary, symbols, functions

    def calls(binary, steps):
        result = run([a.cfbench, binary, f'{BASE:x}', *steps])
        values = [(int(v, 16), int(n)) for v, n in re.findall(r'-> d0 ([0-9a-f]+): (\d+) instructions', result)]
        assert len(values) == len(steps), result
        return values

    binary, symbols, checked = build('exact', 256)
    checks = {}
    for name in ('br_test_control', 'br_test_engine', 'br_test_abi'):
        value, instructions = calls(binary, [f'{symbols[name]:x}'])[0]
        assert value == 0, (name, value)
        checks[name] = instructions
        print('PASS ColdFire:', name, flush=True)
    # Negative control: corrupt only the fixed assembly capture/copy entry.
    bad = a.out / 'missing-capture.bin'
    data = bytearray(binary.read_bytes())
    at = symbols['br_engine_process'] - BASE
    data[at:at+2] = bytes.fromhex('4e75')
    bad.write_bytes(data)
    assert calls(bad, [f"{symbols['br_test_engine']:x}"])[0][0] != 0

    binary, symbols, functions = build('production', 1310720)
    counts = {}
    modes = ['capture', 'steady_repeat', 'snapshot_evacuation', 'loop_seam', 'new_gesture', 'release']
    for mode, label in enumerate(modes):
        args = f"{symbols['br_probe_state']:x},{symbols['br_probe_bus']:x}"
        prepare = f"{symbols['br_probe_prepare']:x}:{mode:x}"
        fast = calls(binary, [prepare, f"{symbols['br_engine_process']:x}:{args}"])[1][1]
        reference = calls(binary, [prepare, f"{symbols['br_engine_work']:x}:{args}"])[1][1]
        if mode == 0:
            assert fast < reference, (fast, reference)
        counts[label] = dict(optimized_entry=fast, c_worker_entry=reference)
        print('COUNTS', label, counts[label], flush=True)
    effects = {}
    for effect, name in enumerate(('scatter','brake','crush_gate','spinback','stutter'),1):
        effects[name]={}
        for case, label in enumerate(('steady','edge')):
            prepare=f"{symbols['br_probe_prepare_fx']:x}:{effect:x},{case:x}"
            replay=f"{symbols['br_engine_replay']:x}:{args}"
            effects[name][label]=calls(binary,[prepare,replay])[1][1]
        print('PUNCH-IN',name,effects[name],flush=True)
    source_sha256 = {name: hashlib.sha256((ROOT/name).read_bytes()).hexdigest()
                     for name in sources+['mods/perffx-st/beat-repeat/kernels.s', 'tests/st_stereo_cfbench.s']}
    result = dict(ok=True, host=host_result, exact_checks=checks, production_counts=counts,punch_in_counts=effects,
                  source_sha256=source_sha256, instruction_audit=functions, device_access=False,
                  limits=['Instructions exclude callback/core dispatch and are not cycles or physical CPU percentages.',
                          'No real cache, DDR/DMA contention, codec latency or analog-output control is measured.'])
    (a.out/'results.json').write_text(json.dumps(result, indent=2)+'\n')


if __name__ == '__main__':
    main()
