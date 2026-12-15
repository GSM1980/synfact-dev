"""Execute the linked USB hook/scatter and real bank module; no device I/O.

The native heap/held-key functions are task-side boundaries. The core stub,
native USB scatter, bank init/input/tick/audio, engine and copy code execute.
Physical EMAC preservation is separately checked on analog-emu by the bench.
"""
import argparse
from pathlib import Path
import random
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from test_st_safe_boot_emu import Core,SP,RET
from elekloader.sdk.elf import Elf
from unicorn.m68k_const import *

PCM,USB,APP,BANK=0x8000ded0,0x80004760,0x49000000,0x47500000
HISTORY,TAKE=0x46020000,0x46a20000
SITE,END=0x4008fbec,0x4008fc1c
REGS=(UC_M68K_REG_D0,UC_M68K_REG_D1,UC_M68K_REG_D2,UC_M68K_REG_D3,
      UC_M68K_REG_D4,UC_M68K_REG_D5,UC_M68K_REG_D6,UC_M68K_REG_D7,
      UC_M68K_REG_A0,UC_M68K_REG_A1,UC_M68K_REG_A2,UC_M68K_REG_A3,
      UC_M68K_REG_A4,UC_M68K_REG_A5,UC_M68K_REG_A6)

def pack(values):return struct.pack('>%dI'%len(values),*[v&0xffffffff for v in values])

def dry_source(frame):
    """The dry frame a stereo pair is (dry() below makes every frame unique), or None."""
    l,r=(v-(1<<32) if v>=1<<31 else v for v in frame)
    f,rest=divmod(l-11,64)
    return f if not rest and r==-f*32-3 else None

class Output(Core):
    def __init__(self,folder):
        self.held=set();self.allocated=[];self.freed=[]
        self.seen=[];self.callbacks=[]
        super().__init__(folder)
        self.u.mem_map(0x80000000,0x10000);self.u.mem_map(APP,0x10000)
        self.u.mem_map(HISTORY,0x17e0000)
        self.w(APP+0x5c,APP+0x300);self.w(APP+0x308,APP+0x2000)
        self.w(APP+0x58,APP+0x300)
        self.w(APP+0x2000,0x401c849c)
        assert bytes(self.u.mem_read(SITE,2))==bytes.fromhex('4eb9')
        assert self.word(SITE+2)==self.sym['core:core_usb_main']
    def code(self,u,pc,size,user):
        if pc==0x401036d0:
            assert u.reg_read(UC_M68K_REG_SR)&0x700==0, 'heap called with IRQs masked'
            size=self.args(1)[0]
            if size==108:   # Performance FX overlay allocation, separate from PCM
                self.ret(APP+0x8000);return
            self.allocated.append(size);self.ret(0);return
        if pc==0x401038d6:
            assert u.reg_read(UC_M68K_REG_SR)&0x700==0
            self.freed.append(self.args(1)[0]);self.ret(0);return
        if pc==0x40102f40:self.ret(int(self.args(1)[0] in self.held));return
        if pc==0x40100d86:  # push Performance FX's nonopaque overlay
            manager,pair,_=self.args(3)
            self.w(APP+0x408,self.word(pair));self.w(manager+0x18,APP+0x400)
            self.ret(0);return
        if pc==0x400ffec6:
            self.w(APP+0x58,APP+0x300);self.ret(0);return
        if pc in (0x400ffd6a,0x400ffcb8,0x4016dfac,0x400ffe22):
            self.ret(0);return
        if pc in (APP+0x3000,APP+0x3100):
            assert self.args(1)==(PCM,)
            self.seen.append(pc)
            data=struct.unpack('>64I',bytes(u.mem_read(PCM,256)))
            delta=1 if pc==APP+0x3000 else 7
            u.mem_write(PCM,pack([x^delta for x in data]))
            for r in (UC_M68K_REG_D1,UC_M68K_REG_A0,UC_M68K_REG_A1):u.reg_write(r,0x11223344)
            self.ret(0xaabbccdd);return
        super().code(u,pc,size,user)
    def call_at(self,address,*args):
        self.u.reg_write(UC_M68K_REG_SR,0x2000);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.mem_write(SP,pack([RET,*args]))
        self.u.emu_start(address,RET,count=2000000)
        assert self.u.reg_read(UC_M68K_REG_PC)==RET
        assert self.u.reg_read(UC_M68K_REG_A7)==SP+4
        return self.u.reg_read(UC_M68K_REG_D0)

    def load_performance_fx(self, folder):
        bank=folder/'synfact-machines.smz4'
        raw=bank.read_bytes();n,nrel=struct.unpack_from('>2I',raw,52)
        directory,count=struct.unpack_from('>2I',raw,32)
        data=bytearray(raw[80+4*nrel:80+4*nrel+n])
        for off in struct.unpack_from('>%dI'%nrel,raw,80):
            struct.pack_into('>I',data,off,struct.unpack_from('>I',data,off)[0]+BANK)
        self.u.mem_write(BANK,bytes(data))
        symbols={s.name:BANK+s.value for s in Elf.load(bank.with_suffix('.work')/'main.elf').symbols if s.name}
        name,init,subs,nsubs=struct.unpack('>4I',self.u.mem_read(symbols['perffx_module'],16))
        names=[]
        for i in range(count):
            address=self.word(BANK+directory+16*i)
            names.append(data[address-BANK:data.index(0,address-BANK)])
        assert names.count(b'Performance FX')==1 and b'BEAT REPEAT' not in names
        assert bytes(self.u.mem_read(name,15))==b'Performance FX\0'
        events=dict(struct.iter_unpack('>2I',self.u.mem_read(subs,8*nsubs)))
        assert len(events)==nsubs and set(events)=={0,1,2,3,5,6,11,18,19}
        self.w(APP+0x1000,3);self.w(APP+0x1004,self.sym['core:core_machine_ui_api'])
        self.call_at(self.sym['core:core_pitch_begin'],APP+0x1100,1)
        assert self.call_at(init,APP+0x1000)==0
        assert self.call_at(self.sym['core:core_pitch_finish'],1)==0
        return symbols,events
    def scatter(self):
        self.u.reg_write(UC_M68K_REG_SR,0x2700);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.mem_write(SP,pack([0xcafebabe]))
        self.u.emu_start(SITE,END,count=20000)
        assert self.u.reg_read(UC_M68K_REG_PC)==END
        assert self.u.reg_read(UC_M68K_REG_A7)==SP and self.word(SP)==0xcafebabe

