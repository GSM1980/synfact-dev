# SPDX-License-Identifier: GPL-2.0-or-later
"""The MD machine (mods/md-st): its voices against mdkit's, word for word.

    python tests/test_md_st.py [--cc <x86_64 clang>] [--sgdk <SGDK bin>] [--quick]

On the host (--cc, default $LLVM_MINGW_BIN/x86_64-w64-mingw32-clang.exe):
  1. tools/md_port.py --check: the ported voices and tables are what it writes
  2. md-runtime.c: the float32 and 64-bit helpers against the host's arithmetic
  3. md-acc.h: every accumulator helper against mdkit's
  4. each voice with MD_ST_EXACT against mdkit's own code, word for word; and as the
     Syntakt builds it (tools/md_port.py's APPROX forms): its error under -85 dBFS; the
     EFM voices with 'fm' (whose FM at high MOD ends up elsewhere from any change) and
     the PI voices with 'struct' (modes left out), by ear: their level within 1.5 dB and
     third-octave bands within 12 dB of mdkit's (md_port.SPECTRUM);
     intentional reduced-rate PI changes use the measured MD 0.4 limits.
  5. md.c: resampling, TYPE at the note, no voice chosen, knobs, rest, track bounds;
     main.c: the one page, the voice list, the name box, the spare knobs hidden; the spare
     knobs reach no voice; the note's pitch on every voice (md_st_note.c)
On the Syntakt's CPU, in Unicorn (--sgdk, default $SGDK_BIN; needs `unicorn`):
  6. the portable reference on the ColdFire CPU, without native kernels: the words
     match the host. Unicorn does not implement the Syntakt's EMAC semantics.
In analog-emu's ColdFire core (--cfbench, default $MD_CFBENCH: its cfbench executable),
whose EMAC follows the MCF5441x reference manual:
  7. each voice and one track built as the bank builds them, with the EMAC: the hash
     of their PCM matches the portable output or the V32-A reference, and the instructions per block
  8. md.c's TRX output stage (md_st_trx_out_bench.c) with the EMAC: no block-rate lines
     within 90 dB of a 60 Hz sine
A step whose tool is not given is reported SKIP, not passed.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods' / 'md-st'
sys.path.insert(0, str(MOD / 'tools'))
sys.path.insert(0, str(ROOT))
import md_port  # noqa: E402

VOICE_SOURCES = tuple(MOD / md_port.voice_source(voice) for voice in md_port.VOICES)
AUDIO_SOURCES = json.loads((MOD / 'mod.json').read_text(encoding='utf-8'))['smz']['audio']['sources']
NATIVE_SUPPORT = tuple(MOD / path for path in AUDIO_SOURCES
                       if path.startswith('audio/native/') and path.endswith('.c')
                       and MOD / path not in VOICE_SOURCES)

# Measured over the 60-case spectral sweep of the reduced-rate V32-A sources.
# The separate exact tests still compare every sample against mdkit.
RELEASE_SPECTRUM_LIMITS = {
    'pi_mt': (2.5, 15.0),
    'pi_ml': (1.5, 16.0),
    'pi_rs': (2.5, 16.0),
    # MD 0.4.2: the half-rate line lengths read their one-pole's sample (the
    # parts move onto the MD's; mdkit's broad bands land a little further).
    'pi_rc': (5.25, 20.5),
    'pi_cc': (5.0, 22.7),
    'pi_hh': (3.6, 26.0),
}

# MD 0.4.2: PI-BD, MT and ML run their body at 11,025 Hz and have nothing of
# mdkit's above its Nyquist. From ONE_SIDED_HZ up their bands are only held to
# not going over mdkit's by more than ONE_SIDED_DB (md_st_voice_spectrum.c),
# which the quarter-rate images of 0.4.1 did: BD by 12.2 dB, MT 2.6, ML 9.2.
# The 0.4.2 ports stay within 0, 0 and 1.25 dB over 60 cases.
ONE_SIDED = {'pi_bd', 'pi_mt', 'pi_ml'}
ONE_SIDED_HZ, ONE_SIDED_DB = 5500, 2.0

# PCM hashes for the V32-A assembly paths that differ from the portable path.
# Each pair covers the 60-block quick run and the 200-block standard run.
EMAC_PCM = {
    'voice': {
        'trx_bd': (0xa894050b, 0xa3fb65c9),
        'trx_sd': (0x8e8270b6, 0x270d5ec8),
        'trx_xt': (0x414cc5fe, 0xfd1fbc3d),
        'trx_rs': (0x6c7d77a1, 0x4fe8117f),
        'trx_cb': (0x8d475dc1, 0xd59d522c),
        'trx_cy': (0xa502a7d2, 0x7434807b),
        'trx_cl': (0x86289ea8, 0x5dba9e7a),
        'trx_xc': (0x3f08e2be, 0x16f31648),
        'efm_bd': (0x990d5031, 0x8748c825),
        'efm_xt': (0x3d4c22dd, 0x1ed39793),
        'efm_cp': (0x9e24a3c7, 0x04475c59),
        'efm_rs': (0xb8d8fe51, 0x0b788b13),
        'pi_bd': (0x2b2acba4, 0xaf9d8c76),
        'pi_sd': (0xf0903807, 0xa62fa6ed),
        'pi_mt': (0x5629c6e9, 0xb18c4833),
        'pi_ml': (0x7be552d8, 0xc6944cc9),
        'pi_ma': (0x70630327, 0xe486b6e4),
        'pi_rs': (0xb4fbe912, 0xc0842946),
        'pi_rc': (0xe7330e15, 0x8b4825f7),
        'pi_cc': (0x80da853d, 0x0ba7ab43),
        'pi_hh': (0x4d93fdfb, 0xa486a55b),
    },
    'track': {
        'trx_bd': (0xd9b3aac5, 0x299f39c5),
        'trx_sd': (0xd5e08dc5, 0x1ee584c5),
        'trx_xt': (0x266798c5, 0x0a3f3bc5),
        'trx_cp': (0xd360a6c5, 0xbb9380c5),
        'trx_rs': (0x93fcf7c5, 0x8c65fdc5),
        'trx_cb': (0xc2e298c5, 0x8113c5c5),
        'trx_ch': (0xc4363bc5, 0x7ab042c5),
        'trx_oh': (0xc4363bc5, 0xc3486ac5),
        'trx_cy': (0x15a111c5, 0xd4fa3ec5),
        'trx_ma': (0xa17a66c5, 0x2d2f17c5),   # MD 0.4.2: mdkit's room filter
        'trx_cl': (0xd1c8c7c5, 0x84c645c5),
        'trx_xc': (0xd41225c5, 0x43cbdac5),
        'trx_b2': (0x453352c5, 0xffdc7dc5),
        'efm_bd': (0xb6ee60dd, 0x0aa2781d),
        'efm_xt': (0xbe1242cd, 0xffd85a1d),
        'efm_cp': (0x729b12b9, 0xa6d943ad),
        'efm_rs': (0x779b7fb9, 0x5ee6fa91),
        'pi_bd': (0x4062b649, 0xef379f0d),
        'pi_sd': (0xc980fb9d, 0x8fb8f125),
        'pi_mt': (0xcee63609, 0x5d6741b1),
        'pi_ml': (0xf82a3bb5, 0x9de78031),
        'pi_ma': (0xc050bcc5, 0x6ed1bcc5),
        'pi_rs': (0x2f7a4ecd, 0xea1bd8f5),
        'pi_rc': (0x3d7538bd, 0x2e495969),
        'pi_cc': (0x55217161, 0x2b9df509),
        'pi_hh': (0x436ef25d, 0x27f7d065),
    },
}

failed = []


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        raise RuntimeError('%s\n%s%s' % (' '.join(map(str, cmd)), r.stdout, r.stderr))
    return r.stdout


def step(name, fn):
    try:
        out = fn()
        print('ok      %s%s' % (name, (': ' + out.strip().splitlines()[-1]) if out and out.strip() else ''))
    except Exception as e:  # noqa: BLE001
        import traceback
        print('FAIL    %s\n%s' % (name, e if isinstance(e, RuntimeError) else traceback.format_exc()))
        failed.append(name)


def host(cc, work, quick):
    flags = [cc, '-std=c99', '-O2', '-ffp-contract=off', '-w']
    cases = '200000' if quick else '2000000'
    env = dict(os.environ, MD_HOST_CC=cc)
    step('md_port.py is up to date', lambda: run([sys.executable, MOD / 'tools' / 'md_port.py', '--check'], env=env))

    def runtime():
        run(flags + [ROOT / 'tests' / 'md_st_runtime_check.c', '-o', work / 'runtime.exe'])
        return run([work / 'runtime.exe', cases])
    step('md-runtime.c against the host', runtime)

    def acc():
        run(flags + ['-I', MOD / 'mdkit' / 'include', ROOT / 'tests' / 'md_st_acc_check.c', '-o', work / 'acc.exe'])
        return run([work / 'acc.exe', cases])
    step('md-acc.h against mdkit', acc)
    run(flags + ['-I', MOD / 'audio', '-c', MOD / 'audio' / 'md-tables.c', '-o', work / 'tables.o'])
    for voice in md_port.VOICES:
        family, name = voice.split('_', 1)

        def exact(voice=voice, family=family, name=name):
            ref, port = work / ('ref-%s.o' % voice), work / ('port-%s.o' % voice)
            run(flags + ['-Dmdkit_voice_%s=ref_voice' % voice, '-I', MOD / 'mdkit' / 'include', '-c',
                         MOD / 'mdkit' / 'src' / family / name / ('mdkit_%s.c' % voice), '-o', ref])
            run(flags + ['-DMD_ST_TABLES', '-DMD_ST_DOMAIN_CHECK', '-DMD_ST_EXACT', '-c', MOD / md_port.voice_source(voice), '-o', port])
            if voice in md_port.HAND:     # a model in mdkit, not DSP words: attacks and levels (md_st_voice_model.c)
                exe = work / ('model-%s.exe' % voice)
                run(flags + ['-DVOICE=' + voice, '-I', MOD / 'mdkit' / 'include', ROOT / 'tests' / 'md_st_voice_model.c',
                             ref, port, work / 'tables.o', *NATIVE_SUPPORT, '-lm', '-o', exe])
                return run([exe, '12' if quick else '60', '90'])
            exe = work / ('voice-%s.exe' % voice)
            run(flags + ['-DVOICE=' + voice, ROOT / 'tests' / 'md_st_voice_check.c', ref, port, work / 'tables.o', MOD / 'audio' / 'native' / 'md_note.c', '-o', exe])
            return run([exe, '12' if quick else '60', '0' if quick else '1'])
        step('%s against mdkit' % voice, exact)

    for voice in md_port.APPROX:
        def approx(voice=voice):
            port = work / ('approx-%s.o' % voice)
            run(flags + ['-DMD_ST_TABLES', '-c', MOD / md_port.voice_source(voice), '-o', port])
            exe = work / ('approx-%s.exe' % voice)
            if md_port.SPECTRUM & set(md_port.APPROX[voice]):
                sided = ['-DONE_SIDED_HZ=%d' % ONE_SIDED_HZ, '-DONE_SIDED_DB=%.2f' % ONE_SIDED_DB] if voice in ONE_SIDED else []
                run(flags + sided + ['-DVOICE=' + voice, ROOT / 'tests' / 'md_st_voice_spectrum.c', work / ('ref-%s.o' % voice), port,
                                     work / 'tables.o', *NATIVE_SUPPORT, '-lm', '-o', exe])
                level, bands = RELEASE_SPECTRUM_LIMITS.get(voice, md_port.SPECTRUM_LIMITS.get(voice, (1.5, 12)))
                return run([exe, '12' if quick else '60', str(level), str(bands)])
            run(flags + ['-DVOICE=' + voice, ROOT / 'tests' / 'md_st_voice_ser.c', work / ('ref-%s.o' % voice), port,
                         work / 'tables.o', *NATIVE_SUPPORT, '-lm', '-o', exe])
            return run([exe, '12' if quick else '60', '-1000', '-85'])
        what = 'level and spectrum' if md_port.SPECTRUM & set(md_port.APPROX[voice]) else 'error level'
        step('%s as built (%s), %s against mdkit' % (voice, ', '.join(md_port.APPROX[voice]), what), approx)

    def one_sided_control():
        # The negative side of ONE_SIDED: PI-ML's words joined by straight lines every
        # fourth sample, as 0.4.1 rendered its quarter-rate body, must be refused.
        exe = work / 'approx-pi_ml-lines.exe'
        run(flags + ['-DONE_SIDED_HZ=%d' % ONE_SIDED_HZ, '-DONE_SIDED_DB=%.2f' % ONE_SIDED_DB, '-DQUARTER_LINEAR',
                     '-DVOICE=pi_ml', ROOT / 'tests' / 'md_st_voice_spectrum.c', work / 'ref-pi_ml.o', work / 'approx-pi_ml.o',
                     work / 'tables.o', *NATIVE_SUPPORT, '-lm', '-o', exe])
        r = subprocess.run([str(exe), '60', '99', '99'], capture_output=True, text=True)
        if r.returncode != 1 or 'FAIL' not in r.stdout:
            raise RuntimeError('quarter-rate lines were not refused:\n' + r.stdout + r.stderr)
        return r.stdout
    step('pi_ml with 0.4.1\'s quarter-rate lines, refused above %d Hz' % ONE_SIDED_HZ, one_sided_control)

    for voice in md_port.NATIVE:
        def fast(voice=voice):
            port = work / ('fast-%s.o' % voice)
            run(flags + ['-DMD_ST_TABLES', '-DMD_ST_FAST', '-DMD_ST_EXACT', '-c', MOD / md_port.voice_source(voice), '-o', port])
            exe = work / ('ser-%s.exe' % voice)
            run(flags + ['-DVOICE=' + voice, ROOT / 'tests' / 'md_st_voice_ser.c', work / ('ref-%s.o' % voice), port,
                         work / 'tables.o', *NATIVE_SUPPORT, '-lm', '-o', exe])
            return run([exe, '12' if quick else '60', '70'])
        step('%s with MD_ST_FAST, signal to error against mdkit' % voice, fast)

    def glue():
        exe = work / 'glue.exe'
        run(flags + ['-DMD_ST_TABLES', '-I', ROOT / 'elekloader' / 'sdk' / 'include', '-I', MOD / 'audio',
                     ROOT / 'tests' / 'md_st_glue_check.c', work / 'tables.o'] +
            [*VOICE_SOURCES, *NATIVE_SUPPORT] + ['-o', exe])
        return run([exe])
    step('md.c on the host (loaded voices render every block)', glue)

    def picker():
        exe = work / 'picker.exe'
        run(flags + ['-I', ROOT / 'elekloader' / 'sdk' / 'include', '-I', MOD, ROOT / 'tests' / 'md_st_picker_check.c',
                     '-o', exe])
        return run([exe])
    step('main.c (page, voice picker) on the host', picker)

    def spare():
        exe = work / 'spare.exe'
        run(flags + ['-DMD_ST_TABLES', '-I', ROOT / 'elekloader' / 'sdk' / 'include', '-I', MOD / 'audio',
                     ROOT / 'tests' / 'md_st_spare_knobs.c', work / 'tables.o'] +
            [*VOICE_SOURCES, *NATIVE_SUPPORT] + ['-o', exe])
        return run([exe])
    step('md.c: a voice ignores the knobs past its last control', spare)

    def note():
        exe = work / 'note.exe'
        run(flags + ['-DMD_ST_TABLES', '-I', ROOT / 'elekloader' / 'sdk' / 'include', '-I', MOD / 'audio',
                     ROOT / 'tests' / 'md_st_note.c', work / 'tables.o'] +
            [*VOICE_SOURCES, *NATIVE_SUPPORT] + ['-o', exe])
        return run([exe])
    step('the note moves the voices with PTCH', note)


def target(cc, sgdk, work, quick):
    from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE
    from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7
    from elekloader.devices.syntakt import DEVICE
    tool = lambda n: str(pathlib.Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    env = dict(os.environ, GCC_EXEC_PREFIX=str(sgdk).rstrip('/\\') + '/', PATH=str(sgdk) + os.pathsep + os.environ['PATH'])
    reference = ['-DMD_ST_NO_NATIVE', '-DMD_ST_EXACT']
    cflags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-DMD_ST_NO_EMAC', *reference]
    blocks = 60 if quick else 200
    for voice in md_port.VOICES:
        def bench(voice=voice):
            objs = []
            # OH shares the closed hi-hat kernel, including on the C reference path.
            shared = (MOD / md_port.voice_source('trx_ch'),) if voice == 'trx_oh' else ()
            for src in (MOD / md_port.voice_source(voice), ROOT / 'tests' / 'md_st_bench.c',
                        MOD / 'audio' / 'md-runtime.c', MOD / 'audio' / 'md-tables.c',
                        *shared, *NATIVE_SUPPORT):
                o = work / ('t-%s-%s.o' % (voice, src.stem))
                run([tool('gcc')] + cflags + ['-DVOICE=' + voice, '-I', MOD / 'audio', '-I', MOD, '-c', src, '-o', o], env=env)
                objs.append(o)
            base = 0x40100000
            (work / 'bench.ld').write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                                           '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % base)
            elf_, bin_ = work / ('t-%s.elf' % voice), work / ('t-%s.bin' % voice)
            run([tool('ld'), '--no-warn-rwx-segments', '-T', work / 'bench.ld', '-o', elf_] + objs, env=env)
            run([tool('objcopy'), '-O', 'binary', '-j', '.image', elf_, bin_], env=env)
            undefined = run([tool('nm'), '-u', elf_], env=env).split()
            if undefined: raise RuntimeError('undefined on the Syntakt: %s' % undefined)
            syms = {p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), elf_], env=env).splitlines()) if len(p) == 3}
            img = bin_.read_bytes()
            u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN); u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
            u.mem_map(base, (len(img) + 0xffff) & ~0xffff); u.mem_write(base, img)
            stack, ret = 0x48000000, 0x4f000000
            u.mem_map(stack - 0x10000, 0x20000); u.mem_map(ret, 0x1000)
            count = [0]
            u.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1))

            def call(name):
                u.mem_write(stack - 16, struct.pack('>I', ret)); u.reg_write(UC_M68K_REG_A7, stack - 16)
                count[0] = 0; u.emu_start(syms[name], ret); return count[0]
            knobs = [100, 40, 64, 20, 90, 10, 64, 30]
            u.mem_write(syms['bench_knobs'], struct.pack('>8I', *knobs))
            call('bench_init'); call('bench_trigger')
            costs, words = [], []
            for _ in range(blocks):
                costs.append(call('bench_block'))
                words.append(' '.join(str(w) for w in struct.unpack('>32i', u.mem_read(syms['bench_out'], 128))))
            exe = work / ('host-bench-%s.exe' % voice)
            run([cc, '-std=c99', '-O2', '-ffp-contract=off', '-w', *reference, '-DVOICE=' + voice, '-DMD_ST_TABLES', '-I', MOD / 'audio',
                 ROOT / 'tests' / 'md_st_bench.c', MOD / md_port.voice_source(voice), MOD / 'audio' / 'md-tables.c',
                 *NATIVE_SUPPORT, '-o', exe])
            want = run([exe, str(blocks)] + [str(k) for k in knobs]).split('\n')
            if [w.strip() for w in want[:blocks]] != words:
                raise RuntimeError('%s: the Syntakt build\'s words differ from the host\'s' % voice)
            costs.sort()
            return ('%d blocks equal to the host; instructions per Syntakt block: median %d, most %d'
                    % (blocks, costs[len(costs) // 2] * 147 // 160, costs[-1] * 147 // 160))
        step('%s on the Syntakt CPU (Unicorn)' % voice, bench)

    def track():
        """md_update + md_render of one sounding track, each TYPE: the voice and the resampler"""
        objs = []
        sources = [ROOT / 'tests' / 'md_st_track_bench.c', MOD / 'audio' / 'md-runtime.c', MOD / 'audio' / 'md-tables.c'] + \
                  [*VOICE_SOURCES, *NATIVE_SUPPORT]
        for src in sources:
            o = work / ('k-%s.o' % src.stem)
            run([tool('gcc')] + cflags + ['-I', ROOT / 'elekloader' / 'sdk' / 'include', '-I', MOD / 'audio', '-I', MOD,
                                          '-c', src, '-o', o], env=env)
            objs.append(o)
        base = 0x40100000
        elf_, bin_ = work / 'track.elf', work / 'track.bin'
        run([tool('ld'), '--no-warn-rwx-segments', '-T', work / 'bench.ld', '-o', elf_] + objs, env=env)
        run([tool('objcopy'), '-O', 'binary', '-j', '.image', elf_, bin_], env=env)
        syms = {p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), elf_], env=env).splitlines()) if len(p) == 3}
        img = bin_.read_bytes()
        out = []
        for type_ in range(len(md_port.VOICES)):
            u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN); u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
            u.mem_map(base, (len(img) + 0xffff) & ~0xffff); u.mem_write(base, img)
            stack, ret = 0x48000000, 0x4f000000
            u.mem_map(stack - 0x10000, 0x20000); u.mem_map(ret, 0x1000)
            count = [0]
            u.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1))
            params = [0] * 71
            for i, slot in enumerate((0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19)):
                params[slot] = (100, 40, 64, 20, 90, 10, 64, 30)[i] << 8
            u.mem_write(syms['bench_params'], struct.pack('>71H', *params))
            u.mem_write(syms['bench_type'], struct.pack('>I', type_))
            u.mem_write(syms['bench_trigger'], struct.pack('>I', 1))
            costs = []
            for _ in range(blocks):
                u.mem_write(stack - 16, struct.pack('>I', ret)); u.reg_write(UC_M68K_REG_A7, stack - 16)
                count[0] = 0; u.emu_start(syms['bench_track_block'], ret); costs.append(count[0])
            costs = sorted(costs[2:])
            out.append('%s %d' % (list(md_port.VOICES)[type_], costs[len(costs) // 2]))
        return 'instructions per Syntakt block, median, the voice and its resampler: ' + ', '.join(out)
    step('one track on the Syntakt CPU (Unicorn)', track)


def analog(cc, sgdk, cfbench, work, quick):
    """Verify the optimized kernels' PCM on analog-emu with the EMAC enabled."""
    from elekloader.devices.syntakt import DEVICE
    tool = lambda n: str(pathlib.Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    env = dict(os.environ, GCC_EXEC_PREFIX=str(sgdk).rstrip('/\\') + '/', PATH=str(sgdk) + os.pathsep + os.environ['PATH'])
    cflags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables']
    blocks, base = (60 if quick else 200), 0x40100000
    ld = work / 'cf.ld'
    ld.write_text('SECTIONS { .image 0x%x : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                  '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % base)

    def objects(prefix, sources, defines=()):
        compiled = []
        for src in sources:
            obj = work / f'cf-{prefix}-{src.stem}.o'
            run([tool('gcc'), *cflags, *defines, '-I', ROOT / 'elekloader' / 'sdk' / 'include',
                 '-I', MOD / 'audio', '-I', MOD, '-c', src, '-o', obj], env=env)
            compiled.append(obj)
        return compiled

    common = objects('native', (MOD / 'audio' / 'md-runtime.c', MOD / 'audio' / 'md-tables.c',
                                *VOICE_SOURCES, *NATIVE_SUPPORT))

    def image(name, harness, defines=()):
        objs = objects(name, (harness,), defines) + common
        elf_, bin_ = work / ('cf-%s.elf' % name), work / ('cf-%s.bin' % name)
        run([tool('ld'), '--no-warn-rwx-segments', '-T', ld, '-o', elf_] + objs, env=env)
        run([tool('objcopy'), '-O', 'binary', '-j', '.image', elf_, bin_], env=env)
        undefined = run([tool('nm'), '-u', elf_], env=env).split()
        if undefined: raise RuntimeError('undefined on the Syntakt: %s' % undefined)
        if name in md_port.NATIVE and 'macl' not in run([tool('objdump'), '-d', elf_], env=env):
            raise RuntimeError('%s: no EMAC instruction in the build' % name)
        syms = {p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), elf_], env=env).splitlines()) if len(p) == 3}
        return bin_, syms

    def calls(bin_, steps):
        out = run([cfbench, bin_, '%x' % base] + steps)
        return [(int(l.split('-> d0 ')[1].split(':')[0], 16), int(l.split(': ')[1].split()[0]))
                for l in out.splitlines() if l.startswith('call ')]
    knobs = [100, 40, 64, 20, 90, 10, 64, 30]
    for voice in md_port.VOICES:
        def bench(voice=voice):
            bin_, syms = image(voice, ROOT / 'tests' / 'md_st_bench.c', ['-DVOICE=' + voice])
            r = calls(bin_, ['poke:%x:%s' % (syms['bench_knobs'], ''.join('%08x' % k for k in knobs)),
                             '%x' % syms['bench_init'], '%x' % syms['bench_trigger'], '%x:%x' % (syms['bench_run'], blocks)])
            if voice in EMAC_PCM['voice']:
                want = EMAC_PCM['voice'][voice][not quick]
            else:
                exe = work / ('host-bench-%s.exe' % voice)
                run([cc, '-std=c99', '-O2', '-ffp-contract=off', '-w', '-DVOICE=' + voice, '-DMD_ST_TABLES',
                     '-I', MOD / 'audio', ROOT / 'tests' / 'md_st_bench.c', MOD / md_port.voice_source(voice),
                     MOD / 'audio' / 'md-tables.c', *NATIVE_SUPPORT, '-o', exe])
                want = int(run([exe, 'hash', str(blocks)] + [str(k) for k in knobs]).strip(), 16)
            if r[-1][0] != want:
                raise RuntimeError(f'{voice}: PCM hash {r[-1][0]:08x}, expected {want:08x}')
            return '%d blocks match reference PCM; instructions per Syntakt block: %d' % (blocks, r[-1][1] * 147 // (160 * blocks))
        step('%s with the EMAC (analog-emu)' % voice, bench)

    def track():
        bin_, syms = image('track', ROOT / 'tests' / 'md_st_track_bench.c')
        params = [0] * 71
        for i, slot in enumerate((0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19)): params[slot] = knobs[i] << 8
        host_track = work / 'host-track.exe'
        run([cc, '-std=c99', '-O2', '-ffp-contract=off', '-w', '-DMD_ST_TABLES', '-I', ROOT / 'elekloader' / 'sdk' / 'include',
             '-I', MOD / 'audio', ROOT / 'tests' / 'md_st_track_bench.c', MOD / 'audio' / 'md-tables.c'] +
            [*VOICE_SOURCES, *NATIVE_SUPPORT] + ['-o', host_track])
        out = []
        for type_ in range(len(md_port.VOICES)):
            r = calls(bin_, ['poke:%x:%s' % (syms['bench_params'], ''.join('%04x' % v for v in params)),
                             'poke:%x:%08x' % (syms['bench_type'], type_), 'poke:%x:%08x' % (syms['bench_trigger'], 1),
                             '%x:2' % syms['bench_track_run'],     # the self-test runs in the first
                             '%x:%x' % (syms['bench_track_run'], blocks), '%x' % syms['bench_emac_status']])
            if r[-1][0] != 1: raise RuntimeError("md.c's EMAC self-test did not pass in analog-emu (status %d)" % r[-1][0])
            voice = list(md_port.VOICES)[type_]
            if voice in EMAC_PCM['track']:
                want = EMAC_PCM['track'][voice][not quick]
            else:
                want = int(run([host_track, str(type_), '2', str(blocks)] + [str(k) for k in knobs]).strip(), 16)
            if r[-2][0] != want:
                raise RuntimeError(f'{voice}: track PCM hash {r[-2][0]:08x}, expected {want:08x}')
            out.append('%s %d' % (list(md_port.VOICES)[type_], r[-2][1] // blocks))
        return ('EMAC self-test passed, PCM matches the reference; instructions per Syntakt block, the voice and its resampler: '
                + ', '.join(out))
    step('one track with the EMAC (analog-emu)', track)

    obj, elf_, bin_ = work / 'cf-trx-out.o', work / 'cf-trx-out.elf', work / 'cf-trx-out.bin'

    def trx_out():
        """md.c's TRX output stage (md_trx_linear_out): a 60 Hz sine through it may carry no
        line at the block rate (1.5 kHz) or its harmonics. MD 0.4 moved its DC blocker once a
        block: lines 50 dB under the sine, heard as high artifacts (MD 0.4.2)."""
        import math
        run([tool('gcc'), *cflags, '-ffunction-sections', '-fdata-sections', '-I', ROOT / 'elekloader' / 'sdk' / 'include',
             '-I', MOD / 'audio', '-I', MOD, '-c', ROOT / 'tests' / 'md_st_trx_out_bench.c', '-o', obj], env=env)
        # md.c names every voice: keep only what the bench reaches
        run([tool('ld'), '--no-warn-rwx-segments', '--gc-sections', '-e', 'trx_out_init', '-u', 'trx_out_run',
             '-u', 'trx_out_get', '-u', 'pi_out_run', '-T', ld, '-o', elf_, obj], env=env)
        run([tool('objcopy'), '-O', 'binary', '-j', '.image', elf_, bin_], env=env)
        syms.update({p[2]: int(p[0], 16) for p in (l.split() for l in run([tool('nm'), elf_], env=env).splitlines()) if len(p) == 3})
        table = ''.join('%04x' % (round(16000 * math.sin(2 * math.pi * k / 735) + 2000) & 0xffff) for k in range(735))
        n, warm = 64, 1500
        pre = ['poke:%x:%s' % (syms['trx_table'], table), '%x' % syms['trx_out_init'],
               '%x:%x,0' % (syms['trx_out_run'], warm), '%x:%x,1' % (syms['trx_out_run'], n)]
        worst, cost = lines(pre, n, [1500.0 * k for k in range(1, 5)])
        if worst > -90:
            raise RuntimeError('a block-rate line %.1f dB under the sine (limit -90)' % -worst)
        return 'block-rate lines %.1f dB under the sine; %d instructions per block with the bench' % (-worst, cost // n)

    def lines(pre, n, frequencies):
        """The capture's strongest line at frequencies, in dB against its 60 Hz sine."""
        import math
        words, cost = [], 0
        for at in range(0, n * 32, 1024):
            r = calls(bin_, pre + ['%x:%x' % (syms['trx_out_get'], j) for j in range(at, min(n * 32, at + 1024))])
            first = sum(1 for p in pre if not p.startswith('poke:'))
            cost = r[first - 1][1]
            words += [v - (1 << 32) if v & 0x80000000 else v for v, _ in r[first:]]
        size = len(words)
        window = [0.5 - 0.5 * math.cos(2 * math.pi * i / size) for i in range(size)]

        def power(f):
            re = sum(w * x * math.cos(2 * math.pi * f * i / 48000) for i, (w, x) in enumerate(zip(window, words)))
            im = sum(w * x * math.sin(2 * math.pi * f * i / 48000) for i, (w, x) in enumerate(zip(window, words)))
            return re * re + im * im
        sine = max(power(60.0 + d) for d in (-3, -1.5, 0, 1.5, 3))
        return max(10 * math.log10(power(f) / sine + 1e-30) for f in frequencies), cost

    def pi_out():
        """The PI voices' DC blocker (md_voice_filter_highpass and md_voice_filter_gain):
        a 60 Hz sine through it may carry no line at 6 kHz plus or minus the sine. Before
        MD 0.4.2 it moved once in eight samples: lines about 50 dB under the sine."""
        import math
        table = ''.join('%04x' % (round(16000 * math.sin(2 * math.pi * k / 800) + 2000) & 0xffff) for k in range(800))
        n, warm, said = 64, 1500, []
        for gain, name in ((0, 'md_voice_filter_highpass'), (1, 'md_voice_filter_gain')):
            pre = ['poke:%x:%s' % (syms['pi_table'], table), '%x:%x,0,%x' % (syms['pi_out_run'], warm, gain),
                   '%x:%x,1,%x' % (syms['pi_out_run'], n, gain)]
            worst, cost = lines(pre, n, [6000.0 * k + d for k in range(1, 4) for d in (-60.0, 60.0)])
            if worst > -90:
                raise RuntimeError('%s: a line at 6 kHz %.1f dB under the sine (limit -90)' % (name, -worst))
            said.append('%s %.1f dB, %d instructions per block' % (name, -worst, cost // n))
        return '6 kHz lines under the sine: ' + '; '.join(said)
    syms = {}
    step('TRX output stage with the EMAC (analog-emu)', trx_out)
    step('PI DC blocker with the EMAC (analog-emu)', pi_out)


def main() -> int:
    ap = argparse.ArgumentParser()
    llvm = os.environ.get('LLVM_MINGW_BIN')
    ap.add_argument('--cc', default=os.environ.get('MD_HOST_CC') or (str(pathlib.Path(llvm) / 'x86_64-w64-mingw32-clang.exe') if llvm else None))
    ap.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    ap.add_argument('--cfbench', default=os.environ.get('MD_CFBENCH'), help="analog-emu's cfbench executable")
    ap.add_argument('--quick', action='store_true', help='fewer cases')
    a = ap.parse_args()
    work = pathlib.Path(tempfile.mkdtemp(prefix='md-st-'))
    try:
        if a.cc and pathlib.Path(a.cc).exists(): host(a.cc, work, a.quick)
        else: print('SKIP    host steps 1-5: no --cc (set LLVM_MINGW_BIN)')
        try:
            import unicorn  # noqa: F401
            have_unicorn = True
        except ImportError:
            have_unicorn = False
        if a.cc and a.sgdk and pathlib.Path(a.sgdk).exists() and have_unicorn: target(a.cc, a.sgdk, work, a.quick)
        else: print('SKIP    step 6: needs --cc, --sgdk (SGDK_BIN) and the unicorn module')
        if a.cc and a.sgdk and a.cfbench and pathlib.Path(a.cfbench).exists(): analog(a.cc, a.sgdk, a.cfbench, work, a.quick)
        else: print("SKIP    step 7: needs --cc, --sgdk and --cfbench (MD_CFBENCH: analog-emu's cfbench)")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print('%s' % ('FAILED: ' + ', '.join(failed) if failed else 'md-st: all steps that ran passed'))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
