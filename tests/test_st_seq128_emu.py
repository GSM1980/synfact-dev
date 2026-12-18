"""The 128-step tracks (mods/seq128-st) in Unicorn, over the stock OS 1.42 MAIN.

Builds main.c and sites.s, with the step service it shares with Playhead
(mods/seqstep-st), at a fixed address, with the firmware's UI
accessors (the view, its track and page, the edited pattern, the LED setter)
answered by Python, and checks: the UI's sites go in at the first tick over
stock bytes only, the sequencer's only while the playing pattern has a track
past 64; every stock instruction a sequencer site covers gives what the
stock gives while no track is past 64; the scale menu's length goes past 64
in per-track mode independently of master length, and hands the stock 64;
such a track counts to its length and each step goes to
the trig preparation with the image of its half and step & 63, after
Playhead's order over the whole length; PAGE,
PAGE+TRIG and the LEDs; a bank change swaps the halves exactly and back; the
stock image only sees steps 1..64 (the track mirror, the lane update, the
compress, the encode, the decode); every pattern keeps its steps 65..128
across pattern changes and lengths back to 64.

    python tests/test_st_seq128_emu.py --stock <Syntakt OS 1.42 .syx>

$SGDK_BIN must hold SGDK 2.11's m68k toolchain (docs/SYNTAKT-BUILD.md).
"""
import argparse
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = ROOT / 'mods/seq128-st'
sys.path.insert(0, str(ROOT))
from elekloader import syx  # noqa: E402
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

LOAD = 0x47880000            # past the slots (47420000..4784f2c0)
RETURN = 0x47f00000
STACK = 0x47e00000
API = 0x47d00000
PATTERNS, SIZE, TRACK = 0x40a39b34, 0x2138c, 0x499
P = PATTERNS + 2 * SIZE
Q = PATTERNS + 5 * SIZE
SHADOW = 0x45dd0000
STEP, LAST, LOOP = 0x43bd83fc, 0x43bd8416, 0x43bd853c
NOW = 0x43bd8430
T_IMG = SHADOW + SIZE
RECS, REC_ROOM = 0x47420000, 0xb000   # each pattern's record: bytes, has, want[13], ovf, tracks, lanes
REC = lambda k: (RECS + REC_ROOM * k if k < 97 else 0x45ee0000 + REC_ROOM * (k - 97) if k < 123
                 else 0x45e40000 + 0x40000 + REC_ROOM * (k - 123))
LOCKS, LOCKS_SIZE = 0x3bc5, 0x2447
KIT = 0x41ad6134 + 2 * 0x1618  # live kit 2: Playhead's modes for pattern P
FAKE = 0x47c00000            # the fake app, view, pattern object and its vtable
SITES = {0x4008d178: (0x1232, 0x1800, 0x660c), 0x4008cf78: (0x2f05, 0x42a7, 0x7396),
         0x4008cf8c: (0x2f05, 0x42a7, 0x7396), 0x4008c27c: (0x2f00, 0x2f08, 0x2f39),
         0x4008d230: (0x139e, 0x0800, 0x2247), 0x4008b7be: (0x41f9, 0x43bd, 0x8414),
         0x4008b954: (0x1028, 0x0458, 0x670c), 0x4008bdbc: (0x1028, 0x0458, 0x670c),
         0x4008d564: (0x203c, 0x0002, 0x1374), 0x4008d2c6: (0x203c, 0x0002, 0x1374),
         0x400404ae: (0x2f2a, 0x0080, 0x4eb9), 0x400400aa: (0xb282, 0x6f1e, 0x2f02),
         0x4003f324: (0x7203, 0x4287, 0xcc81), 0x40036f92: (0x4286, 0x49f9, 0x4000, 0x8366),
         0x400d30f0: (0x4fef, 0xfff0, 0x48d7, 0x1c04), 0x400d351a: (0xd082, 0x4a82, 0x6f1a),
         0x400d3d66: (0x4879, 0x4025, 0x0cb8), 0x400d317a: (0x4fef, 0xffd4, 0x48d7, 0x7cfc),
         0x400a7e1a: (0x4fef, 0xffd4, 0x48d7, 0x7cfc), 0x40017870: (0x4eb9, 0x400a, 0x82f4),
         0x4001788a: (0x4eb9, 0x400a, 0x8192), 0x400154c4: (0x4eb9, 0x400a, 0x8264),
         0x400161b2: (0x4eb9, 0x400a, 0x8264), 0x4001a3f6: (0x4eb9, 0x400a, 0x8264),
         0x400b0c30: (0x4eb9, 0x400a, 0x8264), 0x400b0e72: (0x4eb9, 0x400a, 0x8264),
         0x40019e38: (0x4eb9, 0x400a, 0x80c0), 0x400085c8: (0x4eb9, 0x400a, 0xe3b0),
         0x40018292: (0x4eb9, 0x400a, 0xe3b0), 0x4001a794: (0x4eb9, 0x400a, 0xe3b0),
         0x4006ef60: (0x4eb9, 0x400a, 0xe3b0), 0x4006efb2: (0x4eb9, 0x400a, 0xe3b0),
         0x400c1e28: (0x4eb9, 0x400a, 0xe070),
         0x400aeea2: (0x4eba, 0x921c, 0x486a, 0x5c00),
         0x400bd3fa: (0x223c, 0xf0f0, 0xf0f0), 0x400a81f4: (0x784e, 0xb882, 0x6d42),
         0x400400cc: (0x5182, 0x7003, 0xb082), 0x4002a43c: (0x588f, 0x4a80, 0x6700),
         0x4002a3a6: (0x4a28, 0x0458, 0x56c0), 0x400400e2: (0x4eb9, 0x4001, 0x635a),
         0x40028834: (0x4eb9, 0x4001, 0x635a), 0x4003ef6a: (0x4eb9, 0x4001, 0x635a),
         0x4003eee2: (0x4281, 0x49f9, 0x4000, 0x8336), 0x4003efdc: (0x7004, 0x5289, 0xb089),
         0x4008dbe2: (0x203c, 0x0002, 0x1388), 0x4008dbf6: (0x203c, 0x0002, 0x1388),
         0x4001ecda: (0x2002, 0x4680, 0xd080), 0x400c216c: (0x202f, 0x0008, 0x6c04),
         0x400c3016: (0x4eb9, 0x4008, 0xb838)}
STORE, CHUNK, STORE_END = 0x03500000, 0x8000, 0x0f000000
TABLE_AT = lambda i: STORE + CHUNK * i
DISK_PAT = lambda k, c: STORE + 0x10000 + 0x10000 * (2 * k + c)
CAT_AT = lambda i: STORE + 0x1010000 + CHUNK * i
BLK0 = STORE + 0x1020000
NBLK = (STORE_END - BLK0) // CHUNK
BLK = lambda b: BLK0 + CHUNK * b
BUF = 0x45e40000
STAGE, CATBUF, TABBUF, HEADBUF = BUF, BUF + 0x20000, BUF + 0x28000, BUF + 0x30000
USABLE = CATBUF + 16 + 12 * 128
NEXT = USABLE + (NBLK + 7) // 8
ORPH = 64
ORPHS = NEXT + 2 * NBLK                    # catalog version 3: the orphans, then each file's signature
SIGS = ORPHS + 12 * ORPH
CAT_SIZE = SIGS - CATBUF + 8 * (128 + ORPH) + 4
CAT2_SIZE = 16 + 12 * 128 + (NBLK + 7) // 8 + 2 * NBLK + 4
IO = API + 0x200                 # the core's storage io: read, write, sectors
READ, SECTORS, WRITE = API + 0x300, API + 0x310, API + 0x320
PROJECT_IMG = 0x40653514
ARGS = API + 0x400
KEPT = (UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_A2, UC_M68K_REG_A3,
        UC_M68K_REG_A6)


