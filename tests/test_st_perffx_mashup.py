"""Performance FX page 2 (MASHUP): the engine's host test, twice.

Compiles tests/test_st_perffx_mashup.c with a host C compiler, as it is and
with MU_FRAME_BY_FRAME (every frame through the voice, no rendering by runs),
runs both and checks that both pass with the same output checksum. No
firmware or instrument access.

    python tests/test_st_perffx_mashup.py [--cc clang]
"""
import argparse, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--cc', default=shutil.which('cc') or shutil.which('clang') or shutil.which('gcc'))
    args = a.parse_args()
    if not args.cc:
        print('SKIP: no host C compiler'); return
    sums = []
    with tempfile.TemporaryDirectory() as w:
        for label, defines in (('fast path', []), ('frame by frame', ['-DMU_FRAME_BY_FRAME'])):
            exe = Path(w) / ('mashup-%d%s' % (len(sums), '.exe' if os.name == 'nt' else ''))
            subprocess.run([args.cc, '-O2', '-Wall', '-Wextra', '-Werror', *defines,
                            str(ROOT / 'tests/test_st_perffx_mashup.c'), '-o', str(exe), '-lm'], check=True)
            r = subprocess.run([str(exe)], capture_output=True, text=True)
            print(r.stdout, end='')
            if r.returncode:
                sys.exit('FAIL: %s' % label)
            sums.append(re.search(r'checksum ([0-9a-f]{8})', r.stdout).group(1))
    if sums[0] != sums[1]:
        sys.exit('FAIL: the rendering by runs differs from frame-by-frame rendering (%s, %s)' % tuple(sums))
    print('PASS: the rendering by runs gives the same frames as frame-by-frame rendering')


if __name__ == '__main__':
    main()
