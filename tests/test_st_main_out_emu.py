"""Linked physical output hook, native output gates and real repeat bank.

Executes the genuine begin bridge and MAIN output call site before its cache/
DMA handoff. Heap and held-key queries are explicit boundaries.
Analog *control words* execute native stock code; this does not model the
physical ADC/VCA transfer, settling time or listening result on the instrument.
"""
import argparse
import json
from pathlib import Path
import struct
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from test_st_usb_main_emu import Output,APP,BANK,PCM,SP,pack
from elekloader.sdk.elf import Elf
from unicorn.m68k_const import *

class Physical(Output):
    def __init__(self,folder):
        self.queries=0
        super().__init__(folder)
        self.u.mem_map(0xfc070000,0x1000)  # read-only timer boundary, value zero
        self.w(0x405d34a4,5)                # real native mode getter's value
    def code(self,u,pc,n,user):
        if pc==0x40006f36:self.queries+=1;return  # execute the real getter/RTS
        if pc in (APP+0x3200,APP+0x3300):
            codec,pcm=self.args(2);assert pcm==PCM
            self.seen.append(pc);self.w(codec+20,self.word(codec+20)^(1 if pc==APP+0x3200 else 7))
            self.ret(0);return
        super().code(u,pc,n,user)
    def begin(self,fn):
        self.u.mem_write(APP+0xa00,pack([fn,0]))
        self.w(self.sym['core:core_render_in_table']+2,APP+0xa00)
        at=self.sym['core:core_render_in']
        self.u.ctl_remove_cache(at,at+128)
        self.u.reg_write(UC_M68K_REG_SR,0x2700);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.emu_start(at,0x400a385e,count=20000)
        assert self.u.reg_read(UC_M68K_REG_PC)==0x400a385e
    def output(self,fn,codec):
        callbacks=fn if isinstance(fn,list) else [fn]
        self.u.mem_write(APP+0xb00,pack([*callbacks,0]))
        self.w(self.sym['core:core_main_out_table']+2,APP+0xb00)
        at=self.sym['core:core_main_out']
        self.u.ctl_remove_cache(at,at+96)
        self.u.reg_write(UC_M68K_REG_SR,0x2700);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.mem_write(SP,pack([codec,0x1234,0x5678,0x87654321]))
        before=self.queries
        self.u.emu_start(0x400a4fd4,0x400a4fda,count=20000)
        assert self.u.reg_read(UC_M68K_REG_A7)==SP
        assert self.queries==before+1 and self.u.reg_read(UC_M68K_REG_D0)==5
        assert bytes(self.u.mem_read(SP,16))==pack([codec,0x1234,0x5678,0x87654321])