def build(sgdk, work):
    tool = lambda n: str(pathlib.Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    env = dict(os.environ, GCC_EXEC_PREFIX=str(sgdk).rstrip('/\\') + '/', PATH=str(sgdk) + os.pathsep + os.environ['PATH'])
    run = lambda a: subprocess.run([str(x) for x in a], check=True, env=env, capture_output=True, text=True).stdout
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-fkeep-static-functions', '-I', ROOT / 'elekloader/sdk/include']
    run([tool('gcc')] + flags + ['-c', HERE / 'main.c', '-o', work / 'main.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', HERE / 'sites.s', '-o', work / 'sites.o'])
    service = ROOT / 'mods/seqstep-st'
    run([tool('gcc')] + flags + ['-c', service / 'seq-direction.c', '-o', work / 'steps.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', service / 'seq-direction.s', '-o', work / 'steps_s.o'])
    (work / 'state.c').write_text('unsigned int lfo3_lane_limit=80,lfo3_native_keep=79;\n'   # state-st 1.1's two
                                  # state-st's lane stores, by matrix, as lfo3_owned_lanes_get/put keep them
                                  'typedef unsigned short h;static struct{unsigned m;h mask[13];h v[13][16][64];}fs[16];'
                                  'unsigned fake_lanes_refuse;unsigned (*lfo3_lane_census)(unsigned,unsigned,unsigned);\n'
                                  'static int fx(unsigned m){int i;for(i=0;i<16;i++)if(fs[i].m==m)return i;'
                                  'for(i=0;i<16;i++)if(!fs[i].m){fs[i].m=m;return i;}return -1;}\n'
                                  'unsigned lfo3_owned_register(unsigned m){return fx(m)>=0;}\n'
                                  # state-st's writer mutex (recursive): its depth, and the deepest seen
                                  'unsigned fake_writer,fake_writer_max;void lfo3_writer_enter(void){if(++fake_writer>fake_writer_max)'
                                  'fake_writer_max=fake_writer;}void lfo3_writer_leave(void){fake_writer--;}\n'
                                  'unsigned lfo3_owned_lanes_get(unsigned m,unsigned t,h *b){int i=fx(m),p,j;unsigned k;'
                                  'if(i<0||t>=13)return 0;k=fs[i].mask[t];if(b)for(p=0;p<16;p++)for(j=0;j<64;j++)'
                                  'b[p*64+j]=(k>>p)&1?fs[i].v[t][p][j]:0xffff;return k;}\n'
                                  'unsigned lfo3_owned_lanes_put(unsigned m,unsigned t,const h *b,unsigned k){int i=fx(m),p,j,n=0;unsigned u;'
                                  'if(i<0||t>=13||!b||fake_lanes_refuse)return 0;for(u=0;u<13;u++)if(u!=t)for(p=0;p<16;p++)'
                                  'n+=(fs[i].mask[u]>>p)&1;for(p=0;p<16;p++)n+=(k>>p)&1;if(n>79)return 0;fs[i].mask[t]=k;'
                                  'for(p=0;p<16;p++)for(j=0;j<64;j++)fs[i].v[t][p][j]=(k>>p)&1?b[p*64+j]:0xffff;return 1;}\n'
                                  # the firmware calls core 2.17's Data objects make
                                  'unsigned int fw_empty_string[1];void core_fn_manager(void){}\n'
                                  'void fw_info_copy(void *d,const void *s){unsigned char *a=d;const unsigned char *b=s;'
                                  'int i;for(i=0;i<124;i++)a[i]=b[i];}\n'
                                  'void fw_string_ctor(void *s,const char *t,void *a){(void)a;*(const char **)s=t;}\n'
                                  'void fw_string_assign(void *s,const char *t){*(const char **)s=t;}\n'
                                  # core 2.17's project manager notifications, logged
                                  'unsigned core_events[32][4],core_event_n;volatile unsigned core_project_depth;\n'
                                  'int core_parameter_provider(unsigned q,unsigned *a,void *r,unsigned *v){(void)r;(void)v;'
                                  'if(core_event_n<32){core_events[core_event_n][0]=q;core_events[core_event_n][1]=a[0];'
                                  'core_events[core_event_n][2]=a[1];core_events[core_event_n][3]=a[2];core_event_n++;}'
                                  'return 0;}\n')
    run([tool('gcc')] + flags + ['-c', work / 'state.c', '-o', work / 'state.o'])
    core = ROOT / 'mods/core-st'                     # core 2.17's Data objects, as the core builds them
    run([tool('gcc')] + flags + ['-I', core, '-c', core / 'data-objects.c', '-o', work / 'data.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', core / 'data-objects.s', '-o', work / 'data_s.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', core / 'project-operations.s', '-o', work / 'events.o'])
    (work / 'p.ld').write_text('SECTIONS { .image 0x%x : { *(.text*) *(.run*) *(.rodata*) *(.data*) . = ALIGN(4); '
                               '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % LOAD)
    run([tool('ld'), '--no-warn-rwx-segments', '-T', work / 'p.ld', '-o', work / 'p.elf', work / 'main.o', work / 'sites.o',
         work / 'steps.o', work / 'steps_s.o', work / 'state.o', work / 'data.o', work / 'data_s.o',
         work / 'events.o'])
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', work / 'p.elf', work / 'p.bin'])
    undefined = [s for s in run([tool('nm'), '-u', work / 'p.elf']).split() if s != 'U']
    assert undefined == [], undefined
    symbols = {}
    for line in run([tool('nm'), work / 'p.elf']).splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    return (work / 'p.bin').read_bytes(), symbols


class Proto:
    def __init__(self, main, image, symbols):
        self.s = symbols
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.reg_write(UC_M68K_REG_SR, 0x2000)
        u.mem_map(0x40000000, 0x08000000)
        u.mem_write(0x40000400, main)
        u.mem_write(LOAD, image)
        self.stops = set()
        self.stopped = None
        self.hooks = {symbols['seq128_code16']: self.code16, symbols['seq128_sync']: lambda: self.ret(0),
                      symbols['playhead_seq_code16']: self.code16, symbols['playhead_seq_sync']: lambda: self.ret(0)}
        u.hook_add(UC_HOOK_CODE, self.on_code)
        self.api()

    def w8(self, at, v): self.u.mem_write(at, bytes([v & 0xff]))
    def w16(self, at, v): self.u.mem_write(at, struct.pack('>H', v & 0xffff))
    def w32(self, at, v): self.u.mem_write(at, struct.pack('>I', v & 0xffffffff))
    def r8(self, at): return self.u.mem_read(at, 1)[0]
    def r16(self, at): return struct.unpack('>H', bytes(self.u.mem_read(at, 2)))[0]
    def r32(self, at): return struct.unpack('>I', bytes(self.u.mem_read(at, 4)))[0]
    def var(self, name): return self.r32(self.s[name])

    def api(self):
        smz, ui, host = API, API + 0x10, API + 0x80
        self.w32(smz, 1); self.w32(smz + 4, ui)
        self.w32(ui, 6); self.w32(ui + 40, host)
        self.w32(host, 12)
        for k in range(128):                           # DDR is not cleared at boot
            self.u.mem_write(REC(k), b'\x5a' * 64)
        assert self.call('proto_initialize', smz) == 0

    def ret(self, value):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.reg_write(UC_M68K_REG_D0, value)
        self.u.reg_write(UC_M68K_REG_A7, sp + 4)
        self.u.reg_write(UC_M68K_REG_PC, self.r32(sp))

    def on_code(self, u, at, size, user):
        if at in self.stops:
            self.stopped = at
            u.emu_stop()
        elif at in self.hooks:
            self.hooks[at]()

    def code16(self):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.code(self.r32(sp + 4), self.r32(sp + 8))
        self.ret(0)

    def code(self, at, half):
        """A code write: Unicorn keeps translated blocks, so drop the ones there."""
        self.w16(at, half)
        self.u.ctl_remove_cache(at & ~0xfff, (at & ~0xfff) + 0x1000)

    def call(self, name, *args):
        sp = STACK - 4 * len(args) - 4
        for i, a in enumerate(args):
            self.w32(sp + 4 + 4 * i, a)
        self.w32(sp, RETURN)
        self.u.reg_write(UC_M68K_REG_A7, sp)
        self.stops = {RETURN}
        self.u.emu_start(self.s[name] if isinstance(name, str) else name, RETURN + 2)
        return self.u.reg_read(UC_M68K_REG_D0)

    def run(self, at, stops, regs):
        """From `at` with `regs` until one of `stops`; the registers after."""
        sp = STACK - 0x100
        base = {UC_M68K_REG_D1: 0x11111111, UC_M68K_REG_D2: 0x22222222, UC_M68K_REG_D3: 0x33333333,
                UC_M68K_REG_D4: 0x44444444, UC_M68K_REG_D5: 0x55555555, UC_M68K_REG_D6: 0x66666666,
                UC_M68K_REG_D7: 0x77777777, UC_M68K_REG_A0: 0x4a0a0a0a, UC_M68K_REG_A1: 0x4a1a1a1a,
                UC_M68K_REG_A2: 0x4a2a2a2a, UC_M68K_REG_A3: 0x4a3a3a3a, UC_M68K_REG_A4: 0x4a4a4a4a,
                UC_M68K_REG_A5: 0x4a5a5a5a, UC_M68K_REG_A6: 0x4a6a6a6a, UC_M68K_REG_A7: sp}
        base.update(regs)
        for r, v in base.items():
            self.u.reg_write(r, v)
        self.stops = set(stops)
        self.stopped = None
        self.u.emu_start(at, 0x7ffffffe)
        assert self.stopped in stops, hex(self.u.reg_read(UC_M68K_REG_PC))
        out = {r: self.u.reg_read(r) for r in base}
        out['at'] = self.stopped
        out['sp0'] = sp
        return out, base


def pattern(p, per_track=1, master=1, lengths=(64, 64, 16), loop=(0, 0, 0)):
    p.w8(P + 0x21379, per_track)
    for at in (P, Q):
        p.w8(at + 0x21379, per_track)
        p.w16(at + 0x21374, master)
        for t in range(13):
            p.w16(at + TRACK * t + 0x3c9, lengths[t] if t < len(lengths) else 0)
            p.w8(at + TRACK * t + 0x458, loop[t] if t < len(loop) else 0)


def advance(p, pat, t, new_step, new_loop):
    """The stock advance after its increments; -> (step kept?, loop wrap?)."""
    p.w8(STEP + t, new_step)
    p.w8(LOOP + t, new_loop)
    out, base = p.run(0x4008d178, {0x4008d1bc, 0x4008d1c6}, {
        UC_M68K_REG_D1: 0x21379, UC_M68K_REG_A2: pat, UC_M68K_REG_A3: pat + TRACK * t, UC_M68K_REG_D2: t,
        UC_M68K_REG_A0: 0x12345600 | new_step, UC_M68K_REG_D0: 0x0000ab00 | new_loop,
        UC_M68K_REG_A4: STEP + t, UC_M68K_REG_A5: LOOP + t})
    for r in KEPT:
        assert out[r] == base[r], r
    return p.r8(STEP + t), out['at'] == 0x4008d1bc


def trig(p, site, back, t, pat, step):
    p.w8(STEP + t, step)
    out, base = p.run(site, {back}, {UC_M68K_REG_D0: pat, UC_M68K_REG_D6: t, UC_M68K_REG_A6: STEP + t,
                                     UC_M68K_REG_D5: 0x5555, UC_M68K_REG_A1: 0x41ad5134})
    sp = out[UC_M68K_REG_A7]
    assert sp == out['sp0'] - 24
    pushed = [p.r32(sp + 4 * i) for i in range(6)]
    assert pushed[0] == t and pushed[2] == 0x41ad5134 and pushed[4] == 0 and pushed[5] == 0x5555, pushed
    for r in (UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D7, UC_M68K_REG_A2,
              UC_M68K_REG_A3, UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6):
        assert out[r] == base[r], r
    return pushed[1], pushed[3]


def mid(p, t, step):
    out, base = p.run(0x4008c27c, {0x4008c288}, {UC_M68K_REG_D0: step, UC_M68K_REG_D2: t, UC_M68K_REG_A0: 0x41ad5134})
    sp = out[UC_M68K_REG_A7]
    assert sp == out['sp0'] - 16
    pushed = [p.r32(sp + 4 * i) for i in range(4)]
    assert pushed[0] == t and pushed[2] == 0x41ad5134, pushed
    for r in (UC_M68K_REG_D1, UC_M68K_REG_D7, UC_M68K_REG_A0) + KEPT:   # d0: the call's result replaces it
        assert out[r] == base[r], r
    return pushed[1], pushed[3]


def ui_copy(p, t, last, step):
    p.w8(LAST + t, last); p.w8(STEP + t, step)
    out, base = p.run(0x4008d230, {0x4008d23a}, {
        UC_M68K_REG_D0: t, UC_M68K_REG_D4: p.r32(NOW), UC_M68K_REG_A6: LAST + t, UC_M68K_REG_A5: STEP + t,
        UC_M68K_REG_A1: 0x444e3370, UC_M68K_REG_A4: 0x444e337d + t, UC_M68K_REG_D7: 0x444e33cc})
    assert out[UC_M68K_REG_D0] == t + 1 and out[UC_M68K_REG_A1] == 0x444e33cc
    assert (out[UC_M68K_REG_A6], out[UC_M68K_REG_A5], out[UC_M68K_REG_A4]) == (LAST + t + 1, STEP + t + 1, 0x444e337e + t)
    for r in (UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D7,
              UC_M68K_REG_A2, UC_M68K_REG_A3):
        assert out[r] == base[r], r
    return p.r8(0x444e3370 + t), p.r8(0x444e337d + t)


def shown(p, t, last):
    p.w8(LAST + t, last)
    return p.call(0x4008b7ac, t)


def loop_tests(p, symbols, var8, f):
    """The Page Loop over 8 pages: track 0 (100 steps) and 1 (128) of P go past 64, 2 does not."""
    def capture(block, mask):
        out, _ = p.run(0x4002a43c, {0x4002a444, 0x4002a4ce}, {UC_M68K_REG_D0: block, UC_M68K_REG_D4: mask})
        return out['at']
    k = (P - PATTERNS) // SIZE
    assert capture(0, 0x30) == 0x4002a4ce and p.r8(REC(k)) == 0              # no block: the stock's exit
    assert capture(P + TRACK, 0x30) == 0x4002a444 and p.r8(REC(k)) == 0      # another track's call: kept once
    assert capture(P, 0x30) == 0x4002a444 and p.r8(REC(k)) == 0x30           # pages 5 and 6
    empty = bytes([0x30, 0]) + struct.pack('>HH', 20, 0) + bytes(14)        # a record with a loop and nothing else
    p.u.mem_write(FAKE + 0x20000, empty); assert p.call('rec_valid', FAKE + 0x20000) == 1
    assert [var8('seq128_loop_n', t) for t in range(3)] == [32, 32, 0]
    capture(P, 0x60)                                                          # pages 6 and 7: 80..95, 96..99
    assert [var8('seq128_loop_n', t) for t in range(3)] == [20, 32, 0]
    assert [var8('seq128_loop_tab', 128 * 0 + i) for i in (0, 15, 16, 19)] == [80, 95, 96, 99]
    capture(P, 0x20)                                                          # page 6 only: 80..95
    # the advance: loop[t] wraps at the loop's count, step[t] at the length
    assert advance(p, P, 1, 5, 15) == (5, False) and advance(p, P, 1, 5, 16) == (5, True)
    assert advance(p, P, 2, 9, 9) == (9, False)                               # a stock track: no loop
    # the trig: the step in the track's order, then table[step % n], then its half
    assert trig(p, 0x4008cf78, 0x4008cf86, 1, P, 3) == (SHADOW, 19)           # step 83
    assert trig(p, 0x4008cf8c, 0x4008cf9a, 1, P, 40) == (SHADOW, 24)          # 40 % 16 = 8: step 88
    assert trig(p, 0x4008cf78, 0x4008cf86, 2, P, 10) == (P, 10)
    assert ui_copy(p, 1, 3, 4) == (19, 20) and shown(p, 1, 3) == 19           # steps 83 and 84
    assert ui_copy(p, 2, 10, 11) == (10, 11)
    # the stock remap inside the trig preparation leaves a 128 track alone
    p.w8(P + TRACK * 1 + 0x458, 16); p.w8(P + TRACK * 2 + 0x458, 16)
    for site, back, offset in ((0x4008b954, (0x4008b95a, 0x4008b966), UC_M68K_REG_A4),
                               (0x4008bdbc, (0x4008bdc2, 0x4008bdce), UC_M68K_REG_D4)):
        for image, t, at in ((P, 1, back[1]), (SHADOW, 1, back[1]), (P, 2, back[0]), (P, 3, back[1])):
            out, _ = p.run(site, set(back), {UC_M68K_REG_A2: image, offset: TRACK * t,
                                             UC_M68K_REG_A0: image + TRACK * t, UC_M68K_REG_D3: 5})
            assert out['at'] == at and out[UC_M68K_REG_D3] == 5, (hex(site), hex(image), t)
    # the UI's "has a Page Loop": no for a 128 track, its UI step is the loop's
    for t, at in ((1, 0x4002a3b2), (2, 0x4002a3ac)):
        out, _ = p.run(0x4002a3a6, {0x4002a3ac, 0x4002a3b2}, {UC_M68K_REG_A0: P + TRACK * t, UC_M68K_REG_D0: P + TRACK * t})
        assert out['at'] == at and out[UC_M68K_REG_D0] & 255 == (0 if t == 1 else 255), t
    p.w8(P + TRACK * 1 + 0x458, 0); p.w8(P + TRACK * 2 + 0x458, 0)
    # PAGE + TRIG 13..16 toggle pages 5..8 while the edited pattern has a 128 track
    for trig_index, at in ((8, 0x400400d4), (12, 0x400400d4), (15, 0x400400d4), (16, 0x40040110)):
        out, _ = p.run(0x400400cc, {0x400400d4, 0x40040110}, {UC_M68K_REG_D2: trig_index})
        assert out['at'] == at and out[UC_M68K_REG_D2] == trig_index - 8, trig_index
    # the mask: a pattern with a 128 track reads its record's, and the stock's byte follows
    obj = FAKE + 0x200
    kept = (f.track, f.page, f.pattern, p.r8(STEP + 1), p.r8(STEP + 2))
    f.pattern = P
    p.w8(obj + 0x664, 0x01)
    assert p.call('seq128_mask_get', obj, 0x77777701) == 0x20 and p.r8(obj + 0x664) == 0x20
    f.pattern = PATTERNS + 9 * SIZE                                           # none past 64: the stock's
    assert p.call('seq128_mask_get', obj, 0x77777701) == 0x77777701
    f.pattern = P
    p.w32(STACK - 0x100, obj); p.w8(obj + 0x664, 0)                        # the toggle's read, through the site
    out, _ = p.run(0x400400e2, {0x400400e8}, {UC_M68K_REG_D0: obj})
    assert out[UC_M68K_REG_D0] & 255 == 0x20 and out[UC_M68K_REG_D1] == 0x11111111
    # PAGE held: trigs 1..8 the 8 pages, 9..16 the 8-page loop (page 6 here)
    p.w32(0x405d460c, FAKE + 0x9000)                                         # the trigs' LED ids (a RAM table)
    for i in range(16):
        p.w32(FAKE + 0x9000 + 4 * i, 0x100 + i)
    leds = {p.call(0x40008336, i): i for i in range(16)}
    def view(t, page, loop_page, blink):
        f.track, f.page, f.leds = t, page, []
        fp = FAKE + 0x8000
        p.w8(fp - 37, blink); p.w32(fp - 36, page)
        p.w8(STEP + t, 3)                                                       # its loop plays step 83: page 6
        out, _ = p.run(0x4003eee2, {0x4003f00a, 0x4003efe4}, {
            UC_M68K_REG_D3: t, UC_M68K_REG_D6: 4, UC_M68K_REG_D7: 0, UC_M68K_REG_D2: 0x4d4d4d4d,
            UC_M68K_REG_D4: obj, UC_M68K_REG_A5: loop_page, UC_M68K_REG_A6: fp, UC_M68K_REG_A3: 0x4000828a})
        return out, {leds[l]: (mode, pal) for _, l, mode, pal in f.leds if l in leds}
    out, got = view(1, 1, 0, 0)
    assert out['at'] == 0x4003f00a and out[UC_M68K_REG_A5] == 0x40008220
    want = {i: (2, 3 if i == 1 else 2 if i == 5 else 20) for i in range(8)}
    want.update({8 + i: (2, 2 if i == 5 else 13) for i in range(8)})
    assert got == want, got
    out, got = view(1, 1, 0xffffffff, 1)                                     # stopped, blink on
    assert got[5] == (2, 20) and got[13] == (2, 9) and got[1] == (2, 3)
    p.w32(symbols['bank'], 1)                                                 # editing pages 5..8
    out, got = view(1, 2, 0, 1)
    assert got[6] == (2, 3) and got[2] == (2, 20)
    p.w32(symbols['bank'], 0)
    out, got = view(2, 0, 0, 0)                     # a track of 64 of the same pattern: its pages, the 8-page loop
    assert out['at'] == 0x4003f00a and sorted(got) == list(range(16)) and got[4] == (1, 3) and got[13] == (2, 9)
    f.pattern = PATTERNS + 9 * SIZE                                           # a pattern with none past 64: stock
    out, got = view(2, 0, 0, 0)
    assert out['at'] == 0x4003efe4 and sorted(got) == list(range(12))
    f.pattern = P
    live_tests(p, symbols, var8)
    f.track, f.page, f.pattern, f.leds = kept[0], kept[1], kept[2], []
    p.w8(STEP + 1, kept[3]); p.w8(STEP + 2, kept[4])
    capture(P, 0)
    assert [var8('seq128_loop_n', t) for t in range(3)] == [0, 0, 0] and p.r8(REC(k)) == 0
    assert trig(p, 0x4008cf78, 0x4008cf86, 1, P, 3) == (P, 3)


def live_tests(p, symbols, var8):
    """Live recording: tracks 0 (100) and 1 (128) of P past 64, loop on page 6 (80..95), track 1 at step 83."""
    real = lambda i: var8('st_steps_ui_real', i)
    assert ui_copy(p, 1, 3, 4) == (19, 20) and (real(1), real(17)) == (83, 84)
    # the record message: the real step of a 128 track, the stock's otherwise
    for site, back, at, idx in ((0x4008dbe2, 0x4008dbf0, 0x444e3370 + 1, 1), (0x4008dbf6, 0x4008dc04, 0x444e337d + 1, 17)):
        for t, ui, want in ((1, None, real(idx)), (1, 5, 5), (2, None, None)):
            p.w8(at + (t - 1), ui if ui is not None else real(idx) & 63) if t == 1 else p.w8(at + 1, 9)
            out, _ = p.run(site, {back}, {UC_M68K_REG_D3: t, UC_M68K_REG_A0: P, UC_M68K_REG_A3: 0x444e3370,
                                          UC_M68K_REG_A5: 0x444e337c, UC_M68K_REG_D2: 0x2222})
            assert out[UC_M68K_REG_D7] & 0xff == (want if want is not None else 9), (hex(site), t, ui)
            assert out[UC_M68K_REG_D1] == p.r32(P + 0x21388) and out[UC_M68K_REG_D2] == 0x2222
    p.w8(0x444e3371, 19); p.w8(0x444e337e, 20)
    # the recorder: the step's half in the live pattern first
    live = lambda t: var8('seq128_live_half', t)
    a, b = half(p, P, 1), half(p, SHADOW, 1)
    assert live(1) == 0
    out, _ = p.run(0x4001ecda, {0x4001ecec}, {UC_M68K_REG_D4: 1, UC_M68K_REG_D2: 83})
    assert out[UC_M68K_REG_D2] == 19 and out[UC_M68K_REG_D1] == 63 and live(1) == 1, (out[UC_M68K_REG_D2], live(1), hex(p.var("st_steps_pattern")), var8("st_steps_len", 1))
    assert half(p, P, 1) == b and half(p, SHADOW, 1) == a
    assert p.call('seq128_rec_step', 1, 10) == 10 and live(1) == 0 and half(p, P, 1) == a
    assert p.call('seq128_rec_step', 2, 70) == 63 and p.call('seq128_rec_step', 2, 0xffffffff) == 0
    assert p.call('seq128_rec_step', 2, 12) == 12 and live(2) == 0
    # live recording: the recording object, then the UI's step follows the playing half
    obj = FAKE + 0xb000
    p.w8(obj + 361, 1)
    p.w32(STACK - 0x100 + 4, obj)
    playing = (p.r32(0x43bd8424), p.r32(0x43bd83bc))
    p.w32(0x43bd8424, 1); p.w32(0x43bd83bc, 0)
    out, _ = p.run(0x400c3016, {0x400c301c}, {UC_M68K_REG_D0: 0})
    assert p.var('seq128_rec_obj') == obj and out[UC_M68K_REG_D0] == 1
    def ui_step(t):
        p.w32(STACK - 0x100 + 8, t)
        out, _ = p.run(0x400c216c, {0x400c2172, 0x400c2176}, {UC_M68K_REG_A1: 0x4a1a1a1a, UC_M68K_REG_D0: 0})
        assert out[UC_M68K_REG_A1] == 0x4a1a1a1a and out[UC_M68K_REG_D0] == t
        return out['at']
    assert ui_step(1) == 0x400c2176 and live(1) == 1                         # step 83 plays: half B
    assert ui_step(2) == 0x400c2176 and live(2) == 0                         # a stock track: nothing
    p.w8(obj + 361, 0)                                                        # not recording live: no change
    p.call('seq128_rec_step', 1, 10)
    assert ui_step(1) == 0x400c2176 and live(1) == 0
    p.w32(0x43bd8424, playing[0]); p.w32(0x43bd83bc, playing[1])
    p.w32(symbols['seq128_rec_obj'], 0)
    assert half(p, P, 1) == a and half(p, SHADOW, 1) == b


def behaviour(p):
    """Everything the sites decide, for the cases the prototype must keep stock."""
    pattern(p)
    r = []
    for t, s in ((0, 64), (0, 63), (2, 16), (2, 5), (0, 128)):
        r.append(advance(p, Q, t, s, s))
    pattern(p, per_track=0)
    p.w16(P + 0x21374, 32); p.w16(Q + 0x21374, 32)
    r.append(advance(p, P, 0, 32, 32))
    pattern(p, loop=(0, 0, 8))
    r.append(advance(p, P, 2, 9, 8))
    pattern(p)
    for t, pat, s in ((0, Q, 70), (2, P, 70), (0, P, 10)):
        r.append(trig(p, 0x4008cf78, 0x4008cf86, t, pat, s))
        r.append(trig(p, 0x4008cf8c, 0x4008cf9a, t, pat, s))
    p.w32(NOW, P)
    r.append(mid(p, 2, 70)); r.append(mid(p, 0, 10)); r.append(mid(p, 0, 0xffffffc8))
    r.append(ui_copy(p, 2, 70, 71)); r.append(ui_copy(p, 0, 10, 11)); r.append(ui_copy(p, 0, 255, 0))
    r.append(shown(p, 2, 70)); r.append(shown(p, 0, 10)); r.append(shown(p, 13, 0))
    return r


class Fake:
    """The firmware's UI accessors and the callees the guards wrap, in Python."""

    def __init__(self, p):
        self.p, self.track, self.page, self.pattern = p, 0, 0, P
        self.pages_set, self.leds, self.calls = [], [], []
        p.w32(FAKE + 0x200, FAKE + 0x300)            # the pattern object -> its vtable
        p.w32(FAKE + 0x300 + 40, FAKE + 0x400)       # vtable[10]: its header
        arg = lambda i: p.r32(p.u.reg_read(UC_M68K_REG_A7) + 4 + 4 * i)
        h = p.hooks
        h[0x4016e9c8] = lambda: p.ret(FAKE)                       # the app
        h[0x40018458] = lambda: p.ret(FAKE + 0x100)               # its view
        h[0x40019000] = lambda: p.ret(FAKE + 0x180)               # its pattern slot
        h[0x40016056] = lambda: p.ret(FAKE + 0x200)               # its pattern object
        h[FAKE + 0x400] = lambda: p.ret(self.pattern + 0x21360)
        h[0x4001ff74] = lambda: p.ret(self.track)
        h[0x40020172] = lambda: p.ret(self.page)
        h[0x40022a10] = lambda: (self.pages_set.append(arg(1)), setattr(self, 'page', arg(1)), p.ret(0))
        h[0x4000828a] = lambda: (self.leds.append((arg(0), arg(1), arg(2) & 0xff, arg(3))), p.ret(0))
        for name, at in (('update', 0x400a82f4), ('compress', 0x400a8192), ('encode', 0x400a8264),
                         ('decode', 0x400a80c0), ('project', 0x400ae3b0)):
            h[at] = (lambda n: lambda: self.callee(n))(name)

    def callee(self, name):
        p = self.p
        self.calls.append((name, bytes(p.u.mem_read(p.s['seq128_live_half'], 13)),
                           bytes(p.u.mem_read(P, 0x40))))
        p.ret(1)


def half(p, img, t):
    b, l = img + TRACK * t, img + LOCKS + LOCKS_SIZE * t
    return bytes(p.u.mem_read(b, 0x3c0)) + bytes(p.u.mem_read(b + 0x3d8, 0x40)) + bytes(p.u.mem_read(l, LOCKS_SIZE))


def fill_half(p, img, t, rnd):
    b, l = img + TRACK * t, img + LOCKS + LOCKS_SIZE * t
    p.u.mem_write(b, bytes(rnd.randrange(256) for _ in range(0x3c0)))
    p.u.mem_write(b + 0x3d8, bytes(rnd.randrange(256) for _ in range(0x40)))
    p.u.mem_write(l, bytes(rnd.randrange(256) for _ in range(LOCKS_SIZE)))


class Disk:
    """The eMMC gap as the core's io reads and writes it, and the power-off writer."""

    def __init__(self, p):
        self.p, self.data, self.writes = p, {}, []
        arg = lambda i: p.r32(p.u.reg_read(UC_M68K_REG_A7) + 4 + 4 * i)
        p.w32(IO, READ); p.w32(IO + 4, WRITE); p.w32(IO + 8, SECTORS)
        p.hooks[WRITE] = lambda: (self.write(arg(0) * 512, bytes(p.u.mem_read(arg(2), arg(1)))), p.ret(0))
        p.w32(API + 0x80 + 4, IO)
        p.hooks[READ] = lambda: (p.u.mem_write(arg(2), self.read(arg(0) * 512, arg(1))), p.ret(0))
        p.hooks[SECTORS] = lambda: p.ret(0x1d5a000)
        p.hooks[0x400bce58] = lambda: (self.write(arg(0) * 512, bytes(p.u.mem_read(arg(1), CHUNK)), True), p.ret(0))

    def read(self, at, n):
        return b''.join(self.data.get(a, b'\0' * 512) for a in range(at, at + n, 512))

    def write(self, at, data, chunk=False):
        assert STORE <= at and at + len(data) <= STORE_END and not at % (CHUNK if chunk else 512), hex(at)
        self.writes.append(at)
        for i in range(0, len(data), 512):
            self.data[at + i] = data[i:i + 512]


def mkrec(rnd, cols, wants=None):
    """A record: one track per entry of `cols` (its number of lock columns)."""
    body, has, want = b'', 0, [0] * 13
    for t, n in enumerate(cols):
        has |= 1 << t
        want[t] = (wants or {}).get(t, 0)
        m = sum(1 << c for c in range(n)).to_bytes(9, 'little')
        body += bytes(rnd.randrange(256) for _ in range(0x400)) + bytes(71) + m
        body += bytes(rnd.randrange(255) for _ in range(128 * n))
    return struct.pack('>IH', 20 + len(body), has) + bytes(want) + b'\0' + body


def store_tests(p, symbols):
    """Steps 4b and 4c: the working copy, the catalog and the project files."""
    import random
    rnd = random.Random(4)
    disk = Disk(p)
    var = p.var
    w32 = lambda n, v: p.w32(symbols[n], v)
    where = lambda k: p.r8(symbols['where'] + k)
    rec_crc = lambda k: p.r32(symbols['rec_crc'] + 4 * k)
    rec = lambda k: bytes(p.u.mem_read(REC(k), p.r16(REC(k) + 2)))
    records = lambda: {k: rec(k) for k in range(128) if p.r16(REC(k) + 4)}
    usable = lambda b: (p.r8(USABLE + b // 8) >> (b % 8)) & 1
    ent = lambda k: struct.unpack('>HHII', bytes(p.u.mem_read(CATBUF + 16 + 12 * k, 12)))
    query = lambda q, *a: (p.u.mem_write(ARGS, b''.join(struct.pack('>I', v) for v in a)),
                           p.call('proto_query', q, ARGS, 0, 0))

    def put(k, data):                                  # a record as the UI leaves it
        p.u.mem_write(REC(k), data)
        assert p.call('rec_valid', REC(k)) == 1
        p.w32(symbols['rec_crc'] + 4 * k, p.call('rec_sum', k))

    def boot():
        p.call('table_clear')
        w32('restored', 0); w32('store', 0)
        p.call('restore')

    def pats():
        return [a for a in disk.writes if DISK_PAT(0, 0) <= a < CAT_AT(0)]

    # Steps 1..64 with no lanes past the stock block here (lanes_tests has them).
    for img in [PATTERNS + SIZE * k for k in range(128)] + [SHADOW, T_IMG]:
        for t in range(13):
            p.u.mem_write(img + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
    assert var('store') == 0
    # The power-off site goes in with the UI's and keeps the registers.
    assert p.r16(0x400bd3fa) == 0x4ef9
    out, base = p.run(0x400bd3fa, {0x400bd400}, {UC_M68K_REG_D0: 0x10101010})
    assert out[UC_M68K_REG_D1] == 0xf0f0f0f0 and not disk.writes and out[UC_M68K_REG_A7] == out['sp0']
    for r in (UC_M68K_REG_D0, UC_M68K_REG_A0, UC_M68K_REG_A1) + KEPT:
        assert out[r] == base[r], r
    for k in range(128):                               # each pattern's encoded steps 1..64
        p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * k, bytes([k]) * 64)

    # Records: each track's block, flags, the columns with a lock; the rest reads FFFFh.
    p.call('gather')
    assert sorted(records()) == [2, 5] and p.r16(REC(2) + 4) == 3 | 1 << 12 and p.r16(REC(5) + 4) == 1
    lk = SHADOW + LOCKS + LOCKS_SIZE * 2               # a sparse track: two columns with a lock
    p.u.mem_write(lk, b'\xff' * LOCKS_SIZE); p.u.mem_write(lk + 0x2400, bytes(71))
    p.w8(lk + 0x2400 + 3, 1); p.w16(lk + 144 * 9 + 2 * 3, 0x1234); p.w16(lk + 144 * 63 + 2 * 71, 0x0042)
    p.u.mem_write(STAGE, bytes(0x8000))
    n = p.call('track_pack', STAGE, 0x8000, SHADOW, 2)
    assert n == 0x450 + 2 * 128 and bytes(p.u.mem_read(STAGE + 0x447, 9)) == bytes([8, 0, 0, 0, 0, 0, 0, 0, 0x80])
    before = half(p, SHADOW, 2)
    p.u.mem_write(lk, bytes(LOCKS_SIZE))
    assert p.call('track_unpack', SHADOW, 2, STAGE, n) == n and half(p, SHADOW, 2) == before
    assert p.call('track_pack', STAGE, 0x400, SHADOW, 2) == 0 and p.call('track_unpack', SHADOW, 2, STAGE, n - 1) == 0
    # Its room: 13 tracks (the FX track too) of 158 lanes fit, in the
    # first 124 records and in the last four; a record past the room drops columns, counted.
    big = mkrec(rnd, [13] * 2 + [12] * 11, {12: 128})   # 158 lanes in 13 tracks
    assert len(big) <= REC_ROOM
    for k in (40, 123, 124, 127):
        p.u.mem_write(REC(k), big); assert p.call('rec_valid', REC(k)) == 1
    assert REC(123) + REC_ROOM <= 0x4784f2c0 and REC(127) + REC_ROOM <= 0x45ee0000 and REC(124) >= HEADBUF + 0x1000
    for k in (123, 124, 127):
        p.call('rec_empty', k)
    p.u.mem_write(REC(40), big); assert p.call('rec_valid', REC(40)) == 1
    p.w32(REC(40), len(big) - 1); assert p.call('rec_valid', REC(40)) == 0
    p.u.mem_write(REC(40), mkrec(rnd, [1], {0: 64})); assert p.call('rec_valid', REC(40)) == 0   # 64 is not past 64
    p.call('rec_empty', 40)
    # PackBits round trips.
    for data in (bytes(rnd.randrange(256) for _ in range(300)), b'\0' * 9000, b'ab' * 200 + b'\5' * 131,
                 bytes([7]) * 2 + bytes([9]) * 3 + b'x'):
        p.u.mem_write(FAKE + 0x1000, data)
        n = p.call('pack', FAKE + 0x1000, len(data), FAKE + 0x8000, 0x4000)
        assert 0 < n <= len(data) + len(data) // 128 + 1
        assert p.call('unpack', FAKE + 0x8000, n, FAKE + 0x10000, len(data)) == len(data)
        assert bytes(p.u.mem_read(FAKE + 0x10000, len(data))) == data
        assert p.call('unpack', FAKE + 0x8000, n, FAKE + 0x10000, len(data) - 1) == 0

    # No catalog: the store is scanned first; nothing is written, a save waits.
    p.call('restore')
    assert var('store') == 1 and var('scan_at') == STORE and not var('old_ours')
    p.call('seq128_powerdown'); query(40, 3, 1)
    assert not disk.writes and var('pending_save') == 4
    # Something not blank where the tables, copies or catalog go: no store.
    disk.data[STORE + 0x30000 + 512] = b'\1' * 512
    w32('scan_at', STORE + 0x30000); p.call('scan_tick')
    assert var('store') == 3
    # 0.9's zone, where its table is, is ours.
    w32('store', 1); w32('old_ours', 1); w32('scan_at', STORE + 0x30000); p.call('scan_tick')
    assert var('store') == 1 and var('scan_at') == STORE + 0x40000
    w32('old_ours', 0); del disk.data[STORE + 0x30000 + 512]
    # In the files' area, a block not blank is never used.
    disk.data[BLK(1) + 1024] = b'SAMP' + bytes(508)
    w32('scan_at', BLK(0)); p.call('scan_tick')
    assert usable(0) and not usable(1)
    p.u.mem_write(USABLE, b'\xff' * ((NBLK + 7) // 8)); p.w8(USABLE, 0xfd)    # as if all of it was read
    # The last 64 KiB: the catalog, the table, then the save that waited.
    saved = records()
    w32('scan_at', STORE_END - 0x10000); p.call('scan_tick')
    assert var('store') == 2 and var('pending_save') == 0 and var('file_saves') == 1
    assert disk.writes[:2] == [CAT_AT(1), TABLE_AT(1)] and disk.writes[-2:] == [CAT_AT(0), TABLE_AT(0)]
    start, blocks, fseq, fbytes = ent(3)
    nxt = lambda b: p.r16(NEXT + 2 * b)
    assert (start, blocks) == (0, 2) and (nxt(0), nxt(2)) == (2, 0xffff)    # block 1 is not usable
    assert BLK(0) in disk.writes and BLK(2) in disk.writes and var('base_slot') == 3
    assert all(where(k) == (1 if k in saved else 0) for k in range(128))

    # Power-off, nothing changed: the table only. Interrupted UI work: nothing.
    disk.writes.clear(); p.call('seq128_powerdown')
    assert disk.writes == [TABLE_AT(1)]
    w32('busy', 1); disk.writes.clear(); p.call('seq128_powerdown'); w32('busy', 0)
    assert not disk.writes
    # An edit of P's steps 65..128 (the playing pattern is 9): its record to
    # working copy 0, then copy 1.
    assert var('st_steps_pattern') == PATTERNS + 9 * SIZE
    edit = lambda k, x: put(k, rec(k)[:27] + bytes([rec(k)[27] ^ x]) + rec(k)[28:])
    edit(2, 0xff)
    disk.writes.clear(); p.call('seq128_powerdown')
    assert disk.writes == [DISK_PAT(2, 0), TABLE_AT(0)] and where(2) == 2
    assert disk.read(DISK_PAT(2, 0), (len(rec(2)) + 511) & ~511)[:len(rec(2))] == rec(2)
    edit(2, 0x0f)
    w32('flux', 2); w32('moving', 1)                   # the UI was writing P's record
    disk.writes.clear(); p.call('seq128_powerdown'); w32('flux', 0xffffffff); w32('moving', 0)
    assert disk.writes == [TABLE_AT(1)]                # the record being written is left
    disk.writes.clear(); p.call('seq128_powerdown')
    assert disk.writes == [DISK_PAT(2, 1), TABLE_AT(0)] and where(2) == 3
    # Boot: P from its working copy, Q from the file.
    saved = records()
    boot()
    assert records() == saved and where(2) == 3 and where(5) == 1 and var('base_slot') == 3
    # A copy whose CRC disagrees: that pattern opens with 64 steps, the others come back.
    a = DISK_PAT(2, 1) + 512; good = disk.data[a]
    disk.data[a] = bytes([good[0] ^ 1]) + good[1:]
    boot()
    assert sorted(records()) == [5] and where(2) == 0
    disk.data[a] = good; boot(); assert records() == saved
    # Two tables: the newer valid one; a cut in it leaves the one before.
    t0 = disk.data[TABLE_AT(0)]
    disk.data[TABLE_AT(0)] = bytes([t0[0] ^ 1]) + t0[1:]
    boot(); assert where(2) == 2 and records()[5] == saved[5]
    disk.data[TABLE_AT(0)] = t0; boot(); assert records() == saved

    # Many records waiting: 16 of two chunks at most per power-off (1 MiB);
    # while running, more than 12 waiting go one a tick.
    two = {k: mkrec(rnd, [13] * 11 + [10]) for k in range(20, 40)}
    assert all(CHUNK < len(r) <= REC_ROOM for r in two.values())
    for k, r in two.items():
        put(k, r)
    disk.writes.clear(); p.call('seq128_powerdown')
    assert len(pats()) == 32 and disk.writes[-1] in (TABLE_AT(0), TABLE_AT(1))
    assert sum(where(k) >= 2 for k in two) == 16
    disk.writes.clear(); p.call('seq128_powerdown')
    assert len(pats()) == 8 and all(where(k) >= 2 for k in two)
    for k in range(40, 54):
        put(k, mkrec(rnd, [1]))
    disk.writes.clear(); p.call('drain')
    assert disk.writes == [DISK_PAT(40, 0), TABLE_AT(var('wseq') & 1)] and var('drained') == 1
    p.call('drain'); p.call('drain')
    assert var('drained') == 2                         # 12 waiting: they wait for the power-off
    saved = records()
    boot()
    assert sorted(records()) == sorted(k for k in saved if k < 41 or k == 5 or k == 41)
    assert all(records()[k] == saved[k] for k in records())

    # A project save: a new file in free blocks (the old one is kept until
    # the catalog names the new one), the catalog, the working table.
    for k in range(20, 54):
        p.call('rec_empty', k)
    saved = records()
    disk.writes.clear(); query(40, 3, 0)
    assert not disk.writes                             # a failed native save: nothing
    query(40, 3, 1)
    start2, blocks2, fseq2, _ = ent(3)
    assert start2 == 3 and fseq2 > fseq and disk.writes[-2:] == [CAT_AT(p.r32(CATBUF + 8) & 1), TABLE_AT(var('wseq') & 1)]
    assert all(where(k) == (1 if k in saved else 0) for k in range(128))
    query(40, 7, 1)
    assert ent(7)[0] == 0 and nxt(0) == 2              # the blocks the first file of slot 3 left
    # Load: the slot's file; NEW PROJECT: nothing; a slot never saved: nothing.
    query(27, PROJECT_IMG)
    assert records() == {} and var('base_slot') == 0xffffffff
    query(27, PROJECT_IMG + 4)                         # another project object: not the working one
    query(41, 3, 1)
    assert records() == saved and var('base_slot') == 3 and var('file_loads') == 1
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 2, b'\x99')   # another project (0.29: the same one
    query(41, 9, 1)                                            # finds its file in slot 3, moved_tests)
    assert records() == {} and var('base_slot') == 0xffffffff
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 2, bytes([2]))
    # A pattern whose steps 1..64 are not the ones it was saved with opens with 64 steps.
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, b'\xee')
    query(41, 3, 1)
    assert sorted(records()) == [2] and records()[2] == saved[2] and var('file_dropped') == 1
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, bytes([5]))
    # 0.24: a slot's save encodes into the manager's container, not the working
    # one (older until 4001a82e encodes it after the save): the prints are the
    # saved container's, which the working one equals at the next load.
    SLOTIMG = 0x47000000                                     # a free part of the emulated RAM
    p.call('drop_file', 7); p.w32(symbols['file_drops'], 0)   # slot 7 holds the same project (moved_tests)
    query(41, 3, 1); assert records() == saved
    p.u.mem_write(SLOTIMG, bytes(p.u.mem_read(PROJECT_IMG, 0x200 + 0x5c00 * 128)))
    p.u.mem_write(SLOTIMG + 0x200 + 0x5c00 * 5, b'\x77')         # the save wrote a change
    p.call('seq128_project_check', SLOTIMG)
    query(40, 3, 1)
    assert var('saved_image') == 0
    query(41, 3, 1); assert sorted(records()) == [2]          # the working one is still older
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, b'\x77')   # as the load leaves it
    query(41, 3, 1); assert records() == saved
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, bytes([5]))
    query(40, 3, 1); query(41, 3, 1); assert records() == saved
    # 0.27: a load checks the file against the prints of the container the slot
    # was read into (400c1e28, before the decode), not an encode made after
    # it nor the working one (the mirror's, older).
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, b'\x66')   # the mirror: the project before
    p.u.mem_write(SLOTIMG, bytes(p.u.mem_read(PROJECT_IMG, 0x200 + 0x5c00 * 128)))
    p.u.mem_write(SLOTIMG, bytes.fromhex('beefbace'))
    p.u.mem_write(SLOTIMG + 0x200 + 0x5c00 * 5, bytes([5]))       # the slot's bytes
    p.call('seq128_load_seen', SLOTIMG)
    assert var('load_print_ok') == 1
    p.u.mem_write(SLOTIMG + 0x200 + 0x5c00 * 5, b'\x55')         # an encode after the read
    p.call('seq128_project_check', SLOTIMG)
    query(41, 3, 1); assert records() == saved and var('load_print_ok') == 0
    query(41, 3, 1); assert sorted(records()) == [2]              # no read seen: the working one
    p.u.mem_write(SLOTIMG, b'\0\0\0\0')
    p.call('seq128_load_seen', SLOTIMG); assert var('load_print_ok') == 0
    query(41, 3, 1); assert sorted(records()) == [2]              # not a container: the working one
    p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * 5, bytes([5]))
    query(41, 3, 1); assert records() == saved
    # A file whose header is not whole: nothing from it.
    h = BLK(ent(3)[0]); good = disk.data[h]
    disk.data[h] = bytes([good[0] ^ 1]) + good[1:]
    query(41, 3, 1); assert records() == {}
    disk.data[h] = good
    query(41, 3, 1); assert records() == saved
    # Boot after a load and an edit: the file and the working copy.
    put(5, mkrec(rnd, [2], {0: 96}))
    p.call('seq128_powerdown')
    saved = records()
    boot(); assert records() == saved and where(5) >= 2 and where(2) == 1
    # Free space in pieces: a file takes any free blocks, chained.
    p.u.mem_write(USABLE, bytes([0x49]) * ((NBLK + 7) // 8))
    for k in (60, 61, 62, 63):
        put(k, mkrec(rnd, [13] * 11 + [10], {0: 128}))
    saved = records()
    query(40, 12, 1)
    st, bl, _, _ = ent(12)
    blocks = [st]
    for _ in range(bl - 1):
        blocks.append(nxt(blocks[-1]))
    assert bl >= 6 and nxt(blocks[-1]) == 0xffff and all(usable(b) for b in blocks)
    assert all(b2 - b1 > 1 for b1, b2 in zip(blocks, blocks[1:]))
    query(27, PROJECT_IMG); query(41, 12, 1)
    assert records() == saved
    boot(); assert records() == saved
    # A catalog whose chains do not hold: not valid.
    p.u.mem_write(FAKE + 0x20000, bytes(p.u.mem_read(CATBUF, CAT_SIZE)))
    assert p.call('cat_ok', FAKE + 0x20000) == 1
    p.w16(FAKE + 0x20000 + 16 + 12 * 12 + 2, bl + 1)
    p.w32(FAKE + 0x20000 + CAT_SIZE - 4, p.call('crc', FAKE + 0x20000, CAT_SIZE - 4))
    assert p.call('cat_ok', FAKE + 0x20000) == 0
    # No room: the save leaves the catalog as it was.
    p.u.mem_write(USABLE, bytes((NBLK + 7) // 8))
    before = bytes(p.u.mem_read(CATBUF, CAT_SIZE))
    disk.writes.clear(); query(40, 11, 1)
    assert not disk.writes and var('file_error') == 1 and bytes(p.u.mem_read(CATBUF, CAT_SIZE)) == before
    p.u.mem_write(USABLE, b'\xff' * ((NBLK + 7) // 8))
    manager_tests(p, symbols, disk, query, records, ent, boot)
    moved_tests(p, symbols, disk, query, records, ent, boot, put, rnd)
    transfer_tests(p, symbols, disk, query, records, ent, boot, put, rnd)


def manager_tests(p, symbols, disk, query, records, ent, boot):
    """Core 2.17: the project manager's workers told to modules (42 {worker, result, capture}), and the
    module's copy and drop of a slot's file."""
    var = p.var
    CAP, BOX, VEC, SL = FAKE + 0x31000, FAKE + 0x31010, FAKE + 0x31020, FAKE + 0x31040
    COPY, PASTE, CLEAR, CLEAR_MANY, DELETE_MANY = 0x4005a788, 0x4005a7aa, 0x4005a7d0, 0x4005a828, 0x4005a8a2
    # The core: each worker as is, then 42 with its result and capture.
    result = [1]
    for at in (COPY, PASTE, CLEAR, CLEAR_MANY, DELETE_MANY, 0x4005ba50):
        p.hooks[at] = lambda: p.ret(result[0])
    p.w32(0x43bd83bc, 0)                                # not playing
    log = lambda: [tuple(p.r32(symbols['core_events'] + 16 * i + 4 * j) for j in range(4))
                   for i in range(p.r32(symbols['core_event_n']))]
    p.w32(symbols['core_event_n'], 0)
    assert p.call('core_project_copy', CAP) == 1
    result[0] = 0; assert p.call('core_project_paste', CAP) == 0
    assert log() == [(42, COPY, 1, CAP), (42, PASTE, 0, CAP)] and p.r32(symbols['core_project_depth']) == 0
    # The module reads the slots (syntakt/project.h): copy 12, paste into 30.
    p.w32(CAP, BOX); p.w32(BOX, 12)
    saved = records()
    assert ent(12)[1] and not ent(30)[1]
    query(42, COPY, 1, CAP); p.w32(BOX, 30)
    query(42, PASTE, 0, CAP); assert not ent(30)[1]       # a failed paste: nothing
    query(42, PASTE, 1, CAP)
    assert ent(30)[1] == ent(12)[1] and ent(30)[0] != ent(12)[0] and var('file_copies') == 1
    query(27, PROJECT_IMG); query(41, 30, 1)
    assert records() == saved and var('base_slot') == 30
    boot(); assert records() == saved
    # A clear drops the file; the working project's base hands its records over.
    query(42, CLEAR, 1, CAP)
    assert ent(30)[1] == 0 and var('file_drops') == 1 and var('base_slot') == 0xffffffff
    assert records() == saved
    boot(); assert records() == saved and ent(30)[1] == 0
    cleared = bytes(p.u.mem_read(PROJECT_IMG + 0x200, 0x5c00 * 128))
    p.u.mem_write(PROJECT_IMG + 0x200, bytes(0x5c00 * 128))  # a cleared slot loads an empty project
    query(41, 30, 1); assert records() == {}
    p.u.mem_write(PROJECT_IMG + 0x200, cleared)
    # A selection: every slot of it; a slot past 127 is not one.
    query(40, 5, 1); query(40, 7, 1); query(40, 9, 1)
    p.w32(BOX, VEC); p.w32(VEC, SL); p.w32(VEC + 4, SL + 12)
    for i, s in enumerate((5, 200, 7)):
        p.w32(SL + 4 * i, s)
    query(42, DELETE_MANY, 1, CAP)
    assert ent(5)[1] == 0 and ent(7)[1] == 0 and ent(9)[1] and var('file_drops') == 3
    p.w32(SL, 9); query(42, CLEAR_MANY, 1, CAP); assert ent(9)[1] == 0
    query(42, 0x4005ba50, 1, CAP); query(42, COPY, 1, 0x12345)  # another worker, a capture that does not hold
    # A paste from a slot with no file: the target's goes.
    p.w32(CAP, BOX); p.w32(BOX, 31); query(42, COPY, 1, CAP)
    p.w32(BOX, 12); query(42, PASTE, 1, CAP); assert ent(12)[1] == 0
    # While the transfer holds the store: done at the next tick, the paste first
    # (the clipboard holds the copied slot as it was then).
    query(40, 12, 1); assert ent(12)[1]
    query(42, COPY, 1, CAP)
    p.w32(symbols['held'], 1)
    p.w32(BOX, VEC); p.w32(SL, 12); p.w32(VEC + 4, SL + 4); query(42, DELETE_MANY, 1, CAP)
    p.w32(BOX, 33); query(42, PASTE, 1, CAP)
    assert ent(12)[1] and not ent(33)[1]
    p.w32(symbols['held'], 0); p.call('proto_tick', 0)
    assert ent(12)[1] == 0 and ent(33)[1] and var('file_copies') == 2


def moved_tests(p, symbols, disk, query, records, ent, boot, put, rnd):
    """0.29: a project moved, copied or swapped where the core does not tell (Transfer's own operations on
    the unit's storage) finds its file by its prints; a slot's own file another project's takes the place
    of is kept as an orphan; catalog version 2 becomes version 3."""
    var = p.var
    orph = lambda j: struct.unpack('>HHII', bytes(p.u.mem_read(ORPHS + 12 * j, 12)))
    sig = lambda i: (p.r32(SIGS + 8 * i), p.r8(SIGS + 8 * i + 4))
    orphans = lambda: [j for j in range(ORPH) if orph(j)[1]]

    def img(tag):                                       # the loaded project: each pattern's steps 1..64
        for k in range(128):
            p.u.mem_write(PROJECT_IMG + 0x200 + 0x5c00 * k, bytes([k ^ tag]) * 64)

    def project(tag, recs, slot):                       # a project with these records, saved into slot
        img(tag); query(27, PROJECT_IMG)
        for k, r in recs.items():
            put(k, r)
        query(40, slot, 1)
        assert records() == recs and ent(slot)[1]

    def load(tag, slot):
        img(tag); query(27, PROJECT_IMG); query(41, slot, 1)
        return records()

    for sl in range(40, 60):
        p.call('drop_file', sl)
    for j in range(ORPH):
        assert not orph(j)[1]
    X = {2: mkrec(rnd, [2]), 5: mkrec(rnd, [3, 1])}
    Y = {3: mkrec(rnd, [1, 2])}
    project(0, X, 50); project(0x40, Y, 51)
    assert sig(50)[1] == 2 and sig(51)[1] == 3
    # Moved to an empty slot: a copy of the file it left; that slot keeps its own.
    copies = var('file_copies')
    assert load(0, 52) == X and ent(52)[1] and ent(50)[1] and var('file_copies') == copies + 1
    assert ent(52)[0] != ent(50)[0] and sig(52) == sig(50) and var('base_slot') == 52
    # Swapped: each slot's own file is the other project's. The first load keeps its own as an orphan.
    assert load(0x40, 50) == Y and orphans() == [0] and ent(50)[1]
    assert load(0, 51) == X and len(orphans()) == 2
    boot(); assert load(0x40, 50) == Y and load(0, 51) == X and len(orphans()) == 2   # it stays so
    # Only an orphan holds it: the orphan becomes the slot's, as it is (no copy).
    for sl in (50, 51, 52):
        p.call('drop_file', sl)
    copies = var('file_copies'); before = orphans()
    o = [j for j in before if sig(128 + j)[1] == 3][0]
    blocks = orph(o)[:2]
    assert load(0x40, 53) == Y and ent(53)[:2] == blocks and o not in orphans() and var('file_copies') == copies + 1
    assert load(0x40, 53) == Y and p.call('file_head', 53) == 1
    # Another project: nothing matches, nothing moves.
    n = len(orphans()); assert load(0x11, 54) == {} and not ent(54)[1] and len(orphans()) == n
    # A slot's own file of its project wins over any other.
    project(0x40, {3: mkrec(rnd, [2])}, 55)
    mine = records(); assert load(0x40, 55) == mine
    # All orphans taken: the oldest goes for the newest.
    keep = bytes(p.u.mem_read(CATBUF, CAT_SIZE))
    for j in range(ORPH):
        p.u.mem_write(ORPHS + 12 * j, struct.pack('>HHII', 0, 1, 1000 + j, 0))
    p.w32(ORPHS + 12 * 7 + 4, 10)                       # the oldest
    e55 = ent(55); p.call('orphan', 55)
    assert orph(7) == e55 and not ent(55)[1] and orph(8)[2] == 1008
    p.u.mem_write(CATBUF, keep)
    # Short of room: the oldest orphans go before a save fails.
    assert orphans()
    p.u.mem_write(FAKE + 0x20000, bytes(p.u.mem_read(USABLE, (NBLK + 7) // 8)))
    taken = set()
    for i in list(range(128)) + [128 + j for j in range(ORPH)]:
        e = ent(i) if i < 128 else orph(i - 128)
        b = e[0]
        for _ in range(e[1]):
            taken.add(b); b = p.r16(NEXT + 2 * b)
    free = bytearray((NBLK + 7) // 8)
    for b in taken:
        free[b // 8] |= 1 << (b % 8)
    p.u.mem_write(USABLE, bytes(free))                  # no block free but the files'
    n = len(orphans()); p.w32(symbols['file_error'], 0)
    project(0x40, {3: mkrec(rnd, [3])}, 56)
    assert len(orphans()) < n and var('file_error') == 0
    p.u.mem_write(USABLE, bytes(p.u.mem_read(FAKE + 0x20000, (NBLK + 7) // 8)))
    # Version 2's catalog (0.11..0.28): read once, then version 3 with each slot's signature.
    sigs = {i: sig(i) for i in range(128) if ent(i)[1]}
    v2 = bytearray(p.u.mem_read(CATBUF, CAT2_SIZE))
    struct.pack_into('>I', v2, 4, 2); struct.pack_into('>I', v2, 12, CAT2_SIZE)
    struct.pack_into('>I', v2, CAT2_SIZE - 4, 0)
    p.u.mem_write(FAKE + 0x20000, bytes(v2)); struct.pack_into('>I', v2, CAT2_SIZE - 4,
                                                             p.call('crc', FAKE + 0x20000, CAT2_SIZE - 4))
    p.u.mem_write(FAKE + 0x20000, bytes(v2))
    assert p.call('cat2_ok', FAKE + 0x20000) == 1 and p.call('cat_ok', FAKE + 0x20000) == 0
    pad = bytes(v2) + bytes(-len(v2) % 512)
    for c in (0, 1):
        for i in range(0, len(pad), 512):
            disk.data[CAT_AT(c) + i] = pad[i:i + 512]
        for i in range(len(pad), 0x8000, 512):
            disk.data.pop(CAT_AT(c) + i, None)
    disk.writes.clear(); boot()
    assert var('store') == 2 and p.r32(CATBUF + 4) == 3 and disk.writes[:1] in ([CAT_AT(0)], [CAT_AT(1)])
    assert {i: sig(i) for i in range(128) if ent(i)[1]} == sigs and not orphans()
    assert load(0x40, 56)


def transfer_tests(p, symbols, disk, query, records, ent, boot, put, rnd):
    """Step 6: a project's file out to Transfer and back in, through core 2.17's Data objects."""
    import zlib
    var = p.var
    PATH, PTR, OUT, HDR, ST = FAKE + 0x30000, FAKE + 0x30100, FAKE + 0x30200, FAKE + 0x30400, FAKE + 0x30500
    assert p.call('core_data_provider_set', symbols['x_provider']) == 1

    def route(path):
        """The core's ev_fs_route answer: None declined, False refused, else the descriptor."""
        p.u.mem_write(PATH, path.encode() + b'\0'); p.w32(PTR, PATH)
        p.u.mem_write(OUT, bytes(0x84))
        if not p.call('core_data_route', 0, PTR, OUT):
            return None
        if not p.r8(OUT):
            return False
        i = OUT + 8
        return dict(at=i, kind=p.r32(i + 4), perm=p.r16(i + 8), address=p.r32(i + 12), bytes=p.r32(i + 16),
                    id=p.r32(i + 20), validate=p.r32(i + 108), written=p.r32(i + 76))

    def read(path):
        d = route(path)
        assert d and d['perm'] & 2, (path, d)
        if d['kind'] == 1:
            return bytes(p.u.mem_read(d['address'], d['bytes']))
        return disk.read(d['address'], (d['bytes'] + 511) & ~511)[:d['bytes']]

    def write(path, body, ok=True):
        """DataWriteOpen, the header check, the writer's check, the body, DataWriteClose's completion."""
        d = route(path)
        assert d and d['perm'] & 4, (path, d)
        hdr = bytearray(31); struct.pack_into('>I', hdr, 13, 8); struct.pack_into('>I', hdr, 21, d['id'])
        struct.pack_into('>I', hdr, 25, len(body)); p.u.mem_write(HDR, bytes(hdr))
        p.u.mem_write(ST, bytes(16))
        p.call('core_data_check_header', ST, d['at'] + 108, HDR)
        if not p.r8(ST):
            return 'header'
        p.w32(d['at'] + 16, len(body))                # the header length replaces info.bytes
        if p.call('core_data_write', 0, d['at'], ST):
            return 'writer'
        disk.write(d['address'], body + bytes(-len(body) % 512))
        p.u.mem_write(ST, b'\x01' + bytes(15))
        p.call('core_data_finish', d['at'] + 76, HDR, ST)
        return 'ok' if p.r8(ST) else 'refused'

    # A project with records, saved to slot 20.
    for k in range(128):
        p.call('rec_empty', k)
    for k in (1, 9, 77):
        put(k, mkrec(rnd, [13] * 6 + [2], {0: 128}))
    put(30, mkrec(rnd, [1] * 13, {12: 100}))
    saved = records()
    query(40, 20, 1)
    # Export: the info, then each part where it is.
    x = struct.unpack('>8I', read('/seq128/21'))
    assert x[0] == 0x53313258 and x[3] == 20 and x[5] == 2560 and x[7] == 1 + (x[6] + CHUNK - 1) // CHUNK and x[7] >= 3
    parts = [read('/seq128/21/%d' % i) for i in range(x[7])]
    # 0.26: the event log at /seq128-log: the save just made, its records.
    log = read('/seq128-log')
    mg, ver, size, count = struct.unpack_from('>4I', log)
    assert mg == 0x5331324c and ver == 1 and size == len(log) == 32 + 16 * 128 and count > 0
    ents = [struct.unpack_from('>BBHIII', log, 32 + 16 * (i % 128)) for i in range(max(0, count - 128), count)]
    assert ents[-1][:2] == (4, 20) and ents[-1][5] == 20                # the save's end: slot 20 its base
    assert sorted(e[1] for e in ents[-5:-1] if e[0] == 3) == [1, 9, 30, 77]
    assert any(e[0] == 1 and e[1] == 40 and e[3] == 20 for e in ents)  # the event itself
    assert route('/seq128-logs') is None and route('/seq128-lo') is None
    assert len(parts[0]) == 2560 and sum(map(len, parts[1:])) == x[6] and var('file_exports') == 1
    assert struct.unpack('>8I', read('/seq128/5'))[7] == 0          # a slot with no file
    assert route('/seq128/21/%d' % x[7]) is False and route('/seq128/129') is None and route('/seq12/1') is None
    assert route('/seq128/21/0')['perm'] == 2                          # read only
    # Import into slot 41 (40): the records first, the header last.
    head = bytearray(parts[0])
    def to_slot(slot):
        h = bytearray(head); size = struct.unpack_from('>I', h, 24)[0]
        struct.pack_into('>I', h, 12, slot); struct.pack_into('>I', h, size - 4, zlib.crc32(bytes(h[:size - 4])))
        return bytes(h)
    assert route('/seq128-in/41/1') is False                           # no import started
    assert struct.unpack('>8I', read('/seq128-in/41'))[7] == 0
    for i in range(1, x[7]):
        assert write('/seq128-in/41/%d' % i, parts[i]) == 'ok'
        assert read('/seq128-in/41/%d' % i) == parts[i]                 # read back
    assert ent(40)[1] == 0                                             # nothing until the header
    assert write('/seq128-in/41/0', to_slot(20)) == 'refused'          # the header names another slot
    assert write('/seq128-in/41/0', to_slot(40)) == 'ok' and ent(40)[1] == x[7] and var('file_imports') == 1
    assert read('/seq128-in/41/0') == to_slot(40)                     # read back after the commit
    assert route('/seq128-in/41/0')['perm'] == 2                       # and no more writes
    query(27, PROJECT_IMG); query(41, 40, 1)
    assert records() == saved and var('base_slot') == 40
    # A part that does not check: the header refuses, the catalog stays.
    read('/seq128-in/42')
    bad = bytearray(parts[1]); bad[100] ^= 1
    for i in range(1, x[7]):
        assert write('/seq128-in/42/%d' % i, bytes(bad) if i == 1 else parts[i]) == 'ok'
    assert write('/seq128-in/42/0', to_slot(41)) == 'refused' and ent(41)[1] == 0
    # A part missing, a body past the part's room, the wrong header id.
    read('/seq128-in/43')
    assert write('/seq128-in/43/0', to_slot(42)) == 'refused'
    assert write('/seq128-in/43/1', bytes(CHUNK + 1)) == 'writer'
    d = route('/seq128-in/43/1'); p.u.mem_write(HDR, bytes(13) + struct.pack('>I', 8) + bytes(4) + struct.pack('>II', d['id'] ^ 1, 5))
    p.call('core_data_check_header', ST, d['at'] + 108, HDR); assert not p.r8(ST)
    # Into the slot the working table names: its records go to the working copy first.
    base = [k for k in range(128) if p.r8(symbols['where'] + k) == 1]
    assert base and var('base_slot') == 40
    read('/seq128-in/41')
    for i in range(1, x[7]):
        write('/seq128-in/41/%d' % i, parts[i])
    assert write('/seq128-in/41/0', to_slot(40)) == 'ok' and var('base_slot') == 0xffffffff
    assert all(p.r8(symbols['where'] + k) >= 2 for k in base)
    boot(); assert records() == saved
    # The store held by the other side: a route is refused, the UI defers.
    p.w32(symbols['held'], 1)
    assert route('/seq128/21') is False
    query(40, 50, 1); query(41, 51, 1); query(27, PROJECT_IMG)
    assert var('pending_save') == 51 and var('pending_load') == 52 and var('pending_new') == 1
    p.w32(symbols['held'], 0); p.w32(symbols['pending_save'], 0); p.w32(symbols['pending_load'], 0)
    p.w32(symbols['pending_new'], 0)
    # The core keeps a module's objects in its zones: eMMC sector-aligned in
    # the mods' zone, RAM in high RAM.
    for kind, address, n in ((2, 0x03400000, 512), (2, 0x0f3ff000, 0x2000), (2, 0x03500100, 512),
                             (1, 0x40000000, 32), (3, 0x03500000, 512)):
        assert p.call('placed', kind, address, n) == 0, (kind, hex(address))
    assert p.call('placed', 2, 0x03500000, 512) == 1 and p.call('placed', 1, 0x45e40000, 32) == 1


def lanes_tests(p, symbols):
    """158 lanes in steps 1..64: the stock block keeps its share, the record the rest."""
    import random
    rnd = random.Random(8)
    k = 7
    M = PATTERNS + SIZE * k + LOCKS
    blk = PROJECT_IMG + 0x200 + 0x5c00 * k + 0x31ef
    keep, limit = symbols['lfo3_native_keep'], symbols['lfo3_lane_limit']
    lk = lambda t: M + LOCKS_SIZE * t
    ovf = lambda: p.r8(REC(k) + 19)
    due = lambda: p.r8(symbols['ovf_due'] + k)
    used = lambda: sum(1 for i in range(80) if p.r16(blk + 130 * i) != 0xffff)

    def lane(t, c, on=1):
        p.w8(lk(t) + 0x2400 + c, on)
        for r in range(64):
            p.w16(lk(t) + 144 * r + 2 * c, rnd.randrange(0x7f00) if on and r % 9 == c % 9 else 0xffff)

    def lanes():
        out = {}
        for t in range(13):
            for c in range(71):
                if p.r8(lk(t) + 0x2400 + c):
                    out[t, c] = tuple(p.r16(lk(t) + 144 * r + 2 * c) for r in range(64))
        return out

    assert p.r32(limit) == 158                       # raised by the module (state-st 1.1)
    fakes = {at: p.hooks.pop(at) for at in (0x400a8192, 0x400a82f4)}   # the stock codec here
    for t in range(13):
        p.u.mem_write(lk(t), b'\xff' * 0x2400 + bytes(71))
    # Slots sharing a parameter id are one lane in the block (the decode maps
    # the id back to the track's slot, 400a6d32): a pattern uses one of them.
    ids = lambda t: [p.r32((0x40234118 if t == 12 else 0x40234344) + 4 * c) & 255 for c in range(71)]
    cells = rnd.sample([(t, c) for t in range(13) for c in range(71) if ids(t).count(ids(t)[c]) == 1], 170)
    for t, c in cells[:120]:
        lane(t, c)
    before = lanes()
    # The stock compress keeps lfo3_native_keep lanes: 79, fewer with LFO3/ARP lanes.
    p.call(0x400a8192, blk, M, 0); assert used() == 79
    p.w32(keep, 77); p.call(0x400a8192, blk, M, 0); assert used() == 77
    p.w32(keep, 79); p.call(0x400a8192, blk, M, 0); assert used() == 79
    # The record keeps the 41 past the block, exactly, and puts them back.
    p.call('rec_empty', k); p.call('rec_ovf', k)
    assert ovf() == 41 and p.call('rec_valid', REC(k)) == 1 and p.r16(REC(k) + 2) == 20 + 41 * 130
    body = bytes(p.u.mem_read(REC(k) + 20, 41 * 130))
    kept = [(body[130 * i], body[130 * i + 1]) for i in range(41)]
    assert len(set(kept)) == 41 and all(x in before for x in kept)
    for t, c in kept:
        lane(t, c, 0)
    assert len(lanes()) == 79
    p.call('ovf_apply', k); assert lanes() == before
    bad = bytearray(p.u.mem_read(REC(k), p.r16(REC(k) + 2))); bad[20] = 13
    p.u.mem_write(FAKE + 0x20000, bytes(bad)); assert p.call('rec_valid', FAKE + 0x20000) == 0
    # Past 158 lanes the record stops, as the stock block at 79.
    for t, c in cells[120:]:
        lane(t, c)
    dropped = p.var('rec_dropped')
    p.call('rec_ovf', k); assert ovf() == 79 and p.var('rec_dropped') == dropped + 170 - 158
    for t, c in cells[120:]:
        lane(t, c, 0)
    p.call('rec_ovf', k); assert ovf() == 41
    # A lane update on a full block: kept by the record while 158 or fewer, the
    # stock's refusal past them; other results as they are.
    p.w8(symbols['ovf_due'] + k, 0)
    t, c = cells[120]; lane(t, c)
    assert p.call('seq128_update_call', blk, M, 0, c, t) == 1 and due() == 1
    assert p.call('seq128_update_done', 1, M, c, t) == 1
    assert p.call('seq128_update_done', 0, M, 71, t) == 0
    for t2, c2 in cells[121:]:
        lane(t2, c2)
    assert p.call('seq128_update_done', 0, M, c, t) == 0
    for t2, c2 in cells[121:]:
        lane(t2, c2, 0)
    # Marked patterns are packed again once edits pause.
    assert p.var('due_any') == 1
    for _ in range(50):
        p.call('proto_tick', 0)
    assert due() == 0 and ovf() == 42
    # Through the working copy and back.
    data = bytes(p.u.mem_read(REC(k), p.r16(REC(k) + 2)))
    c = 1 if p.r8(symbols['where'] + k) == 2 else 0
    p.call('work_put', k, 0)
    p.call('rec_empty', k)
    assert p.call('work_get', k, c) == 1 and bytes(p.u.mem_read(REC(k), len(data))) == data
    # Steps 65..128 past 158 lanes: refused.
    saved = p.var('st_steps_pattern'), bytes(p.u.mem_read(symbols['seq128_live_half'], 13)), p.r16(REC(2) + 4)
    p.w32(symbols['st_steps_pattern'], P); p.w16(REC(2) + 4, 0)
    for t in range(3):
        p.u.mem_write(P + LOCKS + LOCKS_SIZE * t + 0x2400, b'\1' * 71)
    p.u.mem_write(symbols['seq128_live_half'], b'\1' + bytes(12))
    assert p.call('seq128_update_check', 0, P + LOCKS) == 1                 # 71 lanes
    p.u.mem_write(symbols['seq128_live_half'], b'\1\1\1' + bytes(10))
    assert p.call('seq128_update_check', 0, P + LOCKS) == 3                 # 213 lanes
    p.w32(symbols['st_steps_pattern'], saved[0]); p.u.mem_write(symbols['seq128_live_half'], saved[1])
    p.w16(REC(2) + 4, saved[2])
    for t in range(3):
        p.u.mem_write(P + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
    p.hooks.update(fakes)


def copy_tests(p, symbols):
    """Step 7c: copy, paste, clear and undo of whole patterns carry steps 65..128."""
    import random
    rnd = random.Random(7)
    arg = lambda i: p.r32(p.u.reg_read(UC_M68K_REG_A7) + 4 + 4 * i)
    rec = lambda k: bytes(p.u.mem_read(REC(k), p.r16(REC(k) + 2)))
    calls, undo_result = [], [0]
    seen = {}
    def stock(name, value):
        def f():
            calls.append((name, [arg(i) for i in range(5)]))
            if name == 'copy':
                seen['bank'], seen['half'] = p.var('bank'), bytes(p.u.mem_read(symbols['seq128_live_half'], 13))
            p.ret(value() if callable(value) else value)
        return f
    p.hooks[0x4001e2a8] = stock('copy', 0)
    p.hooks[0x4001fa0e] = stock('paste', 0)
    p.hooks[0x4001f7c0] = stock('clear', 0)
    p.hooks[0x4001ad70] = stock('undo', lambda: undo_result[0])
    def put(k, data):
        p.u.mem_write(REC(k), data)
        assert p.call('rec_valid', REC(k)) == 1
        p.w32(symbols['rec_crc'] + 4 * k, p.call('rec_sum', k))
    SEL = FAKE + 0xc000
    def sel(*ks):
        p.u.mem_write(SEL + 0x10, b''.join(struct.pack('>i', k) for k in ks))
        p.w32(SEL, SEL + 0x10); p.w32(SEL + 4, SEL + 0x10 + 4 * len(ks))
        return SEL
    for k in (40, 41, 42, 43):                         # no lanes past the stock block in these
        for t in range(13):
            p.u.mem_write(PATTERNS + SIZE * k + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
    if p.var('st_steps_pattern'):
        p.call('pattern_leave')
    A, B, C = mkrec(rnd, [3, 0], {0: 128}), mkrec(rnd, [1], {0: 96}), mkrec(rnd, [0, 2, 1], {2: 80})
    put(40, A); put(41, B); put(42, C); p.call('rec_empty', 43)
    assert sites_ok(p, (0x4003180c, 0x400c5f5a, 0x400335dc, 0x400c5f2a, 0x4003368c, 0x400c5e8c, 0x4018292e,
                        0x40182a16, 0x400335a6, 0x40033650, 0x400c5e6c))
    # Copy 40, paste into 41 and 43: both take its steps 65..128, lengths and loop.
    p.call('seq128_copy_call', FAKE, 40)
    assert calls[-1] == ('copy', [FAKE, 40] + calls[-1][1][2:])
    p.call('seq128_paste_call', FAKE, sel(41, 43), 1)
    assert calls[-1][0] == 'paste' and calls[-1][1][:3] == [FAKE, SEL, 1]
    assert rec(41) == A and rec(43) == A and rec(42) == C
    # Undo of that paste: both back as they were.
    undo_result[0] = 1
    assert p.call('seq128_undo_call', FAKE, sel(41, 43), 2) == 1
    assert rec(41) == B and p.r16(REC(43) + 4) == 0 and p.call('rec_valid', REC(43)) == 1
    # A second undo with nothing kept changes nothing.
    assert p.call('seq128_undo_call', FAKE, sel(41, 43), 2) == 1 and rec(41) == B
    # Paste again, then an undo the stock refuses: the records stay pasted.
    p.call('seq128_paste_call', FAKE, sel(41), 1)
    undo_result[0] = 0
    assert p.call('seq128_undo_call', FAKE, sel(41), 2) == 0 and rec(41) == A
    # Clear of the sequence empties; its undo restores; another selection does not.
    p.call('seq128_clear_call', FAKE, sel(42), 1, 0, 1)
    assert calls[-1] == ('clear', [FAKE, SEL, 1, 0, 1]) and p.r16(REC(42) + 4) == 0
    undo_result[0] = 1
    assert p.call('seq128_undo_call', FAKE, sel(41), 1) == 1 and p.r16(REC(42) + 4) == 0
    p.call('seq128_clear_call', FAKE, sel(42), 1, 0, 1)
    put(42, C)
    p.call('seq128_clear_call', FAKE, sel(42), 1, 0, 1)
    assert p.call('seq128_undo_call', FAKE, sel(42), 2) == 1 and p.r16(REC(42) + 4) == 0   # a paste's undo
    put(42, C)
    p.call('seq128_clear_call', FAKE, sel(42), 1, 0, 1)
    assert p.call('seq128_undo_call', FAKE, sel(42), 1) == 1 and rec(42) == C
    # Clear of the kit only: the record stays, and the stock's undo is a kit's.
    p.call('seq128_clear_call', FAKE, sel(42), 1, 0, 1)
    put(42, C)
    p.call('seq128_clear_call', FAKE, sel(42), 0, 1, 1)
    assert rec(42) == C
    p.call('rec_empty', 42)
    assert p.call('seq128_undo_call', FAKE, sel(42), 1) == 1 and p.r16(REC(42) + 4) == 0
    # A record too big for the undo room opens with 64 steps after the undo.
    big = mkrec(rnd, [72] * 4)                         # two fit in the undo room, not three
    assert 2 * len(big) <= 0x2138c - 0xb000 < 3 * len(big) and len(big) <= 0xb000
    put(41, big); put(42, big); put(43, big)
    p.call('seq128_paste_call', FAKE, sel(41, 42, 43), 1)
    assert rec(41) == A and rec(42) == A and rec(43) == A
    assert p.call('seq128_undo_call', FAKE, sel(41, 42, 43), 2) == 1
    assert rec(41) == big and rec(42) == big and p.r16(REC(43) + 4) == 0
    # The playing pattern: a copy shows the stock steps 1..64 and leaves it
    # playing; a paste over it leaves it.
    put(40, A)
    p.call('pattern_enter', PATTERNS + 40 * SIZE)
    p.w32(symbols['bank'], 1)
    p.call('seq128_copy_call', FAKE, 40)
    assert seen['bank'] == 0 and seen['half'] == bytes(13)
    assert p.var('st_steps_pattern') == PATTERNS + 40 * SIZE and p.var('bank') == 1 and p.var('entered') == 0
    assert rec(40) == A
    p.w8(symbols['seq128_live_half'], 1)               # live recording holds a second half there
    p.call('seq128_copy_call', FAKE, 40)
    assert p.var('st_steps_pattern') == 0
    p.call('pattern_enter', PATTERNS + 40 * SIZE)
    p.call('seq128_paste_call', FAKE, sel(42, 40), 1)
    assert p.var('st_steps_pattern') == 0
    for at in (0x4001e2a8, 0x4001fa0e, 0x4001f7c0, 0x4001ad70):
        del p.hooks[at]


def pattern_mode_tests(p, symbols, f):
    """Step 7e: pattern mode past 64: the menu sets every track, the tracks
    wrap at it, the master counter and a pattern change wait for it."""
    import random
    rnd = random.Random(7)
    K = 60
    L = PATTERNS + K * SIZE
    var8 = lambda name, i: p.r8(symbols[name] + i)
    want = lambda t: p.r8(REC(K) + 6 + t)
    has = lambda t: (p.r16(REC(K) + 4) >> t) & 1
    def mode(per_track, length):
        p.w8(L + 0x21379, per_track)
        p.w16(L + 0x21374, length)
    def master(pat):
        out, _ = p.run(0x4008d564, {0x4008d570}, {UC_M68K_REG_A2: pat, UC_M68K_REG_D5: 7, UC_M68K_REG_D0: 0x12345678})
        assert out['at'] == 0x4008d570 and out[UC_M68K_REG_D5] == 1
        return out[UC_M68K_REG_D0] & 0xffff
    def cycle(pat):
        out, _ = p.run(0x4008d2c6, {0x4008d2d0}, {UC_M68K_REG_A2: pat})
        assert out['at'] == 0x4008d2d0
        return out[UC_M68K_REG_D2] & 0xffff
    for t in range(13):
        fill_half(p, L, t, rnd)
        p.u.mem_write(L + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
        p.w16(L + TRACK * t + 0x3c9, 48)
        p.w8(L + TRACK * t + 0x458, 0)
    A = {t: half(p, L, t) for t in range(13)}
    mode(0, 48)
    p.w32(NOW, L); f.pattern = L; f.track = 3
    p.call('follow')
    assert p.var('st_steps_pattern') == L and not p.var('seq_in')
    # From another length the stock gets 64 first; nothing past 64 yet.
    assert p.call('seq128_len_set', 0, 72) == 64 and not any(has(t) or want(t) for t in range(13))
    mode(0, 64)                                       # as the stock sets it
    assert master(L) == 64 and cycle(L) == 64          # the sites are not in: stock
    # Past 64: every track, its steps 65..128 starting as steps 1..64.
    assert p.call('seq128_len_set', 0, 96) == 64 and p.var('seq_in')
    assert all(want(t) == 96 and has(t) and var8('st_steps_len', t) == 96 for t in range(13))
    assert all(half(p, SHADOW, t) == A[t] for t in (0, 3, 12))
    assert p.r8(symbols['seq128_plen']) == 96
    # The master counter and a pattern change wait for 96; another pattern keeps its own.
    p.w16(Q + 0x21374, 48)
    assert (master(L), cycle(L), master(Q), cycle(Q)) == (96, 96, 48, 48)
    # Each track wraps at 96, its steps 65..96 from the second half.
    assert advance(p, L, 0, 64, 64) == (64, False) and advance(p, L, 12, 95, 95) == (95, False)
    assert advance(p, L, 0, 96, 96) == (0, True) and advance(p, L, 5, 96, 96) == (0, True)
    assert p.call('seq128_len_page', 96, 1) == 112
    assert p.call('seq128_len_set', 0, 112) == 64 and all(var8('st_steps_len', t) == 112 for t in range(13))
    assert master(L) == 112 and p.call('seq128_loop_keys') == 7
    # Per-track mode: each track keeps the pattern's length, then its own.
    mode(1, 1); p.call('follow')
    assert p.r8(symbols['seq128_plen']) == 0 and all(var8('st_steps_len', t) == 112 for t in range(13))
    assert (master(L), cycle(L)) == (1, 1)
    assert p.call('seq128_len_set', 0, 128) == 64 and var8('st_steps_len', 3) == 128 and want(3) == 128
    assert var8('st_steps_len', 4) == 112
    # Back to pattern mode: the lengths differ, so the pattern plays 64; they are kept.
    mode(0, 64); p.call('follow')
    assert p.r8(symbols['seq128_plen']) == 0 and not p.var('seq_in')
    assert all(var8('st_steps_len', t) == 0 for t in range(13)) and want(3) == 128 and want(4) == 112
    assert master(L) == 64 and p.call('seq128_loop_keys') == 3
    # The menu sets them all again; down to 64 clears them all.
    assert p.call('seq128_len_set', 0, 80) == 64 and all(var8('st_steps_len', t) == 80 for t in range(13))
    assert p.call('seq128_len_set', 0, 64) == 64 and not p.var('seq_in')
    assert all(want(t) == 0 and var8('st_steps_len', t) == 0 for t in range(13)) and p.r8(symbols['seq128_plen']) == 0
    # A pattern length other than 64 plays the stock's, wants or not.
    p.call('seq128_len_set', 0, 128)
    mode(0, 32); p.call('follow')
    assert not p.var('seq_in') and p.r8(symbols['seq128_plen']) == 0 and want(0) == 128
    mode(0, 64); p.call('follow')
    assert p.var('seq_in') and p.r8(symbols['seq128_plen']) == 128
    p.call('seq128_len_set', 0, 64)
    p.call('pattern_leave')


def lfo_lane_tests(p, symbols):
    """Step 7d: the LFO3/ARP lanes of steps 65..128 in S's own store (state-st)."""
    import random
    rnd = random.Random(11)
    K = 44
    L = PATTERNS + K * SIZE
    LM, SM = L + 0x3bc5, SHADOW + 0x3bc5
    BUF = FAKE + 0xd000
    rec = lambda k: bytes(p.u.mem_read(REC(k), p.r16(REC(k) + 2)))
    moved = lambda t: p.r8(symbols['seq128_lanes_moved'] + t)
    def get(m, t):
        mask = p.call('lfo3_owned_lanes_get', m, t, BUF)
        return mask, {c: bytes(p.u.mem_read(BUF + 128 * c, 128)) for c in range(16) if mask >> c & 1}
    def put(m, t, lanes):
        data = bytearray(b'\xff' * 2048)
        for c, v in lanes.items():
            data[128 * c:128 * c + 128] = v
        p.u.mem_write(BUF, bytes(data))
        return p.call('lfo3_owned_lanes_put', m, t, BUF, sum(1 << c for c in lanes))
    lane = lambda: bytes(rnd.randrange(256) for _ in range(128))
    def with_lanes(base, lanes):                      # a record with LFO3/ARP lanes of steps 65..128
        body = b''.join(bytes([t, c]) + v for t, c, v in lanes)
        n = struct.unpack('>H', base[2:4])[0] + len(body)
        return base[:1] + bytes([len(lanes)]) + struct.pack('>H', n) + base[4:] + body
    def setrec(k, data):
        p.u.mem_write(REC(k), data)
        ok = p.call('rec_valid', REC(k))
        if ok:
            p.w32(symbols['rec_crc'] + 4 * k, p.call('rec_sum', k))
        return ok
    for t in range(13):
        p.u.mem_write(L + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
    if p.var('st_steps_pattern'):
        p.call('pattern_leave')
    B0, B0b, B1 = lane(), lane(), lane()
    base = mkrec(rnd, [2, 1], {0: 128, 1: 96})
    # Records: lanes of tracks with steps 65..128 only, parameters below 16, the size exact.
    assert setrec(K, with_lanes(base, [(0, 3, B0), (2, 0, B1)])) == 0
    assert setrec(K, with_lanes(base, [(13, 0, B1)])) == 0
    assert setrec(K, with_lanes(base, [(0, 16, B1)])) == 0
    short = bytearray(with_lanes(base, [(0, 3, B0)]))
    short[2:4] = struct.pack('>H', len(short) - 1)
    assert setrec(K, bytes(short)) == 0
    assert setrec(K, with_lanes(base, [(0, 3, B0), (0, 5, B0b), (1, 2, B1)])) == 1
    R = rec(K)
    # Entering the pattern: S's store takes them; the live store keeps steps 1..64's.
    put(SM, 7, {1: lane()})                            # another pattern's, left in S's store
    A0 = lane()
    put(LM, 0, {9: A0})
    p.call('pattern_enter', L)
    assert p.var('s_store') == 1
    assert get(SM, 0) == (0b101000, {3: B0, 5: B0b}) and get(SM, 1) == (0b100, {2: B1}) and get(SM, 7)[0] == 0
    assert get(LM, 0) == (1 << 9, {9: A0}) and all(moved(t) == 0 for t in range(13))
    # A swap moves track 0's lanes with its half; the other tracks stay.
    p.call('swap', 0)
    assert p.r8(symbols['seq128_live_half']) == 1 and moved(0) == 1
    assert get(LM, 0) == (0b101000, {3: B0, 5: B0b}) and get(SM, 0) == (1 << 9, {9: A0})
    assert get(SM, 1) == (0b100, {2: B1})
    # The census of each half while the live store mixes them.
    assert p.call('seq128_census', LM, 0, 999) == 1               # B: 3 lanes, the live store 2 of them
    assert p.call('seq128_census', LM, 1, 999) == 0               # A: 1 lane, below the live store's 2
    assert p.call('seq128_census', LM + SIZE, 0, 999) == 999      # another matrix: as it is
    # The record takes the second half's lanes from where they are.
    B0c = lane()
    put(LM, 0, {3: B0c, 5: B0b})
    p.call('rec_put', K)
    assert rec(K)[1] == 3 and rec(K)[-3 * 130:] == bytes([0, 3]) + B0c + bytes([0, 5]) + B0b + bytes([1, 2]) + B1
    assert p.call('rec_valid', REC(K)) == 1
    # Steps 65..128 past 158 lanes, native and LFO3/ARP together: refused.
    for t, img in ((0, L), (1, SHADOW)):
        p.u.mem_write(img + LOCKS + LOCKS_SIZE * t + 0x2400, b'\x01' * 71)
    assert p.call("seq128_update_check", 0, LM) == 1                       # 142 + 2 + 1
    assert put(SM, 1, {c: B1 for c in range(15)}) == 1
    assert p.call("seq128_update_check", 0, LM) == 3                       # 142 + 2 + 15
    assert put(SM, 1, {2: B1}) == 1
    for t, img in ((0, L), (1, SHADOW)):
        p.u.mem_write(img + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
    # Back: the lanes too. A move state-st refuses is tried again at the next swap.
    p.call('swap', 0)
    assert moved(0) == 0 and get(LM, 0) == (1 << 9, {9: A0}) and get(SM, 0)[1] == {3: B0c, 5: B0b}
    refused = p.var('seq128_lanes_refused')
    p.w32(symbols['fake_lanes_refuse'], 1)
    p.call('swap', 0)
    assert moved(0) == 0 and p.var('seq128_lanes_refused') == refused + 1 and get(LM, 0)[1] == {9: A0}
    p.w32(symbols['fake_lanes_refuse'], 0)
    p.call('swap', 0)                                  # the half back: nothing to move
    assert moved(0) == 0 and get(LM, 0)[1] == {9: A0}
    p.call('swap', 0)
    assert moved(0) == 1 and get(LM, 0)[1] == {3: B0c, 5: B0b}
    # Leaving with the half swapped: the lanes go back, the record keeps them.
    p.w8(symbols['st_steps_len'], 128)               # (track 0 plays 128 steps: leaving turns it off)
    p.call('pattern_leave')
    assert get(LM, 0)[1] == {9: A0} and p.var('st_steps_pattern') == 0
    R2 = rec(K)
    assert R2[1] == 3 and R2[-3 * 130:] == bytes([0, 3]) + B0c + bytes([0, 5]) + B0b + bytes([1, 2]) + B1
    put(SM, 0, {}); put(SM, 1, {})
    p.call('pattern_enter', L)
    assert get(SM, 0)[1] == {3: B0c, 5: B0b} and get(SM, 1)[1] == {2: B1}
    p.call('pattern_leave')
    assert rec(K) == R2 and R != R2


def sites_ok(p, ats):
    """The calls go to our wrappers once the UI sites are in."""
    return all(p.r16(at) == 0x4eb9 and p.r32(at + 2) != {0x4003180c: 0x4001e2a8, 0x400c5f5a: 0x4001e2a8,
               0x400335dc: 0x4001fa0e, 0x400c5f2a: 0x4001fa0e, 0x400335a6: 0x4001ad70, 0x40033650: 0x4001ad70,
               0x400c5e6c: 0x4001ad70}.get(at, 0x4001f7c0) for at in ats)


def per_track_master_tests(p, symbols, f):
    """Finite M.LEN never caps track length or disables the saved second half."""
    import random
    k = 61
    image = PATTERNS + k * SIZE
    p.u.mem_write(image, bytes(SIZE))
    p.w8(image + 0x21379, 1)
    p.w16(image + 0x21374, 128)
    rnd = random.Random(129)
    for t in range(13):
        fill_half(p, image, t, rnd)
        p.u.mem_write(image + LOCKS + LOCKS_SIZE * t + 0x2400, bytes(71))
        p.w16(image + TRACK * t + 0x3c9, 64)
        p.w8(image + TRACK * t + 0x458, 0)
    f.pattern = image; f.page = 0
    p.w32(NOW, image)
    p.call('follow')
    for t in (0, 12):
        f.track = t
        for master in (64, 96, 127, 128, 129, 255, 256, 257, 1024, 2, 16, 1, 0xffff):
            p.w16(image + 0x21374, master)
            p.call('follow')
            for length in (65, 80, 96, 128):
                assert p.call('seq128_len_set', 0, length) == 64, (t, master, length)
                assert p.r8(symbols['st_steps_len'] + t) == length, (t, master, length)
                assert p.r8(REC(k) + 6 + t) == length
                assert p.call(0x400d30f0, 0) == length
                assert p.call('seq128_len_page', 64, 1) == 80
                assert p.call('seq128_loop_keys') == 7
                assert advance(p, image, t, 64, 64) == (64, False)
                assert advance(p, image, t, length, length) == (0, True)
                assert trig(p, 0x4008cf78, 0x4008cf86, t, image, 64) == (SHADOW, 0)
                # Master/cycle hooks retain the exact native value, finite or INF.
                for site, stop, reg in ((0x4008d564, 0x4008d570, UC_M68K_REG_D0),
                                        (0x4008d2c6, 0x4008d2d0, UC_M68K_REG_D2)):
                    out, _ = p.run(site, {stop}, {UC_M68K_REG_A2: image, reg: 0x12345678})
                    assert out[reg] & 0xffff == master
                assert p.r16(image + 0x21374) == master
            # Changing M.LEN while pages 5..8 are open preserves the edits and length.
            assert p.call('seq128_page_jump', FAKE + 0x100, 4) == 1
            second = half(p, image, t)
            p.w16(image + 0x21374, 129 if master != 129 else 64)
            p.call('follow')
            assert p.call(0x400d30f0, 0) == 128 and half(p, image, t) == second
            assert p.call('seq128_page_jump', FAKE + 0x100, 0) == 1
        assert p.call('seq128_len_set', 0, 64) == 64
    assert not p.var('seq_in')
    p.call('pattern_leave')
    print('PASS: per-track audio/FX lengths 65..128 independent of M.LEN, including 128 -> 129; native master/cycle retained')


def main():
    import random
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'))
    ap.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    a = ap.parse_args()
    if not a.stock or not a.sgdk:
        print('SKIP: needs --stock and --sgdk (or $SYNTAKT_STOCK, $SGDK_BIN)')
        return 0
    main_image = syx.Syx(pathlib.Path(a.stock).read_bytes()).section(3)
    with tempfile.TemporaryDirectory() as d:
        image, symbols = build(a.sgdk, pathlib.Path(d))
    p = Proto(main_image, image, symbols)
    p.w32(NOW, P)
    stock = behaviour(p)
    f = Fake(p)
    var8 = lambda name, i: p.r8(symbols[name] + i)
    route = lambda t, h: p.r32(symbols['seq128_route'] + 8 * t + 4 * h)
    words = lambda at: tuple(p.r16(at + 2 * k) for k in range(len(SITES[at])))

    seq_sites = [at for at in SITES][:10]
    ui_sites = [at for at in SITES][10:]
    patched = lambda at: p.r16(at) == (0x4eb9 if SITES[at][0] == 0x4eb9 else 0x4ef9)
    want = lambda k, t: p.r8(REC(k) + 6 + t)
    has = lambda k, t: (p.r16(REC(k) + 4) >> t) & 1
    assert all(want(k, t) == 0 and not has(k, t) for k in range(128) for t in range(13))

    # The UI's sites go in at the first tick, over stock bytes only: one not
    # stock leaves all of them out.
    p.code(0x400d317a, 0x4e71)
    p.call('follow')
    assert not p.var('ui_in') and all(words(at) == w for at, w in SITES.items() if at != 0x400d317a)
    p.code(0x400d317a, 0x4fef)
    p.call('follow')
    assert not p.var('ui_in')                         # tried once
    p.w32(symbols['tried'], 0)
    pattern(p)
    p.call('follow')
    assert p.var('ui_in') and all(patched(at) for at in ui_sites) and all(words(at) == SITES[at] for at in seq_sites)
    assert p.var('st_steps_pattern') == P and not p.var('seq_in')
    assert behaviour(p) == stock

    rnd = random.Random(128)
    pattern(p)
    for t in range(3):
        fill_half(p, P, t, rnd)
    A = {t: half(p, P, t) for t in (0, 1, 2)}

    # The scale menu: pattern mode starts from stock length 64; per-track
    # lengths do not depend on M.LEN. The sequencer sites must still be free.
    f.track = 0
    pattern(p, per_track=0); p.call('follow')          # pattern mode: from the stock's 64 only
    assert p.call('seq128_len_set', 0, 80) == 64 and not has(2, 0) and not p.var('seq_in')
    pattern(p, master=256); p.call('follow')
    p.code(0x4008cf78, 0x4e71)                         # a step site not stock: the service refuses
    assert p.call('seq128_len_set', 0, 80) == 80 and var8('st_steps_len', 0) == 0 and want(2, 0) == 0
    assert not p.var('seq_in') and all(patched(at) for at in ui_sites) and words(0x4008d178) == SITES[0x4008d178]
    assert not p.var('playhead_seq_installed')
    p.code(0x4008cf78, 0x2f05)
    p.w32(symbols['playhead_seq_state'], 0)           # the service checks once per boot: as after one
    pattern(p); p.call('follow')

    # Past 64: a slot, its steps 65..128 start as steps 1..64; the stock gets 64.
    assert p.call('seq128_len_set', 0, 80) == 64 and var8('st_steps_len', 0) == 80 and want(2, 0) == 80
    assert has(2, 0) and half(p, SHADOW, 0) == A[0] and p.var('seq_in')
    assert all(patched(at) for at in SITES)
    assert (route(0, 0), route(0, 1)) == (P, SHADOW)
    assert p.call('seq128_len_set', 0, 200) == 64 and var8('st_steps_len', 0) == 128
    assert p.call('seq128_len_set', 0, 100) == 64 and var8('st_steps_len', 0) == 100
    assert p.call('seq128_len_get', 0) == 100 and p.call(0x400d30f0, 0) == 100   # through the site
    f.track = 1
    assert p.call('seq128_len_set', 0, 128) == 64 and var8('st_steps_len', 1) == 128 and has(2, 1)
    f.track = 2
    assert p.call('seq128_len_set', 0, 48) == 48 and p.call('seq128_len_get', 0) == 0 and not has(2, 2)
    for t in (0, 1):                                  # steps 65..128, distinct from 1..64
        fill_half(p, SHADOW, t, rnd)
    B = {t: half(p, SHADOW, t) for t in (0, 1)}
    # Its PAGE: 16..128 and round; its LENGTH text: length/128 in the 5 x 9 font,
    # on the large font's bottom line, centred at x 18 or from 0.
    assert [p.call('seq128_len_page', v, 1) for v in (64, 65, 112, 128, 5)] == [80, 80, 128, 16, 16]
    assert [p.call('seq128_len_page', v, 0xffffffff) for v in (64, 65, 16, 1)] == [48, 64, 128, 128]
    out, _ = p.run(0x400d351a, {0x400d3564, 0x400d3520, 0x400d353a},
                   {UC_M68K_REG_D0: 64, UC_M68K_REG_D2: 1, UC_M68K_REG_A2: FAKE + 0x900})
    assert out['at'] == 0x400d3564 and p.u.reg_read(UC_M68K_REG_D0) == 80 and out[UC_M68K_REG_A7] == out['sp0']
    texts = []
    def text():
        a = [p.r32(p.u.reg_read(UC_M68K_REG_A7) + 4 + 4 * i) for i in range(7)]
        a[5] = bytes(p.u.mem_read(a[5], 8)).split(b'\0')[0].decode()
        texts.append(a[:6] + ([a[6]] if '%' in a[5] else []))
        p.ret(0)
    p.hooks[0x47c01000] = text
    sp0 = STACK - 0x100
    for n, x in ((100, 0), (128, 0), (80, 1)):
        texts.clear()
        p.w32(sp0 - 8, n); p.w32(sp0 - 4, 0x5555)
        out, _ = p.run(0x400d3d66, {0x400d3d86}, {UC_M68K_REG_A2: 0x47c01000, UC_M68K_REG_D2: 0xb17,
                                                  UC_M68K_REG_A7: sp0 - 8})
        assert texts == [[0xb17, 0x443db1b8, x, 0x18, 0, '%d/128', n]], texts
        assert out[UC_M68K_REG_A7] == sp0 and out[UC_M68K_REG_D2] == 0xb17
    f.pattern = Q                                     # not the playing pattern: the stock's
    assert p.call('seq128_len_page', 64, 1) == 0 and p.call('seq128_len_shown', 64) == 0
    out, _ = p.run(0x400d3d66, {0x400d3d6c}, {UC_M68K_REG_A7: sp0 - 8})
    assert p.r32(out[UC_M68K_REG_A7]) == 0x40250cb8
    f.track = 0
    assert p.call('seq128_len_set', 0, 90) == 90 and var8('st_steps_len', 0) == 100
    f.pattern = P

    # The sequencer: track 1 (100 steps) and 2 (128), each step from its half's image.
    pattern(p)
    assert advance(p, P, 0, 64, 64) == (64, False)
    assert advance(p, P, 0, 99, 99) == (99, False)
    assert advance(p, P, 0, 100, 100) == (0, True)               # the A:B count once per 100
    assert advance(p, P, 1, 127, 127) == (127, False) and advance(p, P, 1, 128, 128) == (0, True)
    assert advance(p, P, 2, 64, 64) == (0, True)                  # a stock track
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 70) == (SHADOW, 6)
    assert trig(p, 0x4008cf8c, 0x4008cf9a, 1, P, 127) == (SHADOW, 63)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 10) == (P, 10)
    assert trig(p, 0x4008cf78, 0x4008cf86, 2, P, 70) == (P, 70)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 200) == (P, 200)
    p.w32(NOW, P)
    assert mid(p, 0, 70) == (SHADOW, 6) and mid(p, 1, 0xffffffc8) == (P, 0xffffffc8)
    assert ui_copy(p, 0, 70, 71) == (6, 7) and ui_copy(p, 1, 63, 64) == (63, 0)
    assert shown(p, 0, 70) == 6 and shown(p, 0, 10) == 10 and shown(p, 2, 70) == 70   # playing: followed
    # Playhead's order over the whole length (the shared step service): track 0
    # (100 steps) backwards plays count j as step 99 - j, then its half.
    p.w32(0x43bd843c, KIT)
    assert p.call('playhead_seq_set', 2, 0, 1) == 0
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 0) == (SHADOW, 35)        # step 99
    assert trig(p, 0x4008cf8c, 0x4008cf9a, 0, P, 40) == (P, 59)            # step 59
    assert trig(p, 0x4008cf78, 0x4008cf86, 2, P, 10) == (P, 10)            # FORWARD, 64 steps
    assert mid(p, 0, 10) == (SHADOW, 25)                                    # step 89
    assert ui_copy(p, 0, 0, 1) == (35, 34) and shown(p, 0, 0) == 35         # steps 99 and 98
    assert p.call('half_playing', 0) == 1 and p.call('half_playing', 1) == 0
    assert p.call('playhead_seq_set', 2, 0, 0) == 0
    p.w32(0x43bd843c, 0)
    assert all(patched(at) for at in SITES)
    # The FX track (13th, t = 12) like the others: length, advance, its half B, then back.
    f.track = 12
    p.w16(P + TRACK * 12 + 0x3c9, 64)
    assert p.call('seq128_len_set', 0, 128) == 64 and var8('st_steps_len', 12) == 128 and has(2, 12)
    assert advance(p, P, 12, 127, 127) == (127, False) and advance(p, P, 12, 128, 128) == (0, True)
    assert trig(p, 0x4008cf78, 0x4008cf86, 12, P, 70) == (SHADOW, 6)
    assert trig(p, 0x4008cf78, 0x4008cf86, 12, P, 10) == (P, 10)
    assert ui_copy(p, 12, 70, 71) == (6, 7)                       # the UI never gets a step past 63
    p.w32(0x43bd843c, KIT)                                        # and in Playhead's order
    assert p.call('playhead_seq_set', 2, 12, 1) == 0
    assert trig(p, 0x4008cf78, 0x4008cf86, 12, P, 0) == (SHADOW, 63)       # step 127
    assert ui_copy(p, 12, 0, 1) == (63, 62)                                 # steps 127 and 126
    assert p.call('playhead_seq_set', 2, 12, 0) == 0
    p.w32(0x43bd843c, 0)
    assert p.call('seq128_len_set', 0, 64) == 64 and var8('st_steps_len', 12) == 0
    assert trig(p, 0x4008cf78, 0x4008cf86, 12, P, 70) == (P, 70)
    f.track = 0
    loop_tests(p, symbols, var8, f)
    GRID = FAKE + 0xa00                                           # grid recording: the other half is hidden
    p.w8(GRID + 353, 1); p.w8(GRID + 360, 1)
    p.w32(symbols['seq128_grid'], GRID)
    assert shown(p, 0, 70) == 127 and shown(p, 0, 10) == 10 and shown(p, 2, 70) == 70
    p.w8(GRID + 360, 0)
    assert shown(p, 0, 70) == 6
    p.w8(GRID + 360, 1)
    p.w32(symbols['seq128_grid'], 0)                              # before the UI shows the object:
    GRID_LAST = 0x443dabfc                                        # 400c2f12's last reading
    p.w8(GRID_LAST, 0)
    assert shown(p, 0, 70) == 6
    p.w8(GRID_LAST, 1)
    assert shown(p, 0, 70) == 127 and shown(p, 0, 10) == 10
    p.w32(symbols['seq128_grid'], GRID)

    # The stock image before any swap: what the mirror writes for track 0.
    MIRROR_DST = FAKE + 0x10000
    mask = (0xffffffff, 0xffffffff)
    p.call(0x400a7e1a, MIRROR_DST, P, 0, *mask)
    mirrored = bytes(p.u.mem_read(MIRROR_DST, 0x3d8))

    # PAGE from page 4 of track 0 (7 pages): pages 5..8, every 128 track swapped.
    f.page = 3
    assert p.call('seq128_page_next', FAKE + 0x100) == 1
    assert f.pages_set[-1] == 0 and p.var('bank') == 1
    assert (var8('seq128_live_half', 0), var8('seq128_live_half', 1), var8('seq128_live_half', 2)) == (1, 1, 0)
    assert half(p, P, 0) == B[0] and half(p, SHADOW, 0) == A[0] and half(p, P, 1) == B[1]
    assert half(p, P, 2) == A[2]
    assert (route(0, 0), route(0, 1)) == (SHADOW, P)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 70) == (P, 6)
    assert trig(p, 0x4008cf78, 0x4008cf86, 0, P, 10) == (SHADOW, 10)
    assert mid(p, 0, 70) == (P, 6)
    assert shown(p, 0, 70) == 6 and shown(p, 0, 10) == 127

    # The mirror of a swapped track writes steps 1..64.
    p.u.mem_write(MIRROR_DST, bytes(0x3d8))
    p.call(0x400a7e1a, MIRROR_DST, P, 0, *mask)
    assert bytes(p.u.mem_read(MIRROR_DST, 0x3d8)) == mirrored

    # A lane of a swapped track is not written; another lane, or a compress, an
    # encode, runs with every track back on steps 1..64, then swapped again.
    f.calls.clear()
    assert p.call('seq128_update_call', 0, P + LOCKS, 0, 5, 0) == 1 and f.calls == []
    assert p.call('seq128_update_call', 0, P + LOCKS, 0, 5, 2) == 1
    assert p.call('seq128_compress_call', 0, P + LOCKS, 0) == 1
    assert p.call('seq128_encode_call', 0, P, 0) == 1
    assert p.call('seq128_encode_call', 0, Q, 0) == 1           # another pattern: as is
    # A save (the whole project into its image) too: it encodes every pattern.
    assert p.call('seq128_project_call', 0x40653514, 0x40a39b18, 0, 0xffffffff, 0) == 1
    for name, live, first in f.calls[:3] + f.calls[4:5]:
        assert live == bytes(13) and first == A[0][:0x40], name
    assert f.calls[3][1] == bytes([1, 1] + [0] * 11) and f.calls[4][0] == 'project'
    assert half(p, P, 0) == B[0] and p.var('bank') == 1 and var8('seq128_live_half', 1) == 1

    # LEDs: on pages 5..8 the PAGE key is lit; while the other half plays it blinks
    # and no page LED shows the playing page.
    f.leds.clear()
    p.w8(LAST + 0, 70)
    assert p.call('seq128_led_model', FAKE + 0x100, 0x777, 0, 0) == 0
    p.w8(LAST + 0, 10)
    assert p.call('seq128_led_model', FAKE + 0x100, 0x777, 0, 1) == 0xffffffff
    assert p.call('seq128_led_model', FAKE + 0x100, 0x777, 0, 2) == 0xffffffff
    assert p.call('seq128_led_model', FAKE + 0x100, 0x777, 0xffffffff, 2) == 0xffffffff
    assert f.leds == [(0x777, 24, 1, 38), (0x777, 24, 1, 38), (0x777, 24, 0, 38), (0x777, 24, 1, 38)]
    # The loop that runs playing (40036f92): grid recording as the view's loop;
    # otherwise the playing page, PAGE white while steps 65..128 play.
    assert p.call('seq128_led_track', 1, 0x777, 2, 0) == 2      # not the active track: untouched
    assert len(f.leds) == 4
    assert p.call('seq128_led_track', 0, 0x777, 2, 0) == 0xffffffff     # grid, view 5..8, 1..4 play: hidden, PAGE blinks red
    assert f.leds[-1] == (0x777, 24, 1, 38)
    p.w8(GRID + 360, 0)                                                  # no grid recording
    p.w8(LAST + 0, 70)
    assert p.call('seq128_led_track', 0, 0x777, 2, 0) == 2              # pages 5..8: followed, PAGE white
    p.w8(LAST + 0, 10)
    assert p.call('seq128_led_track', 0, 0x777, 2, 0) == 2              # pages 1..4: PAGE off
    assert p.call('seq128_led_track', 0, 0x777, 0xffffffff, 0) == 0xffffffff
    assert f.leds[5:] == [(0x777, 24, 1, 20), (0x777, 24, 0, 20), (0x777, 24, 0, 20)]
    p.w8(GRID + 360, 1)
    obj = FAKE + 0x800
    p.w32(obj + 128, FAKE + 0x100)
    p.w32(obj + 120, GRID)
    p.w32(symbols['seq128_grid'], 0)
    out, _ = p.run(0x4003f324, {0x4003f32a}, {UC_M68K_REG_A2: obj, UC_M68K_REG_D2: 0x777,
                                              UC_M68K_REG_D4: 1, UC_M68K_REG_D6: 0x10})
    assert out[UC_M68K_REG_D4] == 0xffffffff and out[UC_M68K_REG_D6] == 0 and out[UC_M68K_REG_D7] == 0
    assert out[UC_M68K_REG_D1] == 3 and out[UC_M68K_REG_A2] == obj and p.var('seq128_grid') == GRID
    out, _ = p.run(0x40036f92, {0x40036f9a}, {UC_M68K_REG_D6: 0, UC_M68K_REG_D3: 0x777,
                                              UC_M68K_REG_D7: 2, UC_M68K_REG_D4: 3})
    assert out[UC_M68K_REG_D7] == 0xffffffff and out[UC_M68K_REG_D6] == 0 and out[UC_M68K_REG_A4] == 0x40008366
    assert out[UC_M68K_REG_A7] == out['sp0'] and f.leds[-1] == (0x777, 24, 0, 38)
    p.w8(GRID + 360, 0)
    p.w8(LAST + 0, 70)
    out, _ = p.run(0x40036f92, {0x40036f9a}, {UC_M68K_REG_D6: 0, UC_M68K_REG_D3: 0x777,
                                              UC_M68K_REG_D7: 2, UC_M68K_REG_D4: 3})
    assert out[UC_M68K_REG_D7] == 2 and f.leds[-1] == (0x777, 24, 1, 20)
    p.w8(GRID + 360, 1)
    p.w8(LAST + 0, 10)

    # PAGE+TRIG through the site: trig 2 is page 3 (bank 0); trig 9 is the stock's.
    out, _ = p.run(0x400400aa, {0x400400b0, 0x400400ba, 0x400400cc},
                   {UC_M68K_REG_A2: obj, UC_M68K_REG_D1: 4, UC_M68K_REG_D2: 2})
    assert out['at'] == 0x400400ba and out[UC_M68K_REG_A7] == out['sp0'] - 8
    assert p.var('bank') == 0 and f.page == 2 and half(p, P, 0) == A[0] and half(p, SHADOW, 0) == B[0]
    assert half(p, P, 1) == A[1] and half(p, SHADOW, 1) == B[1]          # back exactly
    out, _ = p.run(0x400400aa, {0x400400b0, 0x400400ba, 0x400400cc},
                   {UC_M68K_REG_A2: obj, UC_M68K_REG_D1: 4, UC_M68K_REG_D2: 9})
    assert out['at'] == 0x400400cc
    assert p.call('seq128_page_jump', FAKE + 0x100, 7) == 0          # 100 steps: 7 pages, 0..6
    assert p.call('seq128_page_jump', FAKE + 0x100, 6) == 1 and p.var('bank') == 1 and f.page == 2

    # 0.23: while a task is inside a guard (a save's worker), with every track at
    # steps 1..64, the UI changes no half: the PAGE key, the tick and the menu wait.
    # Each change of the halves holds state-st's writer mutex.
    assert p.var('fake_writer') == 0 and p.var('fake_writer_max') >= 1
    p.call('seq128_enter')
    assert p.var('bank') == 0 and half(p, P, 0) == A[0] and p.var('fake_writer') == 0
    assert p.call('seq128_page_jump', FAKE + 0x100, 5) == 1 and p.var('bank') == 0 and half(p, P, 0) == A[0]
    p.call('proto_tick', 0); p.call('follow')
    assert p.var('bank') == 0 and half(p, P, 0) == A[0]
    p.call('seq128_leave')
    assert p.var('bank') == 1 and half(p, P, 0) == B[0] and p.var('fake_writer') == 0
    p.call('seq128_page_jump', FAKE + 0x100, 6)

    # PAGE through the site: page 7 of 7 goes to page 1; a stock track goes on as stock.
    p.w32(symbols['seq128_grid'], 0)
    out, _ = p.run(0x400404ae, {0x400404b8, 0x400404c6}, {UC_M68K_REG_A2: obj})
    assert p.var('seq128_grid') == GRID
    assert out['at'] == 0x400404c6 and out[UC_M68K_REG_A7] == out['sp0'] - 12
    assert p.var('bank') == 0 and f.page == 0
    f.track, f.page = 2, 1
    out, _ = p.run(0x400404ae, {0x400404b8, 0x400404c6}, {UC_M68K_REG_A2: obj})
    assert out['at'] == 0x400404b8 and out[UC_M68K_REG_A7] == out['sp0'] - 4 and p.u.reg_read(UC_M68K_REG_D0) == 1
    assert p.r32(out['sp0'] - 4) == FAKE + 0x100

    # The view leaves the 128 tracks: back to pages 1..4. A decode puts steps 1..64
    # in the live pattern first; steps 65..128 stay in S.
    f.track = 0
    p.call('seq128_page_jump', FAKE + 0x100, 4)
    assert p.var('bank') == 1
    f.track = 2
    p.call('follow')
    assert p.var('bank') == 0 and half(p, P, 0) == A[0]
    f.track = 0
    p.call('seq128_page_jump', FAKE + 0x100, 5)
    f.calls.clear()
    assert p.call('seq128_decode_call', P, 0, 0) == 1
    assert f.calls[0][1] == bytes(13) and p.var('bank') == 0 and half(p, SHADOW, 0) == B[0]

    # The length back to 64 or less: the track is a stock track again, and
    # keeps its slot: past 64 again, its steps 65..128 are as they were.
    p.call('seq128_page_jump', FAKE + 0x100, 4)
    p.w8(STEP + 0, 70); p.w8(LAST + 0, 69)
    assert p.call('seq128_len_set', 0, 64) == 64
    assert var8('st_steps_len', 0) == 0 and var8('seq128_live_half', 0) == 0 and route(0, 0) == route(0, 1) == 0
    assert half(p, P, 0) == A[0] and half(p, SHADOW, 0) == B[0] and (p.r8(STEP), p.r8(LAST)) == (6, 5)
    assert want(2, 0) == 0 and has(2, 0)
    assert var8('seq128_live_half', 1) == 1                           # track 2 is still on 65..128
    p.call('follow')                                  # the view is on a stock track: pages 1..4
    assert p.var('bank') == 0
    assert p.call('seq128_len_set', 0, 112) == 64 and half(p, SHADOW, 0) == B[0] and var8('st_steps_len', 0) == 112

    # The pattern mode changes: the lengths stay asked for, the tracks play 64.
    p.w8(P + 0x21379, 0); p.call('follow')
    assert var8('st_steps_len', 0) == var8('st_steps_len', 1) == 0 and not p.var('seq_in') and want(2, 0) == 112
    assert all(words(at) == SITES[at] for at in seq_sites)
    p.w8(P + 0x21379, 1); p.call('follow')
    assert (var8('st_steps_len', 0), var8('st_steps_len', 1)) == (112, 128) and p.var('seq_in')

    # Another pattern: steps 65..128 of P go to their slots, Q has its own.
    p.call('seq128_page_jump', FAKE + 0x100, 5)
    assert p.var('bank') == 1
    p.w8(STEP + 1, 101)
    p.w32(NOW, Q)
    p.call('follow')
    assert p.var('st_steps_pattern') == Q and p.var('bank') == 0 and not p.var('seq_in')
    assert half(p, P, 0) == A[0] and half(p, P, 1) == A[1] and p.r8(STEP + 1) == 37
    assert bytes(p.u.mem_read(REC(2) + 20, 0x3c0)) == B[0][:0x3c0]
    assert all(words(at) == SITES[at] for at in seq_sites)
    for t in range(13):
        p.w16(Q + TRACK * t + 0x3c9, 64)
    fill_half(p, Q, 0, rnd)
    QA = half(p, Q, 0)
    f.pattern, f.track = Q, 0
    assert p.call('seq128_len_set', 0, 128) == 64 and has(5, 0) and half(p, SHADOW, 0) == QA
    fill_half(p, SHADOW, 0, rnd)
    QB = half(p, SHADOW, 0)
    p.w32(NOW, P); f.pattern = P
    p.call('follow')
    assert p.var('st_steps_pattern') == P and p.var('seq_in') and half(p, SHADOW, 0) == B[0] and half(p, SHADOW, 1) == B[1]
    assert (var8('st_steps_len', 0), var8('st_steps_len', 1)) == (112, 128) and (route(1, 0), route(1, 1)) == (P, SHADOW)
    assert trig(p, 0x4008cf78, 0x4008cf86, 1, P, 70) == (SHADOW, 6)
    p.w32(NOW, Q); f.pattern = Q
    p.call('follow')
    assert half(p, SHADOW, 0) == QB and var8('st_steps_len', 0) == 128 and var8('st_steps_len', 1) == 0
    # Playhead keeps the step sites while a kit has a mode: a pattern with
    # none past 64 takes out the advance only; without the mode, all of them.
    p.w32(0x43bd843c, KIT)
    assert p.call('playhead_seq_set', 2, 3, 1) == 0
    p.w32(NOW, PATTERNS + 9 * SIZE)                    # a pattern with none past 64
    p.call('follow')
    ours = (0x4008d178, 0x4008b954, 0x4008bdbc, 0x4008d564, 0x4008d2c6)   # the advance, the loop remaps, the master
    assert not p.var('seq_in') and all(words(at) == SITES[at] for at in ours)
    assert all(patched(at) for at in seq_sites if at not in ours)
    assert p.call('playhead_seq_set', 2, 3, 0) == 0
    p.w32(0x43bd843c, 0)
    assert all(words(at) == SITES[at] for at in seq_sites)
    assert all(patched(at) for at in ui_sites)
    p.w32(NOW, P)
    assert behaviour(p) == stock
    store_tests(p, symbols)
    lanes_tests(p, symbols)
    copy_tests(p, symbols)
    lfo_lane_tests(p, symbols)
    pattern_mode_tests(p, symbols, f)
    per_track_master_tests(p, symbols, f)
    print('PASS: 128 steps (seq128-st) 1.0.1: automatic sites, refusals, length, halves, swaps, PAGE, LEDs, '
          'stock image guards, records across patterns, Playhead orders over 128 steps through the step service, '
          'records (columns, room), the store (scan, foreign data, 0.9 zone), the working copy at power-off, '
          'while running and at boot (CRC, A/B, cuts, budget, drain), the project files (catalog, chained free blocks, '
          'save, load, NEW, changed patterns, torn header, no room), 158 lanes in each half (the stock '
          'block share, the record lanes, the update refusal past 158), copy, paste, clear and undo of whole patterns, '
          'LFO3/ARP lanes of steps 65..128 (the shadow store, swaps, census, records, refusal), '
          'pattern mode past 64 (the menu, every track, the master counter, the change, per-track lengths kept)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