def verify(folder):
    m=Output(folder);rng=random.Random(0x142);cases=0
    for idle,subscribers in ((0,[]),(0,[APP+0x3000]),(0,[APP+0x3000,APP+0x3100]),
                             (1,[APP+0x3000]),(2,[APP+0x3000])):
        m.w(m.sym['core:core_audio_idle_active'],idle)
        called=[] if idle else subscribers
        for _ in range(40):
            values=[rng.getrandbits(32) for _ in REGS]
            for r,v in zip(REGS,values):m.u.reg_write(r,v)
            source=[rng.getrandbits(32) for _ in range(64)]
            slots=[rng.getrandbits(32) for _ in range(640)]
            physical=rng.randbytes(256)
            m.u.mem_write(PCM,pack(source));m.u.mem_write(USB,pack(slots))
            m.u.mem_write(0x8000dfd0,physical)
            m.u.mem_write(APP+0x800,pack([*subscribers,0]))
            m.w(m.sym['core:core_usb_main_table']+2,APP+0x800)
            m.u.ctl_remove_cache(m.sym['core:core_usb_main'],m.sym['core:core_usb_main']+64)
            m.seen=[];m.scatter();assert m.seen==called
            delta=0
            for fn in called:delta^=1 if fn==APP+0x3000 else 7
            expected=list(slots)
            for i in range(32):expected[20*i:20*i+2]=[source[2*i]^delta,source[2*i+1]^delta]
            assert bytes(m.u.mem_read(USB,2560))==pack(expected)
            assert bytes(m.u.mem_read(0x8000dfd0,256))==physical
            for idx in (2,3,4,5,6,7,10,11,14):assert m.u.reg_read(REGS[idx])==values[idx]
            assert m.u.reg_read(UC_M68K_REG_A4)==USB
            cases+=1
    # Execute the real source-built SMZ module, including task publication.
    m=Output(folder)
    symbols,events=m.load_performance_fx(folder)
    # The real core tick passes the controller at app+40h, whereas KEY
    # passes app itself. Do not call the bank tick with a fabricated app ABI.
    m.u.mem_write(APP+0x900,pack([events[0],0]))
    m.w(m.sym['core:core_tick_table']+2,APP+0x900)
    m.u.ctl_remove_cache(m.sym['core:core_tick'],m.sym['core:core_tick']+96)
    def tick():return m.call_at(m.sym['core:core_tick'],APP+0x40)
    tick()
    assert (m.word(symbols['br_engine_state']),m.word(symbols['br_engine_state']+4))==(HISTORY,TAKE)
    m.u.mem_write(APP+0x800,pack([events[18],0]))
    m.w(m.sym['core:core_usb_main_table']+2,APP+0x800)
    m.u.ctl_remove_cache(m.sym['core:core_usb_main'],m.sym['core:core_usb_main']+64)
    def dry(frame):return [frame*64+11,-frame*32-3]
    def block(start):
        m.u.mem_write(PCM,pack([v for i in range(start,start+32) for v in dry(i)]));m.scatter()
        return bytes(m.u.mem_read(PCM,256))
    def key(k,flags):
        m.u.mem_write(APP+0x1200,pack([0,0,0,k,flags]))
        return m.call_at(events[2],APP,APP+0x1200)
    for i in range(240):assert block(32*i)==pack([v for j in range(32*i,32*i+32) for v in dry(j)])
    # Closed, nothing is recorded. Opening Performance FX (double TRK)
    # starts the ring; on page 2 (MASHUP) trig 11 alone repeats the last 1/4.
    assert m.word(symbols['br_engine_state']+28)==0
    m.w(0x402d7360,14400)                       # 120 BPM: a quarter is 24,000 frames
    assert key(2,1)==0 and key(2,16)==0
    assert key(2,1)==1 and key(2,16)==1
    assert m.u.mem_read(symbols['br_recording'],1)==b'\1'
    assert key(18,1)==1 and key(18,16)==1       # PAGE: page 2
    end=7680+32*760
    for at in range(7680,end,32):block(at)
    assert key(34,1)==1
    # Stopped, the repeat starts at once. Past the 64-frame entry blend every
    # output frame that is a dry frame (dry() makes each one unique; the
    # 64-frame seams that start each pass are blends) is one of the quarter
    # recorded up to the press, in order, and each pass starts 24,000 frames
    # after the last, one quarter back.
    pairs=[];blends=0
    for b in range(1800):
        if b%50==0:
            tick()                              # controller ticks must not cancel the effect
            assert m.word(symbols['mu_state'])!=0, 'repeat cancelled by a controller tick'
        actual=struct.unpack('>64i',block(end+32*b))
        for i in range(32):
            t=32*b+i
            if t<64:continue
            got=dry_source(actual[2*i:2*i+2])
            if got is None:blends+=1
            else:pairs.append((t,got-t))
    counts={}
    for t,offset in pairs:counts[offset]=counts.get(offset,0)+1
    passes=sorted((offset for offset,n in counts.items() if n>=100),reverse=True)   # one offset a pass
    assert len(passes)>=3 and all(a-b==24000 for a,b in zip(passes,passes[1:])),passes
    starts=[min(t for t,offset in pairs if offset==o) for o in passes[1:]]          # first dry frame after each seam
    assert all(b-a==24000 for a,b in zip(starts,starts[1:])),starts
    odd=[t for t,offset in pairs if counts[offset]<100]                             # a blend that happens to look dry
    assert all(any(c-64<=t<c for c in starts) for t in odd),odd                     # only inside a seam
    assert blends<=64*(len(passes)+1),blends
    pairs=[(t,offset) for t,offset in pairs if counts[offset]>=100]
    sources=[t+offset for t,offset in pairs]
    assert end+32-24000-64<=min(sources) and max(sources)<end+32,(min(sources),max(sources),end)
    next_frame=end+32*1800
    assert key(34,16)==1
    for b in range(40):                         # released: back to the live mix
        if block(next_frame+32*b)==pack([v for i in range(next_frame+32*b,next_frame+32*b+32) for v in dry(i)]):break
    else:raise AssertionError('still repeating after release')
    after=next_frame+32*(b+1)
    for b in range(20):
        assert block(after+32*b)==pack([v for i in range(after+32*b,after+32*b+32) for v in dry(i)])
    assert m.word(symbols['mu_state'])==0
    # NO closes the page; the next tick stops the recording.
    assert key(13,1)==1 and key(13,16)==1
    tick()
    assert m.u.mem_read(symbols['br_recording'],1)==b'\0'
    assert key(39,1)==0 and key(39,16)==0       # unrelated press passes through
    m.held={2}
    for k in (36,37,38,39):
        assert key(k,1)==0 and key(k,16)==0     # no TRK + trig shortcut while closed
    assert m.word(symbols['br_engine_state']+12)&31==0
    assert not m.allocated and not m.freed   # audio never allocates
    print(f'PASS: {cases} linked USB hook/scatter cases; live ABI, slots, callback order and reduced mixer bypass; '
          'real SMZ init, fixed DDR/input/publication, capture only while open, a MASHUP 1/4 repeat and release')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    verify(p.parse_args().folder)
