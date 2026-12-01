"""Full-firmware AUDIO measurement of SY MnM / MD KIT / FM DTONE kits on analog-emu.

  python out/lab/mnm.py VARIANT SCENARIO... [--modes default,max,varied] [--dense] [--idle]
                        [--notes] [--blocks N] [--keep] [--workers N]

VARIANT names out/lab/VARIANT-boot.snap and out/VARIANT/synfact-VARIANT.work/audio.elf.
Writes out/lab/res/VARIANT/NAME.json (per-block instructions, cache replay,
channel peaks, PCM hash) and the 8-channel DSP WAV next to it.
"""
from array import array
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib, json, os, re, subprocess, sys, wave

ROOT = Path(__file__).resolve().parents[2]
LAB = ROOT / 'out/lab'
# analog-emu with tools/mnm-profile/dtboot-kit.rs (DTBOOT_KIT_EXE) and the core
# SYX the boot snapshots were made with (MNM_CORE)
EMU = Path(os.environ.get('DTBOOT_KIT_EXE', LAB.parent / 'analog-emu/bin/dtboot-kit.exe'))
CORE = Path(os.environ['MNM_CORE']) if 'MNM_CORE' in os.environ else next((ROOT / 'out/core-2.10.1-base').glob('*.syx'))
_raw = os.environ['SGDK_BIN']
SGDK = Path(_raw[1].upper() + ':' + _raw[2:] if len(_raw) > 2 and _raw[0] == '/' and _raw[2] == '/' else _raw)
sys.path.insert(0, str(ROOT / 'tools/stock-profile'))
import audio_cache_replay as replay_tool

TYPES = dict(sin=0, noise=1, saw=2, pulse=3, ens=4, vo=5, psin=6, chords=7, sid=8,
             stat=9, par=10, dyn=11, wave=12, ddrw=13, dens=14)
INIT = [(64,0,0,0,0,0,0,0),(64,0,0,0,0,0,0,0),(64,0,40,0,0,0,0,0),(64,0,40,0,0,64,0,40),
        (64,63,63,63,0,64,0,127),(64,43,113,64,0,0,40,100),(64,63,63,63,64,64,0,0),
        (64,0,0,0,16,64,0,127),(64,0,0,127,0,0,0,64),(64,61,64,80,32,82,64,64),
        (64,61,64,82,64,104,80,64),(64,64,64,64,0,74,80,32),(64,0,0,0,96,0,0,0),
        (64,0,64,0,0,0,0,0),(64,63,63,63,0,0,0,0)]
# Demanding settings per TYPE: every voice and modulation path on.
MAX = {4:(64,96,72,40,100,40,127,127), 9:(64,127,127,127,127,127,127,127),
       10:(64,127,127,127,127,127,127,127), 11:(64,127,127,127,127,127,127,127),
       12:(64,31,127,127,127,64,127,0), 13:(64,127,64,90,127,127,127,127),
       14:(64,96,72,40,127,0,0,0), 8:(64,32,127,127,127,127,64,127)}


def knobs(t, mode, track):
    if mode == 'default':
        return INIT[t]
    if mode == 'max':
        return MAX.get(t, (64,) + (127,) * 7)
    # varied: deterministic per track and TYPE, TUNE within +/- 12
    seed = (t * 37 + track * 11) & 0xffff
    out = [52 + (seed % 25)]
    for i in range(7):
        seed = (seed * 1103515245 + 12345) & 0x7fffffff
        out.append((seed >> 8) % 128)
    return tuple(out)


def row(spec, mode, track):
    """spec: 'ens' (SY MnM), 'md:13' (MD voice 13), 'fm' (FM DTONE), 'stock'."""
    if spec == 'stock':
        return '255'
    if spec == 'fm':
        return '65'
    if spec.startswith('md:'):
        v = int(spec[3:])
        return ','.join(map(str, (70, v) + MD_DEFAULTS[v]))
    t = TYPES[spec]
    return ','.join(map(str, (71, t) + knobs(t, mode, track)))


src = (ROOT / 'mods/md-st/md-load.h').read_text(encoding='utf-8')
MD_DEFAULTS = [tuple(map(int, r.split(','))) for r in re.findall(r'^\s+\{([0-9,]+)\},', src, re.M)]


def layout(variant):
    work = ROOT / f'out/{variant}/synfact-{variant}.work'
    syms = subprocess.check_output([SGDK / 'nm', '-S', work / 'audio.elf'], text=True)
    m = re.search(r'^([0-9a-f]+) ([0-9a-f]+) [BbDdTt] dm_tracks$', syms, re.M)
    base, size = int(m[1], 16), int(m[2], 16)
    return base, size // 8


def summarize(trace):
    words = array('I'); words.frombytes(trace.read_bytes())
    ins = []
    for w in words:
        if not w: ins.append(0)
        elif w >> 28 == 4: ins[-1] += 1
    cache = replay_tool.replay(replay_tool.blocks(trace))
    return ins, cache


