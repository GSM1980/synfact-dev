# SPDX-License-Identifier: GPL-2.0-or-later
"""SP GRAIN (mods/grain-st): the engine built for the host and checked block by
block (tests/grain_st_host.c: reads inside the sample, headroom, AMNT, OSC
overlap, SYNC timing, RAND density, PAN, DIR, SCAN, pitch and window), the
AUDIO glue with the firmware boundaries substituted (tests/grain_st_audio_host.c:
the trig's ramp, PAN going up), and the descriptor's shape. No device, no
firmware.

    python tests/test_grain_st.py --cc "$LLVM_MINGW_BIN/i686-w64-mingw32-clang.exe" --out out/grain-st-tests
"""
import argparse
import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods' / 'grain-st'


def check_descriptor():
    src = (MOD / 'main.c').read_text(encoding='utf-8')
    m = re.search(r'grain_machine=\{73,(\d+),"([^"]+)","([^"]+)","SYN",grain_controls,ST_MACHINE_NO_INIT,44,11,(\d+)\}', src)
    assert m, 'descriptor'
    assert m.group(1) == '15' and m.group(2) == 'SP GRAIN' and m.group(3) == 'GRAIN', m.groups()
    assert '#define GRAIN_TYPE 73u' in src
    labels = re.findall(r'(?:P\(|\{)"([A-Z.-]+)","', src.split('grain_controls[15]={')[1].split('};')[0])
    # Control 6 (Sound word 1a, the native drive's mix) is hidden and 0..0; SPRD is control 14.
    assert labels == ['TUNE', 'DENS', 'SIZE', 'SAMP', 'POS', 'SCAN', '-', 'PAN',
                      'AMNT', 'DIR', 'FADE', 'SHAP', 'MODE', 'TMPO', 'SPRD'], labels
    assert '{"-","NONE",0,0,0,0x13}' in src
    assert '0,1,2,3,4,5,14,7,\n    8,9,10,11,12,0xffffffffu,0xffffffffu,0xffffffffu' in src, 'layout: G = SPRD, F/G/H empty'
    audio = (MOD / 'audio.c').read_text(encoding='utf-8')
    # AUDIO's defaults for the extended controls are the descriptor's (AMNT 4, DIR 100%, FADE 127, SHAP 64, RAND, SPRD 0).
    assert 'grain_ext_default[GR_EXT]={0x0400,0x7f00,0x7f00,0x4000,0,GR_TEMPO_DEFAULT,0}' in audio
    assert '((unsigned short *)params)[0x1a]=0;' in audio, 'the native drive kept dry'
    for line in ('{"AMNT","GRAIN AMOUNT",0x0100,0x0700,0x0400,0x13}', 'P("DIR","DIRECTION",0x7f00,0x7f00)',
                 '{"FADE","WINDOW FADE",0x0100,0x7f00,0x7f00,0x13}', 'P("SHAP","WINDOW SHAPE",0x7f00,0x4000)',
                 'P("MODE","PLAY MODE",0x0200,0)'):
        assert line in src, line
    manifest = json.loads((MOD / 'mod.json').read_text(encoding='utf-8'))
    assert manifest['resources']['names'] == ['machine:73']
    assert manifest['smz']['machines'][0]['descriptor'] == 'grain_machine'
    table = (ROOT / 'docs' / 'ADAPTING.md').read_text(encoding='utf-8')
    assert '| 73 | SP GRAIN | `mods/grain-st` |' in table


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cc', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    check_descriptor()
    exe = out / 'grain-host.exe'
    subprocess.run([a.cc, '-O2', '-Wall', '-Werror', '-I', str(ROOT / 'elekloader/sdk/include'), str(ROOT / 'tests/grain_st_host.c'), str(MOD / 'engine.c'),
                    '-o', str(exe)], check=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout, end='')
    assert run.returncode == 0 and run.stdout.strip().endswith('ok'), 'engine checks failed'
    # The input module's init against the service version the core grants it.
    exe = out / 'grain-input-host.exe'
    subprocess.run([a.cc, '-O2', '-Wall', '-Werror', '-I', str(ROOT / 'elekloader/sdk/include'),
                    str(ROOT / 'tests/grain_st_input_host.c'), '-o', str(exe)], check=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout, end='')
    assert run.returncode == 0 and run.stdout.startswith('ok'), 'input module init'
    # audio.c with only the firmware boundaries substituted: the trig's ramp and
    # PAN going up with seven grains.
    exe = out / 'grain-audio-host.exe'
    subprocess.run([a.cc, '-O2', '-Wall', '-Werror', '-I', str(ROOT / 'elekloader/sdk/include'),
                    str(ROOT / 'tests/grain_st_audio_host.c'), str(MOD / 'engine.c'), '-o', str(exe)], check=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout, end='')
    assert run.returncode == 0 and run.stdout.startswith('ok'), 'AUDIO glue'
    print('PASS: SP GRAIN engine (no read outside the sample in 400 random scenarios x 300 blocks, mono and '
          'stereo samples; headroom; AMNT 1..7, 4 with PAN, the 5 ms cut when PAN goes up; OSC overlap frame-exact; SYNC 1/16 at 120 BPM every 6000 frames; '
          'RAND DENS 0; PAN 0 mono; PAN, DIR, SCAN, pitch, window), the AUDIO glue (the trig ramp, PAN going up '
          'stays mono until four grains) and descriptor')


if __name__ == '__main__':
    main()
