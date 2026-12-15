"""Performance FX: MASHUP's arrow sets saved with each Kit, on a 32-bit host.

Builds tests/test_st_perffx_kitsets.c (mods/perffx-st/mashup/kitsets.c) with a
host C compiler that makes 32-bit pointers (i686) and runs it. No firmware.

    python tests/test_st_perffx_kitsets.py --cc <i686 clang>
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', type=Path, required=True)
    cc = parser.parse_args().cc
    with tempfile.TemporaryDirectory() as w:
        exe = Path(w) / 'kitsets.exe'
        subprocess.run([str(cc), '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'elekloader/sdk/include'),
                        '-Wl,--large-address-aware', str(ROOT / 'tests/test_st_perffx_kitsets.c'), '-o', str(exe)],
                       check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
