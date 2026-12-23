# SPDX-License-Identifier: GPL-2.0-or-later
"""FM TONE's AUDIO code against another version of itself: the same words.

    python tests/test_st_fm_same.py --reference <git revision or folder> [--blocks 1500] [--seeds 6]

For a change that must not change the sound. Both run in analog-emu (--cfbench,
default $CFBENCH), which models the EMAC:

- each operator of mods/fm-tone-st/operators.s against the imported kernel it stands
  for, and its mixer with the output stage, on random and extreme states: outputs,
  state, accumulators;
- the whole engine of both versions (one track: update, then render) through random
  scores of notes, releases and knob turns over every control: each block's output
  and state. It also prints the instructions of a block, before and now.

It needs mods/fm-tone-st/imported (docs/SYNTAKT-BUILD.md), the compiler (--sgdk,
default $SGDK_BIN) and cfbench; without them it prints SKIPPED and exits 2. The
reference must use the same imported files. No device access.
"""
import argparse
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
BASE = 0x42000000
OPERATORS = ('one wave, inputs', 'two waves, inputs', 'one wave, feedback', 'two waves, feedback')


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode: raise SystemExit('%s\n%s' % (' '.join(map(str, cmd)), (r.stderr or r.stdout)[-3000:]))
    return r.stdout


def build(tree, work, sgdk, cflags, env):
    tool = lambda n: str(Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    mod = tree / 'mods/fm-tone-st'
    work.mkdir(parents=True)
    names = json.loads((mod / 'mod.json').read_text(encoding='utf-8'))['smz']['audio']['sources']
    objs = []
    for i, source in enumerate([ROOT / 'tests/fm_same_bench.c', *(mod / n for n in names)]):
        obj = work / ('%d.o' % i)
        if source.suffix == '.s': run([tool('as'), '-mcpu=54415', source.name, '-o', obj.resolve()], env=env, cwd=source.parent)
        else:
            extra = ['-DFM_OPERATORS'] if not i and 'operators.s' in names else []
            run([tool('gcc'), *cflags, *extra, '-DFM_EXTENDED=same_extended', '-Wno-implicit-function-declaration', '-Wno-int-conversion',
                 '-I', tree / 'elekloader/sdk/include', '-I', mod, '-c', source, '-o', obj], env=env)
        objs.append(obj)
    ld = work / 'cf.ld'
    ld.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                  '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % BASE)
    run([tool('ld'), '--no-warn-rwx-segments', '-T', ld, '-o', work / 'same.elf', *objs], env=env)
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', work / 'same.elf', work / 'same.bin'], env=env)
    syms = {p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), work / 'same.elf'], env=env).splitlines()) if len(p) == 3}
    return work / 'same.bin', syms


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--reference', required=True)
    p.add_argument('--blocks', type=int, default=1500)
    p.add_argument('--seeds', type=int, default=6)
    p.add_argument('--cases', type=int, default=3000)
    p.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    p.add_argument('--cfbench', default=os.environ.get('CFBENCH'))
    a = p.parse_args()
    imported = ROOT / 'mods/fm-tone-st/imported'
    if not a.sgdk or not a.cfbench or not Path(a.cfbench).is_file() or not (imported / 'dsp.text.bin').is_file():
        print('SKIPPED: needs --sgdk (SGDK_BIN), --cfbench (CFBENCH) and mods/fm-tone-st/imported'); sys.exit(2)
    from elekloader.devices.syntakt import DEVICE
    cflags = [*DEVICE.toolchain['cflags'], '-fno-jump-tables']
    env = dict(os.environ, GCC_EXEC_PREFIX=str(a.sgdk).rstrip('/\\') + '/', PATH=str(a.sgdk) + os.pathsep + os.environ['PATH'])

    def bench(image, *calls):
        out = run([a.cfbench, image, '%x' % BASE, *calls])
        return [(int(l.split('-> d0 ')[1].split(':')[0], 16), int(l.split(': ')[1].split()[0]))
                for l in out.splitlines() if l.startswith('call ')]
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        old = Path(a.reference)
        if not (old / 'mods/fm-tone-st').is_dir():
            data = subprocess.run(['git', '-C', str(ROOT), 'archive', a.reference, 'mods/fm-tone-st', 'elekloader/sdk/include'],
                                  capture_output=True)
            if data.returncode: raise SystemExit(data.stderr.decode())
            old = tmp / 'tree'
            tarfile.open(fileobj=io.BytesIO(data.stdout)).extractall(old, filter='data')
            shutil.copytree(imported, old / 'mods/fm-tone-st/imported')
        with ThreadPoolExecutor(2) as pool:
            (before, bs), (now, ns) = pool.map(lambda x: build(x[0], tmp / x[1], a.sgdk, cflags, env), [(old, 'old'), (ROOT, 'new')])

        def operator(which):
            return bench(now, '%x:%x,%x,%x' % (ns['check_op'], which, a.cases, 0x5eed + which),
                         *['%x:%x' % (ns['seen_count'], i) for i in range(10)])

        def score(k):
            call = '%x,%x,%x,%x' % (k % 8, 0x1234567 * (k + 1), a.blocks, k & 1)
            return [bench(image, '%x:%s' % (s['same_run'], call), '%x' % s['same_live'], '%x' % s['same_peak']) for image, s in ((before, bs), (now, ns))]
        with ThreadPoolExecutor(4) as pool:
            output = pool.submit(bench, now, '%x:%x,%x' % (ns['check_out'], a.cases, 0xabcd))
            operators, scores = list(pool.map(operator, range(4))), list(pool.map(score, range(a.seeds)))
        for which, r in enumerate(operators):
            word, seen = r[0][0], [x[0] for x in r[1:]]
            print('operator, %-20s %5d blocks, %d differing words; inputs at work 0/1/2: %s (only the second %d), their gains still/moving %s, '
                  'feedback off/on %s, weights still/moving %s' % (OPERATORS[which] + ':', word & 0xffff, word >> 16, seen[:3], seen[3], seen[4:6], seen[6:8], seen[8:10]))
            assert all(seen[:6]) if which < 2 else all(seen[6:8])
            assert not which & 1 or all(seen[8:10])
            failed |= word >> 16 != 0
        word = output.result()[0][0]
        print('mixer and output:         %5d blocks, %d differing words, every algorithm' % (word & 0xffff, word >> 16))
        failed |= word >> 16 != 0
        for k, (x, y) in enumerate(scores):
            same = x[0][0] == y[0][0]
            print('score %d, track %d, %s: %s; instructions a block %.0f -> %.0f%s' % (k, k % 8 + 1, 'knobs at notes' if k & 1 else 'knobs moving',
                  'same' if same else 'DIFFERENT', x[0][1] / a.blocks, y[0][1] / a.blocks, '; %d blocks sound, peak %08x' % (y[1][0], y[2][0])))
            failed |= not same
            assert y[1][0] > a.blocks // 3, 'a silent score proves nothing'
    print('FAIL' if failed else 'PASS: the same words')
    sys.exit(bool(failed))


if __name__ == '__main__': main()
