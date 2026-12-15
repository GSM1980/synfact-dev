"""The core's AUDIO meter (mods/core-st/audio-meter.s) in analog-emu's cfbench.

Core 2.15: a valid System info request, checked at a block's exit, arms the
timing for ARM_BLOCKS blocks, so blocks are still timed while the sample
cursors' query (or a PCM write) holds the mailbox; the reply's word 46 is the
arming epoch, which changes whenever a block went untimed. This assembles the
meter alone at its cave address, drives audio_enter/audio_exit block by block
with the mailbox at 0x800 and the DTIM0 registers at 0xfc070000, and checks
the counters, the replies and the epoch.

Usage: test_st_audio_meter_emu.py --cfbench <cfbench executable>
  (cfbench: analog-emu's target/release/cfbench; or set CFBENCH)
Needs the m68k assembler on PATH (docs/SYNTAKT-BUILD.md). Without cfbench it
is skipped, not passed. Nothing here runs on, or is sent to, a unit.
"""
import argparse, os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.devices import syntakt  # noqa: E402

CAVE = 0x40040860
MAGIC, REPLY = 0x48543133, 0x53493134
ARM = 16384


def skipped(why):
    print('SKIPPED: ' + why)
    sys.exit(0)


def request(seq, command=4):
    word = seq << 16 | command
    return 'poke:800:%08x%08x%08x%08x%08x' % (MAGIC, word, 0, 0, (MAGIC + word) & 0xffffffff)


# DTIM0's mode register is a device register in cfbench (poke writes RAM only).
MODE = '''        .text
        .globl set_mode
set_mode:
        moveq #-1,%d0                  | reference: no timer event in the run
        move.l %d0,0xfc070004
        move.l 4(%sp),%d0
        move.w %d0,0xfc070000
        rts
'''


def build(work):
    prefix = os.environ.get('ELEKLOADER_CROSS', syntakt.DEVICE.toolchain['prefix'])
    obj, exe, raw = work / 'meter.o', work / 'meter.elf', work / 'meter.bin'
    (work / 'mode.s').write_text(MODE)
    subprocess.run([prefix + 'as', *syntakt.DEVICE.toolchain['asflags'], '--defsym', 'WITH_METER=1',
                    '-o', str(obj), str(ROOT / 'mods/core-st/audio-meter.s')], check=True)
    subprocess.run([prefix + 'as', *syntakt.DEVICE.toolchain['asflags'], '-o', str(work / 'mode.o'),
                    str(work / 'mode.s')], check=True)
    subprocess.run([prefix + 'ld', '-Ttext=0x%x' % CAVE, '-e', 'audio_enter', '-o', str(exe), str(obj),
                    str(work / 'mode.o')], check=True)
    subprocess.run([prefix + 'objcopy', '-O', 'binary', '-j', '.text', str(exe), str(raw)], check=True)
    out = subprocess.run([prefix + 'nm', str(exe)], capture_output=True, text=True, check=True).stdout
    syms = {m.group(2): int(m.group(1), 16) for m in re.finditer(r'^([0-9a-f]+) \w (\w+)$', out, re.M)}
    return raw, syms


