"""The stereo engine's replacements for native AUDIO calls, against the natives, in analog-emu.

tests/st_stereo_natives_check.c is built with the bank's compiler and flags,
linked after a core build's AUDIO image (audio.bin, which holds the stock
chain routines) and run in analog-emu's cfbench: its ColdFire core models the
EMAC on its physical registers, checked against the Programmer's Reference
Manual, and runs the Syntakt's own DSP program. (The patched Unicorn the other
emulator tests use gets the EMAC's arithmetic wrong in both modes the audio
engine uses, so it cannot judge EMAC code.)

Each check runs the native routine and the replacement on the same random
chain state and buffers and compares every output word; it fails on any
difference, or when the replacement never ran. It prints the instruction
counts of both for one R pass of eight stereo tracks.

Usage: test_st_stereo_natives_emu.py --core <core build folder> --cfbench <cfbench executable>
  (cfbench: analog-emu's target/release/cfbench; or set CFBENCH)
Needs the m68k compiler on PATH (docs/SYNTAKT-BUILD.md). Without cfbench or
the compiler it prints SKIPPED and exits 2. No device access.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk import elf

LOAD, HARNESS = 0x40000400, 0x40100000
CASES = 400
UNIT = {'drive': 'one R pass of 8 stereo tracks', 'voice': 'one stereo track', 'multi': 'one track'}


def skipped(why):
    print('SKIPPED: ' + why)
    sys.exit(2)


def build(work, audio, source, chain_fast=False):
    prefix = os.environ.get('ELEKLOADER_CROSS', DEVICE.toolchain['prefix'])
    if not shutil.which(prefix + 'gcc'):
        skipped('no %sgcc on PATH (docs/SYNTAKT-BUILD.md)' % prefix)
    work = work / Path(source).stem
    work.mkdir()
    obj = work / 'check.o'
    subprocess.run([prefix + 'gcc', *DEVICE.toolchain['cflags'], '-fno-jump-tables', '-Wno-array-bounds',
                    '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(ROOT / source),
                    '-o', str(obj)], check=True)
    script = work / 'check.ld'
    script.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                      '*(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n'
                      % HARNESS)
    exe = work / 'check.elf'
    objects=[str(obj)]
    if Path(source).name in ('st_stereo_natives_check.c','st_sampler_pcm_check.c'):
        for name in ('stereo/multimode.s','audio/voice-tail.s')[Path(source).name=='st_sampler_pcm_check.c':]:
            src=ROOT/'mods/samplers-st'/name;target=work/(src.name+'.o')
            subprocess.run([prefix+'as',*DEVICE.toolchain['asflags'],str(src),'-o',str(target)],check=True)
            objects.append(str(target))
    if chain_fast:
        folder=ROOT/'mods/chain-fast-st'
        for name in json.loads((folder/'mod.json').read_text())['smz_module']['audio']['sources']:
            target=work/(name+'.o')
            args=([prefix+'gcc',*DEVICE.toolchain['cflags'],'-fno-jump-tables','-I',str(ROOT/'elekloader/sdk/include'),'-c']
                  if name.endswith('.c') else [prefix+'as',*DEVICE.toolchain['asflags']])
            subprocess.run([*args,str(folder/name),'-o',str(target)],check=True);objects.append(str(target))
    if Path(source).name=='st_stereo_main_check.c':
        for name in ('resolve-begin.s','main-resolve.c','resolve-end.s','main-kernels.s'):
            src=ROOT/'mods/samplers-st/stereo'/name; target=work/(name+'.o')
            args=([prefix+'gcc',*DEVICE.toolchain['cflags'],'-fno-jump-tables','-I',str(ROOT/'elekloader/sdk/include'),'-c']
                  if src.suffix=='.c' else [prefix+'as',*DEVICE.toolchain['asflags']])
            subprocess.run([*args,str(src),'-o',str(target)],check=True);objects.append(str(target))
    subprocess.run([prefix + 'ld', '-T', str(script), '-o', str(exe), *objects], check=True)
    raw = work / 'check.bin'
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.image', str(exe), str(raw)], check=True)
    e = elf.Elf.load(exe)
    sec = e.section('.image')
    syms = {s.name: s.value for s in e.symbols if s.name and s.shndx == sec.idx}
    if len(audio) > HARNESS - LOAD:
        raise SystemExit('the AUDIO image reaches the harness address')
    image = work / 'image.bin'
    image.write_bytes(audio + bytes(HARNESS - LOAD - len(audio)) + raw.read_bytes())
    return image, syms


def cfbench(tool, image, *steps):
    out = subprocess.run([str(tool), str(image), '%x' % LOAD, *steps], capture_output=True, text=True, timeout=600)
    if out.returncode:
        raise SystemExit('cfbench failed: ' + out.stderr.strip())
    return re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions', out.stdout)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--core', type=Path, required=True)
    ap.add_argument('--cfbench', type=Path, default=os.environ.get('CFBENCH'))
    a = ap.parse_args()
    if not a.cfbench or not Path(a.cfbench).is_file():
        skipped('no cfbench (analog-emu target/release/cfbench; --cfbench or CFBENCH)')
    audio = (a.core / 'audio.bin').read_bytes()
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        image, syms = build(Path(tmp), audio, 'tests/st_stereo_natives_check.c')
        for name in ('drive', 'voice', 'multi'):
            result = cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_' + name], CASES, 0x5eed))
            word = int(result[0][0], 16)
            bad, ran = word >> 16, word & 0xffff
            native, replacement = cfbench(a.cfbench, image, '%x' % syms['bench_%s_native' % name],
                                          '%x' % syms['bench_%s_replacement' % name])
            print('%s: %d cases, replacement ran in %d, %d differing words; %s: native %s, replacement %s '
                  'instructions' % (name, CASES, ran, bad, UNIT[name], native[1], replacement[1]))
            failed |= bad != 0 or ran == 0
        mono = cfbench(a.cfbench, image, '%x:1,1' % syms['check_voice'], '%x' % syms['bench_mono_native'],
                       '%x' % syms['bench_mono_replacement'])
        gain = int(cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_gain'], CASES, 0x5eed))[0][0], 16)
        print('voice gain alone and the row copy: %d cases (%d still), %d differing words' % (CASES, gain & 0xffff, gain >> 16))
        failed |= gain >> 16 != 0 or gain & 0xffff == 0
        print('voice, one mono track: native %s, replacement %s instructions' % (mono[1][1], mono[2][1]))
        # the claim's release: every multimode type's tail falls under the
        # quiet threshold after a burst (exact 0 is not reached by all)
        tails = [int(cfbench(a.cfbench, image, '%x:%x' % (syms['check_tail'], ty))[0][0], 16) for ty in range(9)]
        print('tails after a burst (blocks to quiet / to 0): ' + ', '.join(
            '%s %d/%s' % ('render' if ty == 8 else 'type %d' % ty, w >> 16, 'never' if w & 0xffff == 0xffff else w & 0xffff)
            for ty, w in enumerate(tails)))
        failed |= any(w >> 16 == 0xffff for w in tails)
        # the engine's own base-width on one track against the native pairs
        result = cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_width'], CASES, 0x5eed))
        word = int(result[0][0], 16)
        native, replacement = cfbench(a.cfbench, image, '%x' % syms['bench_width_native'],
                                      '%x' % syms['bench_width_replacement'])
        print('width: %d cases, %d differing words; native (8 tracks) %s, one track %s instructions'
              % (word & 0xffff, word >> 16, native[1], replacement[1]))
        failed |= word >> 16 != 0
        # the whole chain, block after block, against the stock chain and a native
        # R pass: the per-track path (native multimode on L, its second part on
        # R) and the fused one (one second part for both)
        stock = int(cfbench(a.cfbench, image, '%x' % syms['bench_chain_l'])[0][1])
        for mode in (0, 1):
          result = cfbench(a.cfbench, image, '%x:%x' % (syms['set_fused'], mode),
                           '%x:%x,%x' % (syms['check_chain'], 40, 0x5eed))
          ready = int(result[0][0], 16)
          word = int(result[1][0], 16)
          if mode and not ready:
              print('chain: the fused multimode is not available on this image (fingerprint)')
              failed = True
          old = int(cfbench(a.cfbench, image, '%x:0' % syms['bench_chain'])[0][1])
          new = int(cfbench(a.cfbench, image, '%x:%x' % (syms['set_fused'], mode), '%x:1' % syms['bench_chain'])[1][1])
          print('chain (%s): %d blocks, %d differing words (L, state and memory against the stock chain; R and R '
                'memory against a native R pass); R work for 8 stereo tracks: natives %d, the engine %d '
                '(%d with the L multimode)' % ('fused' if mode else 'per track', word & 0xffff, word >> 16,
                                              old, new - stock, new))
          if word >> 16:
            detail = cfbench(a.cfbench, image, '%x:%x' % (syms['set_fused'], mode),
                             '%x:%x,%x' % (syms['check_chain'], 40, 0x5eed),
                             *['%x:%x' % (syms['chain_detail'], i) for i in range(8)])
            print('  chain differences: L, state, R, R memory 80008580, last state index, R BW memory, R 80008920, MACSR: %s'
                  % [int(d[0], 16) for d in detail[2:]])
          failed |= word >> 16 != 0 or word & 0xffff == 0
        # the same chain with chain-fast-st in the bank: its drive on R, its copy
        # of the multimode's first part, and its multimode on the mono tracks
        (Path(tmp) / 'fast').mkdir()
        image, syms = build(Path(tmp) / 'fast', audio, 'tests/st_stereo_natives_check.c', chain_fast=True)
        result = cfbench(a.cfbench, image, '%x' % syms['set_chain_fast'], '%x:%x,%x' % (syms['check_chain'], 40, 0x5eed),
                         *['%x:%x' % (syms['still_count'], i) for i in (0, 1)])
        used, word = int(result[0][0], 16), int(result[1][0], 16)
        still = [int(r[0], 16) for r in result[2:4]]
        print('chain (fused, with chain-fast-st%s): %d blocks, %d differing words; calls of a still track: mono %d, stereo %d'
              % ('' if used else ' NOT IN USE', word & 0xffff, word >> 16, *still))
        # and with a filter module that sends the mono tracks to the stock filter
        beside = cfbench(a.cfbench, image, '%x' % syms['set_filter_beside'], '%x:%x,%x' % (syms['check_chain'], 60, 0x5eed),
                         *['%x:%x' % (syms['still_count'], i) for i in (0, 1)])
        w = int(beside[1][0], 16)
        print('chain (the same beside a filter module): %d blocks, %d differing words; calls of a still stereo track: %d'
              % (w & 0xffff, w >> 16, int(beside[3][0], 16)))
        failed |= not int(beside[0][0], 16) or w >> 16 != 0 or w & 0xffff == 0 or not int(beside[3][0], 16)
        failed |= not used or not all(still) or word >> 16 != 0 or word & 0xffff == 0
        # MAIN: the STEREO module's EMAC mix against a 64-bit model
        image, syms = build(Path(tmp), audio, 'tests/st_stereo_main_check.c')
        result = cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_mix'], CASES, 0x5eed))
        word = int(result[0][0], 16)
        bad, emac = word >> 16, word & 0xffff
        cost = cfbench(a.cfbench, image, '%x' % syms['bench_mix'])
        print('main mix: %d cases, %d frames off the model, %d EMAC states or ramps not kept; '
              'one bus, 8 tracks with D: %s instructions' % (CASES, bad, emac, cost[0][1]))
        failed |= bad != 0 or emac != 0
        result=cfbench(a.cfbench,image,'%x:%x,%x'%(syms['check_widen'],4096,0x5eed))
        bad=int(result[0][0],16)
        print('MAIN expansion: 4096 blocks, %d differing words/state/canaries'%bad)
        failed |= bad!=0
        for placement in range(5):
            result=cfbench(a.cfbench,image,'%x:%x'%(syms['check_placement'],placement))
            bad=int(result[0][0],16)
            print('MAIN SRAM placement %d: %d errors'%(placement,bad))
            failed |= bad!=0
        # the samplers' PCM runs, hand-written loops included, against the
        # per-sample model, both built for the target
        image, syms = build(Path(tmp), audio, 'tests/st_sampler_pcm_check.c')
        result = cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_pcm'], 2000, 12345))
        word = int(result[0][0], 16)
        bad, blocks = word >> 16, word & 0xffff
        costs = [cfbench(a.cfbench, image, '%x:%x' % (syms['bench_pcm_setup'], channels),
                         '%x' % syms['bench_pcm'])[1][1] for channels in (1, 2, 5, 6)]
        print('sampler PCM: %d blocks, %d differing words or cursors; a block at unity pitch: '
              'mono %s, stereo %s; off unity: mono %s, stereo %s instructions'
              % (blocks, bad, costs[0], costs[1], costs[2], costs[3]))
        failed |= bad != 0 or blocks == 0
        xfade = []
        for channels in (1, 2):
            xfade.append(cfbench(a.cfbench, image, '%x:%x' % (syms['bench_xfade_setup'], channels), '%x' % syms['bench_pcm'])[1][1])
            xfade.append(cfbench(a.cfbench, image, '%x:%x' % (syms['bench_xfade_setup'], channels),
                                 '%x' % syms['bench_xfade_reference'])[1][1])
        print('sampler PCM in a loop crossfade, one block: mono %s (per sample: %s), stereo %s (per sample: %s) '
              'instructions' % tuple(xfade))
        # samplers 1.6.3: the zero-crossing search's target loop against 1.6.2's tests
        result = cfbench(a.cfbench, image, '%x:%x,%x' % (syms['check_search'], 60, 4242))
        word = int(result[0][0], 16)
        bad, points = word >> 16, (word & 0xffff) * 16
        costs = []
        for channels in (1, 2):
            run = cfbench(a.cfbench, image, '%x:%x' % (syms['bench_search_setup'], channels),
                          '%x' % syms['bench_search'], '%x' % syms['bench_search_reference'])
            costs += [run[1][1], run[2][1]]
        print('zero-crossing search: %d points, %d differing from 1.6.2; one point with no crossing in reach: '
              'mono %s (1.6.2: %s), stereo %s (1.6.2: %s) instructions' % (points, bad, *costs))
        failed |= bad != 0 or points == 0
    if failed:
        print('FAIL')
        sys.exit(1)
    print('PASS: the replacements give the natives\' output word for word')


if __name__ == '__main__':
    main()
