"""POLY 1.11 UNISON SPREAD on the linked ColdFire bank (Unicorn, no EMAC).

Runs the bank's own poly_native(ST_NATIVE_PUBLISH) on a big-endian working
block, as the MAIN audio interrupt does after modulation, with and without
the M.MOD copy of the master's row. Checks each voice's PAN word (row word
2Fh), its clamps, and that nothing else in the block changes. The offsets are
set directly; their arithmetic is covered by tests/test_st_poly.c.
No device access.

    python -B tests/test_st_poly_spread_emu.py --bank BANK.smz4
"""
import argparse,random,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from elekloader.sdk import elf
from unicorn import Uc,UC_ARCH_M68K,UC_MODE_BIG_ENDIAN
from unicorn.m68k_const import *

BANK,STACK,RETURN,ARGS,WORK=0x47000000,0x4801f000,0x4f000000,0x48010000,0x80006348
SIZE=0x754+13*124
PUBLISH=3                       # ST_NATIVE_PUBLISH (syntakt/native.h)
def pan_at(t):return 0x1c+142*t+0x5e

class Bank:
    def __init__(self,path):
        self.u=u=Uc(UC_ARCH_M68K,UC_MODE_BIG_ENDIAN);u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.reg_write(UC_M68K_REG_SR,0x2700)
        for at,n in [(BANK,0x200000),(0x48000000,0x20000),(RETURN,0x1000),(0x80000000,0x10000)]:u.mem_map(at,n)
        raw=path.read_bytes();n,nrel=struct.unpack_from('>2I',raw,52)
        data=bytearray(raw[80+4*nrel:80+4*nrel+n])
        for off in struct.unpack_from('>%dI'%nrel,raw,80):
            struct.pack_into('>I',data,off,struct.unpack_from('>I',data,off)[0]+BANK)
        u.mem_write(BANK,bytes(data))
        e=elf.Elf.load(path.with_suffix('.work')/'main.elf')
        self.sym={s.name:BANK+s.value for s in e.symbols if s.name}
    def w32(self,at,v):self.u.mem_write(at,struct.pack('>I',v&0xffffffff))
    def call(self,fn,*args):
        u=self.u;sp=STACK-4*(len(args)+1)
        u.mem_write(sp,struct.pack('>%dI'%(1+len(args)),RETURN,*args));u.reg_write(UC_M68K_REG_A7,sp)
        u.emu_start(self.sym[fn],RETURN,count=200000)
        assert u.reg_read(UC_M68K_REG_PC)==RETURN and u.reg_read(UC_M68K_REG_A7)==sp+4,fn
        return u.reg_read(UC_M68K_REG_D0)
    def setup(self,offsets,owners=None):
        mask=0
        for t,v in enumerate(offsets):
            self.w32(self.sym['poly_pan_offset']+4*t,v)
            if v:mask|=1<<t
        self.w32(self.sym['poly_pan_mask'],mask)
        owners=owners or list(range(12))
        shared=[t for t in range(1,12) if owners[t]<t]
        self.u.mem_write(self.sym['poly_post_map'],bytes(owners))
        self.w32(self.sym['poly_shared_mask'],sum(1<<t for t in shared))
        if shared:self.w32(self.sym['poly_publish_span'],(shared[0]<<8)|(shared[-1]+1))
    def publish(self,data):
        self.u.mem_write(WORK,data);self.w32(ARGS,WORK)
        assert self.call('poly_native',PUBLISH,ARGS,ARGS+16)==0   # observe-only: stock continues
        return bytes(self.u.mem_read(WORK,SIZE))

def oracle(data,offsets,owners):
    out=bytearray(data)
    for t in range(1,12):
        o=owners[t]
        if o<t:
            out[2*t:2*t+2]=data[2*o:2*o+2]
            out[28+142*t:28+142*(t+1)]=data[28+142*o:28+142*(o+1)]
            d,s=0x754+124*t,0x754+124*o
            for a,b in ((0,101),(104,123)):out[d+a:d+b]=data[s+a:s+b]
    for t,v in enumerate(offsets):
        if v:
            p=struct.unpack_from('>h',out,pan_at(t))[0]+v
            struct.pack_into('>h',out,pan_at(t),max(0x100,min(0x7f00,p)))
    return bytes(out)

def main():
    p=argparse.ArgumentParser();p.add_argument('--bank',type=Path,required=True);a=p.parse_args()
    b=Bank(a.bank);rng=random.Random(0x5350);cases=0
    side=0x3f00
    layouts=[   # (owners, offsets) as poly_publish_voice_groups writes them
        (list(range(12)),[-side,0,side]+[0]*9),                                   # P.MOD, 3 voices, 100%
        ([0,0,0]+list(range(3,12)),[-side,0,side]+[0]*9),                          # M.MOD, 3 voices
        ([0,0,0,0]+list(range(4,12)),[-side,side//3,-side//3,side]+[0]*8),         # M.MOD, 4 voices
        ([0,1,2,3,4,4]+list(range(6,12)),[0]*4+[-0xa80,0xa80]+[0]*6),               # M.MOD, 2 voices at 17%
        (list(range(8))+[8,8,8,11],[0]*8+[-0x1500,0,0x1500,0]),                    # analog 9-10-11 at 33%
        ([0,0,2,2,4,4,6,6,8,8,10,11],[-side,side]*4+[-side,side,0,0]),            # five groups
    ]
    for owners,offsets in layouts:
        b.setup(offsets,owners)
        for seed in range(40):
            data=bytearray(rng.getrandbits(8) for _ in range(SIZE))
            for t in range(12):struct.pack_into('>H',data,pan_at(t),rng.choice((0,0x100,0x1234,0x4000,0x6f00,0x7f00,0x7fff,rng.getrandbits(15))))
            assert b.publish(bytes(data))==oracle(data,offsets,owners),(owners,seed)
            cases+=1
    # Without SPREAD nothing moves (the C test checks the subscription).
    b.setup([0]*12);data=bytes(rng.getrandbits(8) for _ in range(SIZE))
    assert b.publish(data)==data
    print('PASS:',cases,'linked ColdFire publications: per-voice PAN offsets, clamps, M.MOD copy first, rest of the block unchanged')

if __name__=='__main__':main()