def run(variant, name, specs, mode, dense, idle, notes, blocks, keep, plock):
    label = f'{name}-{mode}' + ('-dense' if dense else '') + ('-notes' if notes else '') \
        + ('-plock' if plock else '') + ('-idle' if idle else '')
    out = LAB / 'res' / variant; out.mkdir(parents=True, exist_ok=True)
    base, stride = layout(variant)
    rows = [row(s, mode, i) for i, s in enumerate(specs)]
    trace = out / f'{label}.trace'; wav = out / f'{label}.wav'; log = out / f'{label}.log'
    env = dict(os.environ, DTEMU_ST142_MODIFIED='1', DTBOOT_KIT=';'.join(rows),
               DTBOOT_DSP_WORDS=f'{base + LOADED[variant]:x}:8:{stride:x}',
               AUDIO_TRACE_OUT=str(trace),
               AUDIO_TRACE_AFTER='4900000000' if idle else '4540000000',
               AUDIO_TRACE_BLOCKS=str(blocks))
    events = ['--press', 'PLAY@4355M:10M']
    if idle: events += ['--press', 'STOP@4650M:10M']
    for track, spec in enumerate(specs):
        r = 0x40a39b34 + track * 0x499
        for step in range(0, 16, 2):
            events += ['--poke', f'{r + 2 * step:x}=' + ('00010001' if dense else '00010000')]
        for step in range(0, 16, 4):
            events += ['--poke', f'{r + 0x100 + step:x}=00000000']
            if notes:   # a note lock on every step, two octaves apart
                n = [(36 + 7 * ((step + k + track) % 8)) for k in range(4)]
                events += ['--poke', f'{r + 0x2c0 + step:x}=' + ''.join(f'{x:02x}' for x in n)]
            else:
                events += ['--poke', f'{r + 0x2c0 + step:x}=3cff3cff']
    events += plock or []
    instr = '1000M' if blocks > 96 else '700M'
    if SWITCH.get(name):
        # phase 1: play kit A to 4600M and save; phase 2: kit B's rows over it
        # (TYPE changes on the next trig) while the pattern keeps playing
        mid = out / f'{label}-mid.snap'
        env1 = dict(env); env1.pop('AUDIO_TRACE_OUT')
        with log.open('wb') as f:
            subprocess.run([EMU, CORE, '--load', LAB / f'{variant}-boot.snap', '--instr', '300M',
                            '--every', '150M', *events, '--save', mid],
                           env=env1, stdout=f, stderr=subprocess.STDOUT, check=True)
        rows = [row(s, mode, i) for i, s in enumerate(SWITCH[name])]
        env['DTBOOT_KIT'] = ';'.join(rows); env['AUDIO_TRACE_AFTER'] = '4620000000'
        specs = SWITCH[name]
        with log.open('wb') as f:
            subprocess.run([EMU, CORE, '--load', mid, '--instr', '400M', '--every', '150M', '--dsp-wav', wav],
                           env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
        mid.unlink()
    else:
      with log.open('wb') as f:
        subprocess.run([EMU, CORE, '--load', LAB / f'{variant}-boot.snap', '--instr', instr,
                        '--every', '150M', *events, '--dsp-wav', wav],
                       env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
    text = log.read_text(encoding='utf-8', errors='replace')
    assert f'MAIN transport={int(not idle)}' in text, label
    loaded = list(map(int, re.search(r'DSP words [0-9a-f]+: ([0-9 ]+)', text)[1].split()))
    want = [TYPES[s] + 1 if s in TYPES else 0 for s in (SWITCH.get(name) or specs)]
    bad = [(i, l, w) for i, (l, w) in enumerate(zip(loaded, want)) if w and l != w]
    with wave.open(str(wav)) as fw:
        pcm = array('h'); pcm.frombytes(fw.readframes(fw.getnframes()))
    pcm = pcm[:8 * 120000]
    peaks = [max(map(abs, pcm[i::8])) for i in range(8)]
    ins, cache = summarize(trace)
    ins, cache = ins[4:], cache[4:]
    if not keep: trace.unlink()
    res = dict(label=label, specs=specs, rows=rows, loaded=loaded, load_errors=bad, peaks=peaks,
               pcm=hashlib.sha256(pcm.tobytes()).hexdigest()[:16],
               pcm_ch=[hashlib.sha256(pcm[i::8].tobytes()).hexdigest()[:12] for i in range(8)],
               ins=ins, cache=cache)
    (out / f'{label}.json').write_text(json.dumps(res), encoding='utf-8')
    return res


def report(r):
    ins = r['ins']; c = r['cache']
    im = [x[0] for x in c]; dm = [x[1] for x in c]; wb = [x[2] for x in c]
    model = [a + 30 * b + 30 * d + 15 * e for a, b, d, e in zip(ins, im, dm, wb)]
    mean = lambda v: round(sum(v) / len(v))
    return (f"{r['label']:<40} ins {mean(ins):>7} / {max(ins):>7}  Imiss {mean(im):>5}/{max(im):>5}"
            f"  Dmiss {mean(dm):>4}/{max(dm):>4}  model {mean(model):>7}/{max(model):>7}"
            f"  peaks {r['peaks']} {'LOAD ERR ' + str(r['load_errors']) if r['load_errors'] else ''}")


# the offset of dm_track.loaded, from the variant's own audio.c
OFF_C = ('#include "audio.c"' + chr(10) + 'const unsigned dm_off[4]={__builtin_offsetof(struct dm_track,loaded),'
         '__builtin_offsetof(struct dm_track,pending),sizeof(struct dm_track),'
         '__builtin_offsetof(struct dm_track,pitch)};' + chr(10))
LOADED = {}
# switch scenarios: the kit after the change (each track a different TYPE than before)
SWITCH = {'switch': ['dens', 'par', 'wave', 'ens', 'ddrw', 'dyn', 'par', 'stat'],
          'switch1': ['par', 'ens', 'stat', 'dens', 'wave', 'ddrw', 'dens', 'par']}

SCENARIOS = {
    'ens8': ['ens'] * 8, 'stat8': ['stat'] * 8, 'par8': ['par'] * 8, 'dyn8': ['dyn'] * 8,
    'wave8': ['wave'] * 8, 'ddrw8': ['ddrw'] * 8, 'dens8': ['dens'] * 8, 'sid8': ['sid'] * 8,
    'saw8': ['saw'] * 8, 'chords8': ['chords'] * 8, 'vo8': ['vo'] * 8, 'pulse8': ['pulse'] * 8,
    'psin8': ['psin'] * 8, 'noise8': ['noise'] * 8, 'sin8': ['sin'] * 8,
    'heavy': ['par', 'ens', 'stat', 'dyn', 'wave', 'ddrw', 'dens', 'par'],
    'heavy-r': ['dens', 'ddrw', 'par', 'wave', 'dyn', 'stat', 'ens', 'par'],
    'light': ['sin', 'noise', 'saw', 'pulse', 'vo', 'psin', 'chords', 'sid'],
    'stock8': ['stock'] * 8,
    'mnm-md': ['par', 'md:13', 'ens', 'md:22', 'dyn', 'md:27', 'wave', 'md:5'],
    'mnm-md-fm': ['par', 'md:13', 'fm', 'ens', 'md:22', 'fm', 'dens', 'stat'],
    'efm8': ['md:%d' % v for v in range(13, 21)],
    'fm8': ['fm'] * 8,
    'switch': ['par', 'ens', 'stat', 'dyn', 'wave', 'ddrw', 'dens', 'par'],
    'switch1': ['par', 'ens', 'stat', 'dyn', 'wave', 'ddrw', 'dens', 'par'],
}

if __name__ == '__main__':
    args = sys.argv[1:]
    variant = args.pop(0)
    opt = lambda k: k in args and (args.remove(k) or True)
    def val(k, d):
        if k in args:
            i = args.index(k); v = args[i + 1]; del args[i:i + 2]; return v
        return d
    modes = val('--modes', 'default').split(',')
    blocks = int(val('--blocks', '96')); workers = int(val('--workers', '3'))
    dense, idle, notes, keep = opt('--dense'), opt('--idle'), opt('--notes'), opt('--keep')
    mod = val('--mod', f'out/{variant}/mods/digimono-st' if (ROOT / f'out/{variant}/mods/digimono-st').exists() else 'mods/digimono-st')
    # offset of dm_track.loaded for this variant's sources
    o = LAB / 'off' / f'{variant}.o'
    o.parent.mkdir(parents=True, exist_ok=True)
    (LAB / 'off/off.c').write_text(OFF_C)
    subprocess.run([SGDK / 'gcc', '-mcpu=54415', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                    '-I', ROOT / 'elekloader/sdk/include', '-I', ROOT / mod, '-c', LAB / 'off/off.c', '-o', o],
                   check=True, env=dict(os.environ, GCC_EXEC_PREFIX=SGDK.as_posix() + '/', PATH=str(SGDK) + os.pathsep + os.environ['PATH']))
    dump = subprocess.check_output([SGDK / 'objdump', '-s', '-j', '.rodata', o], text=True)
    data = bytes.fromhex(''.join(l[6:41].replace(' ', '') for l in dump.splitlines() if l.startswith(' ')))
    at = int(re.search(r'^([0-9a-f]+) R dm_off$', subprocess.check_output([SGDK / 'nm', o], text=True), re.M)[1], 16)
    LOADED[variant] = int.from_bytes(data[at:at + 4], 'big')
    jobs = [(variant, s, SCENARIOS[s], m, dense, idle, notes, blocks, keep, None) for s in args for m in modes]
    with ThreadPoolExecutor(max_workers=workers) as pool:
        for r in pool.map(lambda j: run(*j), jobs):
            print(report(r), flush=True)