class Unit:
    """One cfbench run: the steps so far, then dumps of the state and the reply."""
    def __init__(self, tool, image, syms):
        self.tool, self.image, self.syms = tool, image, syms
        self.steps = []
        self.mode(0xc3)

    def mode(self, value):
        self.steps.append('%x:%x' % (self.syms['set_mode'], value))

    def block(self, n=1):
        self.steps += ['%x' % self.syms['audio_enter'], '%x' % self.syms['audio_exit']] * n

    def poke_state(self, word, value):
        self.steps.append('poke:%x:%08x' % (self.syms['audio_state'] + 4 * word, value))

    def read(self):
        steps = self.steps + ['dump:%x:16' % self.syms['audio_state'], 'dump:%x:16' % (self.syms['audio_state'] + 32),
                              'dump:8a0:16', 'dump:818:2']
        out = subprocess.run([str(self.tool), str(self.image), '%x' % CAVE, *steps],
                             capture_output=True, text=True, timeout=600)
        if out.returncode:
            raise SystemExit('cfbench failed: ' + out.stderr.strip())
        dumps = re.findall(r'^dump [0-9a-f]+ x\d+: peak \d+; ([-\d ]+) \.\.\.$', out.stdout, re.M)

        def words(text):
            h = [int(v) & 0xffff for v in text.split()]
            return [h[i] << 16 | h[i + 1] for i in range(0, len(h) - 1, 2)]
        state = words(dumps[0]) + words(dumps[1])
        reply = words(dumps[2])
        ack = words(dumps[3])[0]
        return {'busy': state[1], 'last': state[2], 'blocks': state[4], 'on': state[5], 'arm': state[7], 'epoch': state[8],
                'magic': reply[0], 'generation': reply[1], 'reply_blocks': reply[5], 'reply_epoch': reply[6],
                'ack': ack}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cfbench', type=Path, default=os.environ.get('CFBENCH'))
    a = ap.parse_args()
    if not a.cfbench or not Path(a.cfbench).is_file():
        skipped('no cfbench (analog-emu target/release/cfbench; --cfbench or CFBENCH)')
    failures = []

    def check(what, cond):
        print(('ok   ' if cond else 'FAIL ') + what)
        if not cond:
            failures.append(what)
    with tempfile.TemporaryDirectory() as tmp:
        image, syms = build(Path(tmp))
        u = Unit(a.cfbench, image, syms)
        u.block()
        s = u.read()
        check('no request: nothing timed, nothing armed', s['blocks'] == 0 and s['arm'] == 0 and s['epoch'] == 0)
        u.steps.append(request(1))
        u.block()
        s = u.read()
        check('a request at an untimed block arms the timing and starts epoch 1, no reply yet',
              s['arm'] == ARM and s['epoch'] == 1 and s['blocks'] == 0 and s['generation'] == 0)
        u.block()
        s = u.read()
        check('the next block is timed and answers: generation 1, epoch 1, acknowledged',
              s['blocks'] == 1 and s['busy'] > 0 and s['magic'] == REPLY and s['generation'] == 1 and s['reply_epoch'] == 1
              and s['reply_blocks'] == 1 and s['ack'] == (1 << 16 | 1))
        u.steps.append(request(2, command=6))      # the sample cursors' query takes the mailbox
        u.block(3)
        s = u.read()
        check('blocks under the cursors\' query are still timed (1.3.0 core: not)',
              s['blocks'] == 4 and s['arm'] == ARM - 3 and s['generation'] == 1)
        u.steps.append(request(3))
        u.block()
        s = u.read()
        check('System info\'s next request: one reply with every block, the same epoch',
              s['generation'] == 3 and s['reply_blocks'] == 5 and s['reply_epoch'] == 1 and s['arm'] == ARM)
        u.steps.append(request(4, command=6))
        u.poke_state(7, 1)                          # the last armed block
        u.block(3)
        s = u.read()
        check('the timing lapses after its last armed block', s['blocks'] == 6 and s['arm'] == 0 and s['epoch'] == 1)
        u.steps.append(request(5))
        u.block()
        s = u.read()
        check('a request after the lapse arms again with a new epoch', s['epoch'] == 2 and s['blocks'] == 6
              and s['generation'] == 3)
        u.block()
        s = u.read()
        check('its reply carries epoch 2', s['generation'] == 5 and s['reply_epoch'] == 2 and s['reply_blocks'] == 7)
        u.mode(0xc1)
        u.block()
        s = u.read()
        check('timer mode c1 still times (it becomes c3)', s['blocks'] == 8 and s['arm'] == ARM)
        u.steps.append(request(6, command=6))
        u.mode(0xc0)
        u.block()
        s = u.read()
        check('an unexpected timer mode disarms and times nothing', s['blocks'] == 8 and s['arm'] == 0 and s['on'] == 0)
        u.mode(0xc3)
        u.steps.append(request(7))
        u.block(2)
        s = u.read()
        check('after it, the next request starts epoch 3', s['epoch'] == 3 and s['generation'] == 7
              and s['reply_epoch'] == 3 and s['blocks'] == 9)
    if failures:
        raise SystemExit('FAIL: %d check(s)' % len(failures))
    print('PASS: AUDIO meter arming, epochs and replies (%d bytes of code, %d of state)'
          % (syms['audio_code_end'] - CAVE, 36))


if __name__ == '__main__':
    main()
