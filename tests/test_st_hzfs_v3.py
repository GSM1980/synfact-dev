# SPDX-License-Identifier: GPL-2.0-or-later
"""HZFS catalogue version 3 (draft): 4 KiB units, runs, id reuse, migration.

Offline: the Python SDK against an in-memory device (test_st_storage.Device,
extended with the /hz4k/<unit> paths). Never MIDI, never an emulator. The
core does not read version 3 yet; this checks the SDK and the format only.
"""
from pathlib import Path
import sys
import tempfile
import unittest
import wave
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0,str(Path(__file__).resolve().parent))
from elekloader.sdk.syntakt import data_rpc as R,long_samples as H,sample_catalog as C
from test_st_storage import Device


class Device3(Device):
    """Device with byte-addressed /hz4k/<unit> reads (one window) and writes."""
    def __init__(self):
        super().__init__();self.unit_writes=[]
    def get(self,addr,n):
        out=bytearray()
        while len(out)<n:
            k,off=divmod(addr+len(out),R.WINDOW)
            out+=self.windows.get(k,bytes(R.WINDOW))[off:off+n-len(out)]
        return bytes(out)
    def put(self,addr,data):
        at=0
        while at<len(data):
            k,off=divmod(addr+at,R.WINDOW);w=bytearray(self.windows.get(k,bytes(R.WINDOW)))
            take=min(R.WINDOW-off,len(data)-at);w[off:off+take]=data[at:at+take]
            self.windows[k]=bytes(w);at+=take
    def call(self,kind,payload=b'',timeout=None):
        def ok(body=b''):return bytes((0,0,0,0,kind|128,1))+body
        if kind in (0x54,0x57):
            at=0 if kind==0x54 else 4;path=payload[at:payload.index(0,at)].decode()
            if path.startswith('/hz4k/'):
                self.calls.append(kind);u=R.unit_slot(path);job=self.next_job;self.next_job+=1
                if kind==0x54:
                    block=R.u32(payload,payload.index(0)+1);addr=u*R.UNIT
                    n=max(0,min(R.WINDOW,self.sectors*512-addr))
                    self.jobs[job]=dict(obj=R.object_pack(u,self.get(addr,n)),block=block,pos=0)
                    return ok(R.be32(job)+R.be32(block)+b'\0')
                self.jobs[job]=dict(u=u,total=R.u32(payload,0),obj=bytearray(),parts=[])
                return ok(R.be32(job))
        if kind==0x59 and 'u' in self.jobs.get(R.u32(payload,0),{}):
            self.calls.append(kind);job=R.u32(payload,0);j=self.jobs.pop(job)
            assert j['parts'][-1]==12 and len(j['obj'])==j['total']==R.u32(payload,4)
            body=R.object_unpack(bytes(j['obj']),j['u'])
            assert j['u']*R.UNIT+len(body)<=self.sectors*512
            self.put(j['u']*R.UNIT,body);self.unit_writes.append((j['u'],len(body)))
            return ok(R.be32(job)+R.be32(j['total']))
        return super().call(kind,payload,timeout)


def wav(path,frames,channels=1,value=0x1234):
    with wave.open(str(path),'wb') as f:
        f.setparams((channels,2,48000,0,'NONE','not compressed'))
        f.writeframes(b''.join((value+c).to_bytes(2,'little') for c in range(channels))*frames)
    return path