def verify(folder):
    m=Physical(folder)
    assert bytes(m.u.mem_read(0x400a4fd4,6))==struct.pack('>HI',0x4eb9,m.sym['core:core_main_out'])
    for callbacks in ([],[APP+0x3200],[APP+0x3200,APP+0x3300]):
        m.u.mem_write(0x80000000,pack([0x12345678]*256));m.seen=[]
        m.output(callbacks,0x80000000);assert m.seen==callbacks
        delta=0
        for fn in callbacks:delta^=1 if fn==APP+0x3200 else 7
        expected=[0x12345678]*256;expected[5]^=delta
        assert bytes(m.u.mem_read(0x80000000,1024))==pack(expected)
    # Compact resident reader vs an independent byte oracle, every alignment,
    # tiny/long/tail sizes and invalid pointers with a zero-length request.
    source=bytes((i*73+19)&255 for i in range(160))
    m.u.mem_write(APP+0x7000,source)
    for src in range(4):
        for dst in range(4):
            for length in (0,1,2,3,4,7,8,15,32,63,64):
                m.u.mem_write(APP+0x7400,bytes([0x5a])*96)
                assert m.call_at(m.sym['core:core_smz_memory_read'],APP+0x7000,src,APP+0x7404+dst,length)==0
                expected=bytearray([0x5a]*96);expected[4+dst:4+dst+length]=source[src:src+length]
                assert bytes(m.u.mem_read(APP+0x7400,96))==expected
    assert m.call_at(m.sym['core:core_smz_memory_read'],0xffffffff,0,0xffffffff,0)==0
    raw=(folder/'synfact-machines.smz4').read_bytes();n,nrel=struct.unpack_from('>2I',raw,52)
    data=bytearray(raw[80+4*nrel:80+4*nrel+n])
    for off in struct.unpack_from('>%dI'%nrel,raw,80):
        struct.pack_into('>I',data,off,struct.unpack_from('>I',data,off)[0]+BANK)
    m.u.mem_write(BANK,bytes(data))
    symbols={s.name:BANK+s.value for s in Elf.load(folder/'synfact-machines.work/main.elf').symbols if s.name}
    _,init,subs,count=struct.unpack('>4I',bytes(m.u.mem_read(symbols['br_module'],16)))
    events=dict(struct.unpack('>2I',bytes(m.u.mem_read(subs+8*i,8))) for i in range(count))
    assert set(events)=={0,2,5,6,15,16}
    m.w(APP+0x1000,1);m.w(APP+0x1004,APP+0x1100);m.w(APP+0x1100,8)
    assert m.call_at(init,APP+0x1000)==0
    m.call_at(events[0],APP+0x40)
    m.w(0x402d7010,14400)
    def key(k,flags):
        m.u.mem_write(APP+0x1200,pack([0,0,0,k,flags]))
        return m.call_at(events[2],APP,APP+0x1200)
    def pcm(frame):return [v for i in range(frame,frame+32) for v in (i*1024+17,-i*512-19)]
    for b in range(256):
        m.u.mem_write(PCM,pack(pcm(b*32)));m.call_at(events[15],PCM)
    codec=0x80000000
    def run_block(frame,setting,active,bank):
        codec=0x80000000+1024*bank;other=0x80000000+1024*(1-bank)
        initial=[0x23232323]*256
        m.u.mem_write(codec,pack(initial));m.u.mem_write(other,pack([0x34343434]*256))
        m.u.mem_write(0x8000313d,bytes([setting]));m.begin(events[5])
        assert m.u.mem_read(0x8000313d,1)==bytes([0 if active else setting])
        # Native analog-FX output VCA gate: on preserves, off clears words
        # 35/36. The sampled input buffer/current software PCM remains intact.
        ctrl=APP+0x6000;m.u.mem_write(ctrl,bytes([0x12])*256)
        m.u.reg_write(UC_M68K_REG_A3,ctrl);m.u.mem_write(0x80003148,b'\0\0')
        adc=bytes((j*29)&255 for j in range(128));m.u.mem_write(0x80003950,adc)
        m.u.emu_start(0x4009084a,0x40090872,count=1000)
        expected_gain=bytes(4) if active or setting==0 else bytes([0x12])*4
        assert bytes(m.u.mem_read(ctrl+70,4))==expected_gain
        assert bytes(m.u.mem_read(0x80003950,128))==adc
        m.u.mem_write(PCM,pack(pcm(frame)));m.call_at(events[15],PCM)
        processed=list(struct.unpack('>64i',bytes(m.u.mem_read(PCM,256))))
        m.output(events[16],codec)
        assert m.u.mem_read(0x8000313d,1)==bytes([setting]), 'runtime setting was not restored'
        result=list(struct.unpack('>256I',bytes(m.u.mem_read(codec,1024))))
        expected=initial[:]
        if active:
            for i in range(32):
                for ch,slot in ((0,5),(1,3)):
                    x=processed[2*i+ch];x=0x7fffffff if x==-0x80000000 else -x
                    expected[8*i+slot]=(x>>8)&0xffffffff
        assert result==expected
        assert bytes(m.u.mem_read(other,1024))==pack([0x34343434]*256)
        return processed
    run_block(8192,2,False,0)
    m.held={2};assert key(39,1)==1
    for b in range(160):run_block(8224+32*b,2,True,b&1)
    # Setting AUTO is restored too, never committed to OFF.
    run_block(13344,1,True,0)
    m.held=set();assert key(2,16)==0 and key(39,16)==1
    run_block(13376,2,True,1)             # release fade remains under the gate
    run_block(13408,2,False,0)
    # Native paths that omit MAIN output still restore at the IRQ-exit event.
    m.held={2};assert key(36,1)==1
    m.u.mem_write(0x8000313d,b'\2');m.begin(events[5])
    assert m.u.mem_read(0x8000313d,1)==b'\0'
    m.call_at(events[6]);assert m.u.mem_read(0x8000313d,1)==b'\2'
    assert m.allocated==[2097152]
    print('PASS: 177 aligned/tail/zero reader cases; real native FX VCA gate; '
          '164 physical blocks on both codec banks; exact sink PCM/slots, IRQ mute restoration and early-path fallback')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    verify(p.parse_args().folder)
