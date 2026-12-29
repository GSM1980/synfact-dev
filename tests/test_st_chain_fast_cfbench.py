"""chain-fast-st against the native drive, multimode, SWARM and CHORD, in analog-emu's cfbench.

Built with the bank's compiler and flags and linked after a core build's AUDIO
image (audio.bin), so that the native routines are the device's own. Random
blocks in a row, each from the state the last one left: every output sample,
every word of kept state, the accumulators and the MACSR's mode must be the
native's. It also counts the cases, so that no shortcut goes unvisited, checks
the initializer and what it refuses, and prints instruction counts (not
cycles). The stereo tracks beside this module: test_st_stereo_natives_emu.py.

  python tests/test_st_chain_fast_cfbench.py --core <core build folder> --cfbench <cfbench executable>
"""
import argparse, os, shutil, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
from test_st_filters_cfbench import Image                                   # noqa: E402
from elekloader.devices.syntakt import DEVICE                               # noqa: E402


def voices(work, a):
    """SY SWARM's and SY CHORD's renders: the samples, the voice's words, the accumulators and the mode."""
    im = Image(work, (a.core / 'audio.bin').read_bytes(), a.cfbench, 'tests/st_voices_check.c', ['mods/chain-fast-st/voices.s'])

    def one(job):
        calls, _ = im.run(('check_voice', job[0], 40, job[1]), *[('visited', i) for i in range(16)], ('heard', 0), ('heard', 1), ('depth',))
        got = [c[0] for c in calls]
        return job[0], got[0], got[1:17], got[17:]
    with ThreadPoolExecutor(4) as pool:
        rows = list(pool.map(one, [(w, s) for s in (1, 77, 4242, 90001) for w in (0, 1)]))
    seen = [sum(r[2][i] for r in rows) for i in range(16)]
    # a comparison of silence proves nothing: most samples must be a sound's
    sound = {w: [sum(r[3][i] for r in rows if r[0] == w) for i in (0, 1)] for w in (0, 1)}
    deepest = max(r[3][2] for r in rows)
    print('heard: SWARM %d of %d samples; CHORD %d of %d, its operators %d of %d; SWARM\'s own deepest modulation %08x'
          % (sound[1][0], 32 * seen[0], sound[0][0], 8 * seen[8], sound[0][1], 32 * seen[8], deepest))
    assert sound[1][0] > 24 * seen[0] and sound[0][0] > 6 * seen[8] and sound[0][1] > 20 * seen[8], 'mostly silence was compared'
    assert deepest < 0x3c000000, 'SWARM itself would go to the native'
    print('SWARM: %d blocks, %d differing words; to the native %d, gains moving %d, no modulation %d, sines only %d, sines and noise %d; still operators %d'
          % (seen[0], sum(r[1] for r in rows if r[0]), *seen[1:7]))
    print('CHORD: %d operators, %d differing words; wave up %d, down %d, changed %d, held %d; weights moving %d, two waves %d, one %d; still operators %d'
          % (seen[8], sum(r[1] for r in rows if not r[0]), *seen[9:16], seen[7]))
    assert all(seen), 'a case was not visited'
    assert not any(r[1] for r in rows), 'SWARM or CHORD'
    for w, name in ((1, 'SWARM'), (0, 'CHORD')):
        for value in (0, 0x4000):
            n = [im.run(('prepare_voice', w, value), ('bench_voice', w, k))[0][-1][1] for k in range(3)]
            print('%s, a held note, every parameter %3d: native %5d, here %5d instructions' % (name, value >> 8, n[1] - n[0], n[2] - n[0]))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--core', type=Path, required=True)
    p.add_argument('--cfbench', default=os.environ.get('CFBENCH'))
    a = p.parse_args()
    if not a.cfbench or not Path(a.cfbench).is_file() or not shutil.which(os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix']) + 'gcc'):
        print('SKIPPED: needs cfbench and the m68k compiler'); sys.exit(2)
    with tempfile.TemporaryDirectory() as tmp:
        voices(Path(tmp) / 'v', a)
        im = Image(Path(tmp) / 'w', (a.core / 'audio.bin').read_bytes(), a.cfbench,
                   'tests/st_chain_fast_check.c', ['mods/chain-fast-st/voices.c', 'mods/chain-fast-st/kernels.s', 'mods/chain-fast-st/voices.s'])
        counts = [('visited', i) for i in range(16)]

        def one(job):
            name, seed = job
            calls, _ = im.run((name, 60 if name == 'check_drive' else 12, seed), *counts)
            return name, calls[0][0], [c[0] for c in calls[1:]]
        with ThreadPoolExecutor(4) as pool:
            rows = list(pool.map(one, [(n, s) for s in (1, 77, 4242, 90001) for n in ('check_drive', 'check_multimode')]))
        for name in ('check_drive', 'check_multimode'):
            bad = sum(b for n, b, _ in rows if n == name)
            seen = [sum(s[i] for n, _, s in rows if n == name) for i in range(16)]
            if name == 'check_drive':
                print('drive: %d blocks, %d differing words; blocks with 0..8 tracks on: %s; wet tails %d'
                      % (sum(seen[:9]), bad, seen[:9], seen[9]))
                assert all(seen[:10]), 'a case was not visited'
            else:
                print('multimode: %d track blocks, %d differing words; second stage skipped %d, run %d, run to fade %d; '
                      'coefficients moving %d, still %d; a still track\'s own path: LP %d, HP and OFF %d, EQ %d, not taken %d'
                      % (sum(seen[7:10]) + seen[15], bad, *seen[10:15], *seen[7:10], seen[15]))
                assert all(seen[7:16]), 'a case was not visited'
            assert bad == 0, name
        assert im.run(('check_notice',))[0][0][0] == 0, 'a notice changed something'
        got = [im.run(('check_init', k))[0][0][0] for k in range(4)]
        assert got == [7, 6, 1, 5], 'initializer: %s' % got
        base = lambda name, *x: im.run(*x[:-1], (name, *x[-1]))[0][-1][1]
        for on, label in ((0, 'all off'), (1, 'one on'), (0x0f, 'four on'), (0x55, 'four on, one a pair'), (0xff, 'eight on')):
            n = [im.run(('bench_drive', w, on))[0][0][1] for w in range(3)]
            print('drive, 8 tracks, %-20s native %5d, here %5d instructions' % (label, n[1] - n[0], n[2] - n[0]))
        for t, label in ((0, 'LP'), (1, 'HP'), (2, 'EQ 1'), (7, 'OFF')):
            def cost(w, move):
                xs = [0x30000000 + 0x08000000 * i * move for i in range(4)]
                return im.run(('prepare', t), *[('bench_multimode', w, x) for x in xs])[0][-1][1]
            zero = im.run(('bench_multimode', 0, 0))[0][0][1]
            print('multimode, one track, %-5s still: native %4d, here %4d; moving: native %4d, here %4d'
                  % (label, *(cost(w, m) - zero for m in (0, 1) for w in (1, 2))))
    print("PASS: chain-fast-st gives the natives' words")


if __name__ == '__main__':
    main()
