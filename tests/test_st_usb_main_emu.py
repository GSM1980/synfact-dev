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

PCM,USB,APP,BANK=0x8000ded0,0x80004760,0x49000000,0x47080000
HEAP_BASE,HEAP_END,BUFFER_BYTES=0x444e48c0,0x454e48c0,0x200000
HEAP=HEAP_END-BUFFER_BYTES
SITE,END=0x4008fbec,0x4008fc1c
REGS=(UC_M68K_REG_D0,UC_M68K_REG_D1,UC_M68K_REG_D2,UC_M68K_REG_D3,
      UC_M68K_REG_D4,UC_M68K_REG_D5,UC_M68K_REG_D6,UC_M68K_REG_D7,
      UC_M68K_REG_A0,UC_M68K_REG_A1,UC_M68K_REG_A2,UC_M68K_REG_A3,
      UC_M68K_REG_A4,UC_M68K_REG_A5,UC_M68K_REG_A6)

def pack(values):return struct.pack('>%dI'%len(values),*[v&0xffffffff for v in values])

def spinback_oracle(sample, end, length):
    """Offline PCM fixture for one cycle of the accelerating reverse head."""
    result=[]
    phase=0
    for t in range(length):
        index,fraction=divmod(phase,512)
        a=sample(end-1-min(index,length-1))
        b=sample(end-1-min(index+1,length-1))
        result.append([((x//1024*(512-fraction)+y//1024*fraction)//512)*1024
                       for x,y in zip(a,b)])
        phase+=(524288+t*(1048576//length))//2048
    return result

class Output(Core):
    def __init__(self,folder):
        self.held=set();self.heap_result=HEAP;self.allocated=[];self.seen=[];self.callbacks=[]
        super().__init__(folder)
        self.u.mem_map(0x80000000,0x10000);self.u.mem_map(APP,0x10000)
        self.u.mem_map(0x47000000,0x800000)
        self.w(APP+0x5c,APP+0x300);self.w(APP+0x308,APP+0x2000)
        self.w(APP+0x2000,0x401c849c)
        assert bytes(self.u.mem_read(SITE,2))==bytes.fromhex('4eb9')
        assert self.word(SITE+2)==self.sym['core:core_usb_main']
    def code(self,u,pc,size,user):
        if pc==0x401036d0:
            assert u.reg_read(UC_M68K_REG_SR)&0x700==0, 'heap called with IRQs masked'
            self.allocated.append(self.args(1)[0]);self.ret(self.heap_result);return
        if pc==0x40102f40:self.ret(int(self.args(1)[0] in self.held));return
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
    bank=folder/'synfact-machines.smz4';raw=bank.read_bytes();n,nrel=struct.unpack_from('>2I',raw,52)
    data=bytearray(raw[80+4*nrel:80+4*nrel+n])
    for off in struct.unpack_from('>%dI'%nrel,raw,80):
        struct.pack_into('>I',data,off,struct.unpack_from('>I',data,off)[0]+BANK)
    m=Output(folder);m.u.mem_write(BANK,bytes(data))
    symbols={s.name:BANK+s.value for s in Elf.load(bank.with_suffix('.work')/'main.elf').symbols if s.name}
    name,init,subs,count=struct.unpack('>4I',bytes(m.u.mem_read(symbols['br_module'],16)))
    events=dict(struct.unpack('>2I',bytes(m.u.mem_read(subs+8*i,8))) for i in range(count))
    assert set(events)=={0,1,2,3,5,6,18,19}
    # The real core tick passes the controller at app+40h, whereas KEY
    # passes app itself. Do not call the bank tick with a fabricated app ABI.
    m.u.mem_write(APP+0x900,pack([events[0],0]))
    m.w(m.sym['core:core_tick_table']+2,APP+0x900)
    m.u.ctl_remove_cache(m.sym['core:core_tick'],m.sym['core:core_tick']+96)
    def tick():return m.call_at(m.sym['core:core_tick'],APP+0x40)
    m.w(APP+0x1000,1);m.w(APP+0x1004,APP+0x1100);m.w(APP+0x1100,8)
    assert m.call_at(init,APP+0x1000)==0
    rejected=(0,HEAP_BASE-16,HEAP_BASE+1,HEAP+16,0x46000000,0xfffffff0)
    for bad in rejected:
        m.heap_result=bad;m.w(symbols['br_status'],0);tick()
        assert m.word(symbols['br_status'])==2
        assert (m.word(symbols['engine']),m.word(symbols['engine']+4))==(0,0)
    m.heap_result=HEAP;tick()
    assert m.allocated==[BUFFER_BYTES]*len(rejected)       # no retry after a refused allocation
    m.w(symbols['br_status'],0);tick()
    assert m.word(symbols['br_status'])==1
    assert (m.word(symbols['engine']),m.word(symbols['engine']+4))==(HEAP,HEAP+BUFFER_BYTES//2)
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
    m.held={2};m.w(0x402d7360,14400)
    assert key(39,1)==1
    spinback=spinback_oracle(dry,7680,3000)
    block(7680)
    assert block(7712)==pack([v for stereo in spinback[32:64] for v in stereo])
    # Disengage both keys before the UI ticks. Only NO may release the effect.
    m.held=set();assert key(2,16)==0 and key(39,16)==1
    for b in range(1800):
        if b%50==0:
            tick()
            assert m.word(symbols['engine']+12)&7==4, 'repeat cancelled by a controller tick'
        actual=struct.unpack('>64i',block(7744+32*b))
        for i in range(32):
            phase=(64+32*b+i)%3000
            if phase>=32:assert list(actual[2*i:2*i+2])==spinback[phase]
    next_frame=7744+32*1800
    assert key(13,1)==1 and key(13,16)==1
    block(next_frame)
    assert block(next_frame+32)==pack([v for i in range(next_frame+32,next_frame+64) for v in dry(i)])
    assert key(39,1)==0                         # unrelated press passes through
    m.held={2};assert key(36,1)==1
    m.w(APP+0x2000,0x12345678);tick()
    assert m.word(symbols['engine']+12)&7==1 and key(36,16)==1
    assert key(13,1)==1 and key(13,16)==1 and m.word(symbols['engine']+12)&7==0
    assert m.allocated==[BUFFER_BYTES]*(len(rejected)+1)   # audio never allocates
    print(f'PASS: {cases} linked USB hook/scatter cases; live ABI, slots, callback order and reduced mixer bypass; '
          'real SMZ init/heap bounds and failure/input/publication/capture/latch and NO release')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    verify(p.parse_args().folder)
