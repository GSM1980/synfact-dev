"""The idle native bridges, linked at run time, unlinked at startup and bind, in Unicorn (core 2.14.0).

The bridges of PUBLISH (0x400a4b56) and of both TYPE cursors (0x400a4c46,
0x400a4d0e) only replay their stock bytes while their operation byte of
core_native_interest is 0. Since core 2.12.3 the core writes the stock bytes
back at those sites while the byte is 0, and links the bridge again (jmp to
the bridge, nop) when it is nonzero. Since core 2.14.0 only startup
(core_native_initialize) and bind (core_modules_bind) write the stock bytes
back; host API 5 (core_native_interest_set) only links a bridge whose byte
became nonzero, and leaves an idle one linked: rewriting code at run time
refills the I-cache and drops its lock (a POLY mode switch clicked). The test
runs the linked core's own code and checks:
- the file still holds the linked bridges, as the linker installs them;
- after startup and bind, each site holds the bridge if its byte is nonzero,
  and mod.json's stock bytes if it is 0;
- after host API 5, a site whose byte is nonzero holds the bridge, and a site
  whose byte is 0 keeps what it held;
- no other byte around the sites changes, and core_event_publish runs only
  when a site changes (it invalidates the I-cache).
Usage: test_st_native_hooks_emu.py <core build folder>   (needs Unicorn)
"""
import json,struct,sys
from pathlib import Path
from unicorn import UC_HOOK_CODE
sys.path.insert(0,str(Path(__file__).resolve().parent))
from test_st_safe_boot_emu import Core
ROOT=Path(__file__).resolve().parent.parent
SITES={0x400a4b56:('core_native_publish',3),0x400a4c46:('core_native_type',4),0x400a4d0e:('core_native_src_type',4)}
LO,HI=0x400a4b40,0x400a4d40                     # every byte around the three sites
LIST=0x45f00000                                  # a native list of the test's own
F1,F2=0x45f01000,0x45f01100                      # subscribers (never called here)


def verify(folder):
    m=Core(folder);u=m.u;s=lambda name:m.sym['core:'+name]
    stock={int(p['addr'],16):bytes.fromhex(p['stock']) for p in json.loads((ROOT/'mods/core-st/mod.json').read_text())['sites']
           if p.get('addr') and int(p['addr'],16) in SITES}
    assert set(stock)==set(SITES),stock
    linked={a:b'\x4e\xf9'+struct.pack('>I',s(name))+b'\x4e\x71' for a,(name,_) in SITES.items()}
    image=bytearray(u.mem_read(LO,HI-LO))
    for a in SITES:assert image[a-LO:a-LO+8]==linked[a],('the file must hold the linked bridge',hex(a))
    publishes=[]
    u.hook_add(UC_HOOK_CODE,lambda uc,pc,n,_:publishes.append(pc),begin=s('core_event_publish'),end=s('core_event_publish'))
    interest=s('core_native_interest')

    def check(what,changes,state=None):
        """state: the expected links; None means 'exactly the nonzero bytes'."""
        b=bytes(u.mem_read(interest,24))
        if state is None:state=tuple(bool(b[op]) for name,op in SITES.values())
        for (name,op),on in zip(SITES.values(),state):assert on or not b[op],(what,'a wanted site must be linked',name)
        now=bytes(u.mem_read(LO,HI-LO));want=bytearray(image)
        for (a,(name,op)),on in zip(SITES.items(),state):want[a-LO:a-LO+8]=linked[a] if on else stock[a]
        assert now==bytes(want),(what,b.hex(),{hex(a):now[a-LO:a-LO+8].hex() for a in SITES})
        assert len(publishes)==changes,(what,'core_event_publish calls',len(publishes),'expected',changes)
        del publishes[:]
        return tuple(bool(b[op]) for name,op in SITES.values())

    def use(*fns):
        u.mem_write(LIST,struct.pack('>%dI'%(len(fns)+1),*fns,0));m.w(s('core_native_list'),LIST)

    cases=0
    # Startup with the core's own (empty) native list: nobody wants an operation.
    assert m.word(m.word(s('core_native_list')))==0,'the core subscribes no native operation itself'
    m.call('core_native_initialize');assert check('startup',1)==(False,False,False);cases+=1
    m.call('core_native_initialize');assert check('startup again',0)==(False,False,False);cases+=1
    # One subscriber narrowing itself (host API 5), every combination of the
    # two bytes: a site links when its byte turns nonzero and stays linked.
    use(F1)
    for mask,state,changes in (((1<<3),(True,False,False),1),
                               ((1<<3)|1,(True,False,False),0),          # bytes change, sites do not
                               ((1<<4),(True,True,True),1),             # PUBLISH idle, stays linked
                               ((1<<4)|(1<<24),(True,True,True),0),     # TYPE narrowed to track 0
                               ((1<<3)|(1<<4),(True,True,True),0),
                               (1,(True,True,True),0),
                               (0,(True,True,True),0),
                               (0xffffffff,(True,True,True),0)):
        m.call('core_native_interest_set',F1,mask);check(f'mask {mask:#x}',changes,state);cases+=1
    m.call('core_native_interest_set',F1,0);check('mask 0',0,(True,True,True));cases+=1
    # Startup writes the idle sites back to stock; then a byte turning nonzero
    # links only its own site, and turning 0 again leaves it linked.
    m.call('core_native_initialize');assert check('startup, idle',1)==(False,False,False);cases+=1
    m.call('core_native_interest_set',F1,1<<4);check('TYPE only',1,(False,True,True));cases+=1
    m.call('core_native_interest_set',F1,0);check('TYPE idle',0,(False,True,True));cases+=1
    m.call('core_native_initialize');assert check('startup, idle again',1)==(False,False,False);cases+=1
    # Bind: an unregistered subscriber wants every operation; the sites follow
    # the bytes bind publishes, in the same core_event_publish.
    use(F1,F2)
    assert m.call('core_modules_bind',0,0)==1;assert check('bind',1)==(True,True,True);cases+=1
    use(F1)
    assert m.call('core_modules_bind',0,0)==1;assert check('bind narrowed',1)==(False,False,False);cases+=1
    assert m.call('core_modules_bind',0,0)==1;assert check('bind again',1)==(False,False,False);cases+=1
    print(f'PASS: idle native bridges, {cases} cases: the file holds the linked bridges; startup and bind '
          'leave each site linked exactly while its byte is nonzero and stock otherwise; host API 5 links a '
          'wanted site and never unlinks one; no other byte changes, and publish runs only when a site changes')


if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit(__doc__)
    verify(Path(sys.argv[1]))
