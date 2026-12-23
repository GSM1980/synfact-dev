# SPDX-License-Identifier: GPL-2.0-or-later
"""MD KIT against another version of itself: the same output, sample for sample.

    python tests/test_md_st_same.py --reference <git revision or folder> [--voices trx_ma,efm_cy]
        [--blocks 600] [--seeds 4]

For a change that must not change the sound (tests/test_md_st.py compares the voices
with mdkit's). Both versions of mods/md-st are built for the AUDIO CPU as the bank
builds them, with the EMAC, and run in analog-emu (--cfbench, default $MD_CFBENCH or
$CFBENCH): each of the 30 voices, one track, through random scores of notes and knob
turns (tests/md_st_same_bench.c). Every 32-sample block's hash must be equal. It also
prints each voice's instructions a block, before and now. A voice that ends silent in
every score is reported. Without the compiler (--sgdk, default $SGDK_BIN) or cfbench it
prints SKIPPED and exits 2. No device access.
"""
import argparse
import io
import json
import os
import subprocess
import sys
import tarfile
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
BASE = 0x40100000


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode: raise SystemExit('%s\n%s' % (' '.join(map(str, cmd)), r.stderr[-3000:]))
    return r.stdout


def build(tree, work, sgdk, cflags, env):
    tool = lambda n: str(Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    mod = tree / 'mods/md-st'
    work.mkdir(parents=True)
    ld = work / 'cf.ld'
    ld.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                  '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % BASE)
    sources = [mod / s for s in json.loads((mod / 'mod.json').read_text(encoding='utf-8'))['smz']['audio']['sources']
               if s != 'audio/md.c' and '/layout/' not in s]
    harness = ROOT / 'tests/md_st_same_bench.c'

    def compile_(at):
        i, source = at
        obj = work / ('%d.o' % i)
        if source.suffix == '.s': run([tool('as'), '-mcpu=54415', source, '-o', obj], env=env)
        else:
            run([tool('gcc'), *cflags, '-DMD_SAME_TRACK="%s"' % (tree / 'tests/md_st_track_bench.c').as_posix(),
                 '-I', tree / 'elekloader/sdk/include', '-I', mod / 'audio', '-I', mod, '-c', source, '-o', obj], env=env)
        return obj
    with ThreadPoolExecutor(4) as pool: objs = list(pool.map(compile_, enumerate([harness, *sources])))
    run([tool('ld'), '--no-warn-rwx-segments', '-T', ld, '-o', work / 'same.elf', *objs], env=env)
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', work / 'same.elf', work / 'same.bin'], env=env)
    syms = {p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), work / 'same.elf'], env=env).splitlines()) if len(p) == 3}
    return work / 'same.bin', syms


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--reference', required=True)
    p.add_argument('--voices')
    p.add_argument('--blocks', type=int, default=600)
    p.add_argument('--seeds', type=int, default=4)
    p.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    p.add_argument('--cfbench', default=os.environ.get('MD_CFBENCH') or os.environ.get('CFBENCH'))
    a = p.parse_args()
    if not a.sgdk or not a.cfbench or not Path(a.cfbench).is_file():
        print('SKIPPED: needs --sgdk (SGDK_BIN) and --cfbench (MD_CFBENCH)'); sys.exit(2)
    from elekloader.devices.syntakt import DEVICE
    cflags = [*DEVICE.toolchain['cflags'], '-fno-jump-tables']
    env = dict(os.environ, GCC_EXEC_PREFIX=str(a.sgdk).rstrip('/\\') + '/', PATH=str(a.sgdk) + os.pathsep + os.environ['PATH'])
    sys.path.insert(0, str(ROOT / 'mods/md-st/tools'))
    import md_port
    names = list(md_port.VOICES)
    want = a.voices.split(',') if a.voices else names
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        old = Path(a.reference)
        if not (old / 'mods/md-st').is_dir():
            data = subprocess.run(['git', '-C', str(ROOT), 'archive', a.reference, 'mods/md-st', 'elekloader', 'tests'],
                                  capture_output=True)
            if data.returncode: raise SystemExit(data.stderr.decode())
            old = tmp / 'tree'
            tarfile.open(fileobj=io.BytesIO(data.stdout)).extractall(old, filter='data')
        images = [build(tree, tmp / tag, a.sgdk, cflags, env) for tree, tag in ((old, 'old'), (ROOT, 'new'))]

        def play(at):
            image, voice = at
            bin_, syms = images[image]
            out = run([a.cfbench, bin_, '%x' % BASE] + [s for k in range(a.seeds) for s in
                      ('%x:%x,%x,%x' % (syms['same_run'], names.index(voice), 0x1234567 * (k + 1), a.blocks), '%x' % syms['same_live'])]
                      + ['%x' % syms['bench_emac_status']])
            calls = [(int(l.split('-> d0 ')[1].split(':')[0], 16), int(l.split(': ')[1].split()[0]))
                     for l in out.splitlines() if l.startswith('call ')]
            if calls[-1][0] != 1: raise SystemExit("md.c's EMAC self-test did not pass")
            return calls[:-1:2], sum(c[0] for c in calls[1:-1:2])
        with ThreadPoolExecutor(6) as pool: results = list(pool.map(play, [(i, v) for v in want for i in (0, 1)]))
        failed = []
        for k, voice in enumerate(want):
            (before, _), (now, live) = results[2 * k:2 * k + 2]
            same = [x[0] == y[0] for x, y in zip(before, now)]
            cost = [sum(c for _, c in r) / (a.blocks * a.seeds) for r in (before, now)]
            print('%-8s %s  instructions a block %6.0f -> %6.0f (%+.1f %%)%s' % (voice, 'same' if all(same) else 'DIFFERENT in %d of %d scores' % (
                same.count(False), len(same)), *cost, 100 * (cost[1] / cost[0] - 1), '' if live else '  (ends silent in every score)'))
            if not all(same): failed.append(voice)
        print('FAIL: ' + ', '.join(failed) if failed else 'PASS: %d voices, the same words in %d blocks each' % (len(want), a.blocks * a.seeds))
        sys.exit(bool(failed))


if __name__ == '__main__': main()