def fake(ident,first,units,runs=(),name=None):
    """A catalogue entry whose body takes exactly its units (no data)."""
    total=units+sum(n for _,n in runs);frames=max(0,((total-1)*C.UNIT+2-64)//2)
    return dict(id=ident,first=first,blocks=units,bytes=64+2*frames,frames=frames,crc=0,created=0,flags=0,
                name=name or f'f{ident}',folder=0,runs=[list(r) for r in runs])


class V3(unittest.TestCase):
    def setUp(self):
        self.dev=Device3();self.client=R.DataClient(self.dev,block=8192)
        self.store=H.Store(self.client,log=lambda *_:None)
        self.tmp=tempfile.TemporaryDirectory();self.dir=Path(self.tmp.name)
    def tearDown(self):self.tmp.cleanup()
    def v3_library(self,entries=(),next_id=None):
        """An empty card with a version 3 catalogue in both copies."""
        copies=self.store.ensure()
        index=C.Index(seq=1,windows=self.store.units(),version=3,entries=list(entries),
                      next_id=next_id or 1+max([e['id'] for e in entries],default=0))
        self.assertEqual(H.problems(index),[])
        for _ in range(2):
            self.store.commit(index,copies);index,copies=self.store.current()
        return index

    # ---------------------------------------------------------- format
    def test_pack_round_trip_with_runs_and_folders(self):
        index=C.Index(seq=7,windows=0xe9000,version=3,next_id=4,
                      entries=[fake(1,0x30100,3),fake(2,0x30200,2,[(0x30300,5),(0x30103,1)]),fake(3,0x30400,1)])
        ident=index.mkdir('Drums');index.entries[2]['folder']=ident
        raw=index.pack()
        self.assertEqual(len(raw),0x140+68*3+48*1+12*2)
        self.assertEqual((R.u32(raw,4),R.u32(raw,16),R.u32(raw,20),R.u32(raw,0x30)),(3,0x1000,0x30100,2))
        back=C.Index.unpack(raw)
        self.assertEqual(back.pack(),raw);self.assertEqual(back.entries[1]['runs'],[[0x30300,5],[0x30103,1]])
        self.assertEqual(H.problems(back),[])
        self.assertEqual(back.extents(back.entries[1]),[(0x30200,2),(0x30300,5),(0x30103,1)])
    def test_unpack_refuses_bad_runs_and_header(self):
        index=C.Index(seq=1,windows=0xe9000,version=3,next_id=3,
                      entries=[fake(1,0x30100,1,[(0x30200,1)]),fake(2,0x30300,1,[(0x30400,1)])])
        raw=bytearray(index.pack());runs=0x140+68*2
        def sealed(b):
            b=bytearray(b);b[32:36]=bytes(4);b[32:36]=R.be32(C.crc(bytes(b[:len(raw)])));return bytes(b)
        self.assertIsNotNone(C.Index.unpack(sealed(raw)))
        swapped=bytearray(raw);swapped[runs:runs+12],swapped[runs+12:runs+24]=raw[runs+12:runs+24],raw[runs:runs+12]
        self.assertIsNone(C.Index.unpack(sealed(swapped)))      # groups out of entry order
        unknown=bytearray(raw);unknown[runs:runs+4]=R.be32(9)
        self.assertIsNone(C.Index.unpack(sealed(unknown)))      # a run of no file
        reserved=bytearray(raw);reserved[0x34]=1
        self.assertIsNone(C.Index.unpack(sealed(reserved)))
        v2=bytearray(raw);v2[16:20]=R.be32(R.WINDOW)
        self.assertIsNone(C.Index.unpack(sealed(v2)))           # v3 with a window unit
    def test_problems(self):
        good=C.Index(seq=1,windows=0x31000,version=3,next_id=3,entries=[fake(1,0x30100,4),fake(2,0x30104,2)])
        self.assertEqual(H.problems(good),[])
        overlap=C.Index(seq=1,windows=0x31000,version=3,next_id=3,
                        entries=[fake(1,0x30100,4),fake(2,0x30200,1,[(0x30103,1)])])
        self.assertTrue(any('overlap' in p for p in H.problems(overlap)))
        many=C.Index(seq=1,windows=0x31000,version=3,next_id=2,
                     entries=[fake(1,0x30100,1,[(0x30102+2*i,1) for i in range(64)])])
        self.assertTrue(any('size fields' in p for p in H.problems(many)))     # 65 runs
        short=fake(1,0x30100,4);short['blocks']=2
        self.assertTrue(any('size fields' in p for p in H.problems(
            C.Index(seq=1,windows=0x31000,version=3,next_id=2,entries=[short]))))
        outside=C.Index(seq=1,windows=0x31000,version=3,next_id=2,entries=[fake(1,0x30000,1)])
        self.assertTrue(any('outside' in p for p in H.problems(outside)))
        missing=C.Index(seq=1,windows=0x31000,version=3,next_id=C.ID_MISSING,entries=[fake(C.ID_MISSING,0x30100,1)])
        self.assertTrue(any('id' in p for p in H.problems(missing)))
        exhausted=C.Index(seq=1,windows=0x31000,version=3,next_id=C.ID_MISSING,entries=[fake(0x7ffe,0x30100,1)])
        self.assertEqual(H.problems(exhausted),[])
        self.assertTrue(H.problems(C.Index(seq=1,windows=0x31000,version=3,next_id=0x8000)))

    # ---------------------------------------------------------- allocation
    def test_allocate_runs(self):
        # Holes of 2, 10 and 5 units, then the tail.
        index=C.Index(seq=1,windows=0x30140,version=3,next_id=4,
                      entries=[fake(1,0x30102,3),fake(2,0x3010f,1),fake(3,0x30115,0x2b)])
        self.assertEqual(H.allocate_runs(5,[index],index.windows),[(0x30105,5)])   # first that fits
        self.assertEqual(H.allocate_runs(12,[index],index.windows),[(0x30105,10),(0x30110,2)])  # largest first
        # The other copy's runs are kept.
        older=C.Index(seq=0,windows=index.windows,version=3,entries=[fake(9,0x30105,10)])
        self.assertEqual(H.allocate_runs(5,[index,older],index.windows),[(0x30110,5)])
        with self.assertRaisesRegex(ValueError,'no room'):H.allocate_runs(20,[index,older],index.windows)
        # A v2 copy beside it (mid-migration) counts in units: a window is 128.
        empty=C.Index(seq=1,windows=0x30200,version=3)
        v2=C.Index(seq=0,windows=0x700,version=2,entries=[dict(id=5,first=0x602,blocks=1)])
        self.assertEqual(H.allocate_runs(1,[empty,v2],empty.windows),[(0x30180,1)])
        with self.assertRaises(ValueError):list(H.free_extents([v2,empty],0x700,2))
    def test_too_fragmented(self):
        index=C.Index(seq=1,windows=0x30100+2*70,version=3,next_id=71,
                      entries=[fake(1+i,0x30100+2*i,1) for i in range(70)])
        self.assertEqual(len(H.allocate_runs(64,[index],index.windows)),64)
        with self.assertRaisesRegex(ValueError,'too fragmented'):H.allocate_runs(65,[index],index.windows)

    # ---------------------------------------------------------- device
    def test_put_get_small_and_stereo(self):
        self.v3_library()
        one=H.cmd_put(self.store,wav(self.dir/'hit.wav',20000))
        bytes_=64+2*20000
        self.assertEqual((one['first'],one['blocks'],one['runs']),(0x30100,C.units_bounds(bytes_)[1],[]))
        # The record area after the body reads blank.
        tail=self.dev.get(0x30100*C.UNIT+bytes_,one['blocks']*C.UNIT-bytes_)
        self.assertEqual(tail,bytes(len(tail)));self.assertGreaterEqual(len(tail),1024)
        two=H.cmd_put(self.store,wav(self.dir/'pad.wav',30000,2,0x0102),name='pad')
        self.assertEqual(two['first'],0x30100+one['blocks']);self.assertEqual(two['flags'],H.STEREO)
        H.cmd_get(self.store,'hit',self.dir/'hit-back.wav');H.cmd_get(self.store,'pad',self.dir/'pad-back.wav')
        self.assertEqual((self.dir/'hit-back.wav').read_bytes(),(self.dir/'hit.wav').read_bytes())
        self.assertEqual(H.cmd_fsck(self.store,True),[])
        self.assertTrue(all(u>=C.DATA_FIRST_UNIT for u,_ in self.dev.unit_writes))
        self.assertTrue(set(self.dev.calls)<=set(range(0x54,0x5a)))
    def test_put_in_pieces_reads_back(self):
        # Ten files with 3-unit holes between them; the rest of the card taken.
        units=self.store.units();entries=[];at=0x30100
        for i in range(10):entries.append(fake(1+i,at,4));at+=7
        entries.append(fake(11,at,units-at))
        self.v3_library(entries)
        e=H.cmd_put(self.store,wav(self.dir/'loop.wav',(20*C.UNIT-64-1024)//2),name='loop')
        index=self.store.current()[0];runs=index.extents(index.find('loop'))
        self.assertEqual(sum(n for _,n in runs),20);self.assertEqual(len(runs),7)
        self.assertEqual(runs,[(0x30104+7*i,3) for i in range(6)]+[(0x30104+7*6,2)])
        self.assertEqual(e['crc'],C.crc(H.sample_read(self.store,e,index)))
        H.cmd_get(self.store,'loop',self.dir/'loop-back.wav')
        self.assertEqual((self.dir/'loop-back.wav').read_bytes(),(self.dir/'loop.wav').read_bytes())
    def test_fragmented_put_changes_nothing(self):
        units=self.store.units();entries=[fake(1+i,0x30100+2*i,1) for i in range(70)]
        entries.append(fake(71,0x30100+140,units-0x30100-140))
        before=self.v3_library(entries).pack();writes=len(self.dev.unit_writes)
        with self.assertRaisesRegex(ValueError,'too fragmented'):
            H.cmd_put(self.store,wav(self.dir/'big.wav',(65*C.UNIT-64-1024)//2),name='big')
        self.assertEqual(self.store.current()[0].pack(),before);self.assertEqual(len(self.dev.unit_writes),writes)
    def test_id_reuse(self):
        index=self.v3_library([fake(1,0x30200,1),fake(2,0x30300,1)],next_id=0x7ffe)
        a=H.cmd_put(self.store,wav(self.dir/'a.wav',100),name='a')
        self.assertEqual(a['id'],0x7ffe);self.assertEqual(self.store.current()[0].next_id,C.ID_MISSING)
        # Exhausted: the lowest id no copy uses. Remove 2: the older copy still names it.
        H.cmd_rm(self.store,'2')
        b=H.cmd_put(self.store,wav(self.dir/'b.wav',100),name='b')
        self.assertEqual(b['id'],3)
        c=H.cmd_put(self.store,wav(self.dir/'c.wav',100),name='c')
        self.assertEqual(c['id'],2)                          # free in both copies now
        self.assertEqual(self.store.current()[0].next_id,C.ID_MISSING)
        self.assertEqual(H.cmd_fsck(self.store),[])

    # ---------------------------------------------------------- migration
    def test_migration_keeps_data_and_frees_windows(self):
        self.store.ensure()
        C.enable_folders(self.store,str(self.dir/'folders'),firmware_confirmed=True)
        old=self.store.current()[0];ident=old.mkdir('Kicks');self.store.commit(old,self.store.current()[1])
        files=[wav(self.dir/f's{i}.wav',5000*(i+1)) for i in range(3)]
        for i,f in enumerate(files):H.cmd_put(self.store,f,folder=ident if i==1 else 0)
        long=wav(self.dir/'long.wav',(R.WINDOW-64-200)//2)     # fills its window but for 200 bytes
        H.cmd_put(self.store,long)
        v2,copies=self.store.current()
        free_before=sum(n for _,n in H.free_extents(copies,v2.windows,2))
        with self.assertRaises(ValueError):C.enable_units(self.store,str(self.dir/'b0'),firmware_confirmed=False)
        new=C.enable_units(self.store,str(self.dir/'backup'),firmware_confirmed=True)
        index,copies=self.store.current()
        self.assertTrue(all(c.version==3 for c in copies));self.assertEqual(index.windows,self.store.units())
        self.assertTrue((self.dir/'backup'/'manifest.json').exists())
        for old_e,e in zip(v2.entries,index.entries):
            self.assertEqual((e['id'],e['crc'],e['name'],e['folder']),(old_e['id'],old_e['crc'],old_e['name'],old_e['folder']))
            self.assertEqual(e['first'],old_e['first']*128)
        last=index.find('long');self.assertEqual(last['blocks'],128)   # no room for a record: kept at 128
        self.assertEqual(index.folders,v2.folders)
        free_after=sum(n for _,n in H.free_extents(copies,index.windows,3))
        self.assertGreater(free_after,free_before*128)
        self.assertEqual(H.cmd_fsck(self.store,True),[])
        for f in files:
            H.cmd_get(self.store,f.stem,self.dir/(f.stem+'-back.wav'))
            self.assertEqual((self.dir/(f.stem+'-back.wav')).read_bytes(),f.read_bytes())
        # A new sample goes into the first freed tail, inside s0's old window.
        s0=index.find('s0');e=H.cmd_put(self.store,wav(self.dir/'new.wav',300),name='new')
        self.assertEqual(e['first'],s0['first']+s0['blocks'])
        # Running it again changes nothing.
        seq=self.store.current()[0].seq
        C.enable_units(self.store,str(self.dir/'again'),firmware_confirmed=True)
        self.assertEqual(self.store.current()[0].seq,seq);self.assertFalse((self.dir/'again').exists())
    def test_interrupted_migration_completes(self):
        self.store.ensure();H.cmd_put(self.store,wav(self.dir/'x.wav',4000))
        v1,copies=self.store.current()
        C.backup_metadata(copies,str(self.dir/'manual'),'test')
        self.store.commit(C.to_units(v1,self.store.units()),copies)      # one copy only: a cut
        index,copies=self.store.current()
        self.assertEqual(sorted(c.version for c in copies),[1,3])
        # Allocation in the mixed pair keeps the v1 copy's whole window.
        self.assertEqual(H.allocate_runs(200,copies,index.windows),[(0x30180,200)])
        C.enable_units(self.store,str(self.dir/'unused'),firmware_confirmed=True)
        self.assertTrue(all(c.version==3 for c in self.store.current()[1]))
        self.assertEqual(H.cmd_fsck(self.store,True),[])

    # ---------------------------------------------------------- transport
    def test_unit_paths_checked_before_any_request(self):
        self.assertEqual(R.unit_slot('/hz4k/196864'),0x30100);self.assertIsNone(R.unit_slot('/samples/9'))
        for path in ('/hz4k/0','/hz4k/0196864','/hz4k/x'):
            with self.assertRaises(ValueError):R.unit_slot(path)
        for path in ('/hz4k/196863','/hz4k/1048576'):
            with self.assertRaises(PermissionError):R.unit_slot(path)
        card=self.dev.sectors*512
        for path,body,capacity in [('/hz4k/196864',b'x',None),('/hz4k/196864',b'',card),
                                  (f'/hz4k/{card//R.UNIT-1}',bytes(2*R.UNIT),card),('/hz4k/196863',b'x',card)]:
            before=list(self.dev.calls)
            with self.assertRaises((ValueError,PermissionError)):self.client.write(path,body,card_bytes=capacity)
            self.assertEqual(self.dev.calls,before)
        with self.assertRaises(PermissionError):self.store.write_units(0x30100,b'x')   # not whole units

if __name__=='__main__':unittest.main()
