# SPDX-License-Identifier: GPL-2.0-or-later
"""Long samples in the core's HZFS v1 high-zone storage.

python -m elekloader.sdk.syntakt.long_samples ls
python -m elekloader.sdk.syntakt.long_samples put pad.wav --yes-write-device   # stereo stays stereo (core 1.8)
python -m elekloader.sdk.syntakt.long_samples put pad.wav --mono --yes-write-device
python -m elekloader.sdk.syntakt.long_samples put lead_wt1024.wav --yes-write-device  # a wavetable (core 2.8)
python -m elekloader.sdk.syntakt.long_samples put serum.wav --wavetable --yes-write-device
python -m elekloader.sdk.syntakt.long_samples get pad --out pad-back.wav
python -m elekloader.sdk.syntakt.long_samples rm pad --yes-write-device
python -m elekloader.sdk.syntakt.long_samples stock short.wav --slot 64 --yes-write-device
python -m elekloader.sdk.syntakt.long_samples units-enable --backup /abs/dir --confirm-firmware --yes-write-device

Requires python-rtmidi for live commands. Importing this module never opens MIDI.
"""
import argparse
import array
from pathlib import Path
import struct
import sys
import time
from .data_rpc import DataClient, MidiTransport, WINDOW, UNIT, RAW_FIRST as RAW_FIRST_N, be32, u32
from .mods_object import crc

HZ_FIRST_K=0x600
INDEX_K=(0x600,0x601)
DATA_FIRST_K=0x602
MAGIC,VERSION=b'HZFS',1
HEAD,MAP_SLOTS,ENTRY=0x40,64,0x40
MAP_OFF=HEAD
CRC_OFF=0x20
ENTRIES_OFF=0x140
MAX_ENTRIES=(WINDOW-ENTRIES_OFF)//ENTRY
RATE=48000
SAMP_HEADER=64

# ------------------------------------------------------------------ index
from .sample_catalog import (Index, logical_length, enable_folders, enable_units, units_bounds,
                             DATA_FIRST_UNIT, UNITS_PER_WINDOW, MAX_UNITS, MAX_RUNS, ID_MISSING)
from . import wavetable


def problems(index):
    """Consistency checks of one index -> list of messages (empty = consistent)."""
    out, spans, names, ids = index.metadata_problems(), [], set(), set()
    v3 = index.version == 3
    last, id_end = (MAX_UNITS, ID_MISSING) if v3 else (0x2000, 0xffffffff)
    if not (0<index.seq<=0xffffffff and index.data_first<index.windows<=last and 0<index.next_id<=id_end):
        out.append('invalid catalogue sequence/capacity/next id')
    for e in index.entries:
        runs = index.extents(e)
        for lo, length in runs:
            hi = lo + length
            if not (index.data_first <= lo < hi <= index.windows):
                out.append(f"{e['name']}: blocks {lo:#x}..{hi:#x} outside the data area")
            spans.append((lo, hi, e['name']))
        total = sum(length for _, length in runs)
        if v3:
            fewest, most = units_bounds(e['bytes'])
            fits = fewest <= total <= most and len(runs) <= MAX_RUNS
        else:
            fits = e['blocks'] == -(-e['bytes'] // WINDOW)
        if not fits or e['bytes'] != SAMP_HEADER + 2 * e['frames']:
            out.append(f"{e['name']}: size fields inconsistent")
        if e.get('flags', 0) & STEREO and e['frames'] & 1:
            out.append(f"{e['name']}: stereo with an odd sample count")
        if e.get('flags', 0) & 3 == wavetable.WAVETABLE and not wavetable.waves(e['flags'], e['frames']):
            out.append(f"{e['name']}: wavetable flag on {e['frames']} samples, not 1 to "
                       f"{wavetable.MAX_WAVES} waves of {wavetable.FRAMES}; read as mono")
        if (e.get('folder',0),e['name']) in names or e['id'] in ids:
            out.append(f"{e['name']}: duplicate name or id")
        names.add((e.get('folder',0),e['name']))
        ids.add(e['id'])
        exhausted = v3 and index.next_id == ID_MISSING
        if not e['name'] or not e['id'] or (e['id'] >= index.next_id and not exhausted) or (v3 and e['id'] >= ID_MISSING):
            out.append(f"{e['name']}: id {e['id']} >= next_id {index.next_id}")
    spans.sort()
    for (a_lo, a_hi, a), (b_lo, b_hi, b) in zip(spans, spans[1:]):
        if b_lo < a_hi:
            out.append(f'{a} and {b} overlap')
    for slot, eid in enumerate(index.slot_map):
        if eid and eid not in ids:
            out.append(f'slot {65 + slot} -> missing id {eid}')
    return out


def used_in(index, version):
    """index.used() in the unit of a catalogue of `version` (a v1/v2 window is
    128 units; a v3 copy beside a v1/v2 one exists only during migration)."""
    if index.version == 3 and version != 3:
        raise ValueError('a version 3 copy beside an older newest copy')
    scale = UNITS_PER_WINDOW if version == 3 and index.version != 3 else 1
    return [(lo * scale, hi * scale) for lo, hi in index.used()]


def free_extents(indexes, windows, version=1):
    """Yield (start, length) free in every valid catalogue copy, in the unit of
    a version `version` catalogue (blocks for 1/2, 4 KiB units for 3)."""
    at = DATA_FIRST_UNIT if version == 3 else DATA_FIRST_K
    for lo, hi in sorted({span for index in indexes if index for span in used_in(index, version)}):
        if at >= windows:
            break
        end = min(lo, windows)
        if end > at:
            yield at, end - at
        at = max(at, hi)
    if windows > at:
        yield at, windows - at


def allocate(blocks, indexes, windows):
    """First fit over blocks free in EVERY given index copy."""
    free = 0
    for start, length in free_extents(indexes, windows):
        if length >= blocks:
            return start
        free += length
    raise ValueError(f'no {blocks} contiguous free blocks ({blocks * WINDOW / 2**20:.1f} MiB); '
                     f'free total {free * WINDOW / 2**20:.1f} MiB')


def allocate_runs(units, indexes, windows):
    """Version 3: up to MAX_RUNS runs, (first, units), free in EVERY given copy.
    The first hole that holds the whole file; else the largest holes first."""
    holes = list(free_extents(indexes, windows, 3))
    for start, length in holes:
        if length >= units:
            return [(start, units)]
    runs, need = [], units
    for start, length in sorted(holes, key=lambda h: (-h[1], h[0])):
        take = min(length, need)
        runs.append((start, take))
        need -= take
        if not need:
            break
    if need:
        raise ValueError(f'no room for {units * UNIT / 2**20:.2f} MiB; '
                         f'free total {sum(h[1] for h in holes) * UNIT / 2**20:.1f} MiB')
    if len(runs) > MAX_RUNS:
        raise ValueError(f'free space is too fragmented ({len(runs)} pieces, at most {MAX_RUNS}): '
                         'compact high memory first')
    return runs


def next_file_id(index, copies):
    """Version 3: next id while it is below 7fff, then the lowest id no valid
    copy uses. Versions 1/2: next id. -> (id, next id after it)."""
    if index.version != 3 or index.next_id < ID_MISSING:
        if index.next_id >= (ID_MISSING if index.version == 3 else 0xffffffff):
            raise ValueError('catalogue full/exhausted')
        return index.next_id, index.next_id + 1
    taken = {e['id'] for c in copies if c for e in c.entries}
    for ident in range(1, ID_MISSING):
        if ident not in taken:
            return ident, ID_MISSING
    raise ValueError('every sample id is in use')


def free_blocks(index, windows):
    return windows - index.data_first - sum(hi - lo for lo, hi in index.used())


def largest_hole(index, windows):
    k, best = index.data_first, 0
    for lo, hi in sorted(index.used()):
        best, k = max(best, lo - k), max(k, hi)
    return max(best, windows - k)


# ------------------------------------------------------------------ audio
STEREO=1  # catalogue entry flag (core 1.8): interleaved L, R; frames counts samples


def read_wav(path):
    """-> (rate, mono samples as floats in [-1, 1)). PCM 8/16/24/32 bit, float 32, extensible."""
    rate, channels = read_wav_channels(path)
    if len(channels) == 1:
        return rate, channels[0]
    return rate, [sum(frame) / len(channels) for frame in zip(*channels)]


def read_wav_channels(path):
    """-> (rate, one list of floats in [-1, 1) per channel)."""
    data = Path(path).read_bytes()
    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise ValueError(f'{path}: not a RIFF/WAVE file')
    fmt = pcm = None
    pos = 12
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], int.from_bytes(data[pos + 4:pos + 8], 'little')
        if pos+8+size>len(data):raise ValueError('truncated WAV chunk')
        body = data[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            fmt = body
        elif cid == b'data':
            pcm = body
        pos += 8 + size + (size & 1)
    if fmt is None or pcm is None or len(fmt)<16:
        raise ValueError(f'{path}: missing fmt or data chunk')
    tag, channels, rate = struct.unpack_from('<HHI', fmt, 0)
    bits = struct.unpack_from('<H', fmt, 14)[0]
    if tag == 0xFFFE:
        if len(fmt)<40:raise ValueError('truncated extensible WAV format')
        tag = struct.unpack_from('<H', fmt, 24)[0]
    if not 1<=channels<=32 or not 1<=rate<=768000 or bits not in (8,16,24,32):
        raise ValueError('invalid WAV rate/channels/width')
    width = bits // 8
    if len(pcm)%(width*channels):raise ValueError('partial WAV audio frame')
    usable = len(pcm)
    pcm = pcm[:usable]
    if tag == 1 and bits == 16:
        values, scale = array.array('h', pcm), 32768.0
    elif tag == 1 and bits == 32:
        values, scale = array.array('i', pcm), 2147483648.0
    elif tag == 3 and bits == 32:
        values, scale = array.array('f', pcm), 1.0
    elif tag == 1 and bits == 8:
        values, scale = [b - 128 for b in pcm], 128.0
    elif tag == 1 and bits == 24:
        values = [int.from_bytes(pcm[i:i + 3], 'little', signed=True) for i in range(0, len(pcm), 3)]
        scale = 8388608.0
    else:
        raise ValueError(f'{path}: unsupported WAV format tag {tag} / {bits} bit')
    if sys.byteorder != 'little' and isinstance(values, array.array):
        values.byteswap()
    return rate, [[v / scale for v in values[c::channels]] for c in range(channels)]


def resample(samples, rate, progress=None):
    """4-point Hermite interpolation to 48 kHz (no anti-alias filter: downsampling from
    above 48 kHz can alias; prepare such files at 48 kHz for best quality).
    progress(done, total) is called every 65536 output samples."""
    if rate == RATE or not samples:
        return samples
    step, n = rate / RATE, len(samples)
    out_len = int(n * RATE / rate)
    s = samples
    out = []
    for i in range(out_len):
        if progress and not i & 0xffff:
            progress(i, out_len)
        x = i * step
        j = int(x)
        t = x - j
        y0, y1 = s[j - 1] if j else s[0], s[j]
        y2 = s[j + 1] if j + 1 < n else s[-1]
        y3 = s[j + 2] if j + 2 < n else s[-1]
        c1 = 0.5 * (y2 - y0)
        c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3
        c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2)
        out.append(((c3 * t + c2) * t + c1) * t + y1)
    if progress:
        progress(out_len, out_len)
    return out

class Progress:
    """One status line on stderr per phase: percent, size, speed, time left.

    On a terminal the line is rewritten in place (at most 10 times a second);
    otherwise a line is printed every 5 seconds and at the end of each phase.
    Call it as progress(phase, done, total, unit); unit 'B' is bytes."""
    def __init__(self, stream=None):
        self.stream = stream or sys.stderr
        self.tty = hasattr(self.stream, 'isatty') and self.stream.isatty()
        self.phase, self.width = None, 0

    @staticmethod
    def amount(n, unit):
        if unit != 'B':
            return f'{n / 1e6:.1f} M' if n >= 1e6 else f'{n / 1e3:.0f} k' if n >= 1e3 else f'{n:.0f}'
        return f'{n / 2**20:.2f} MiB' if n >= 2**20 else f'{n / 2**10:.0f} KiB'

    def __call__(self, phase, done, total, unit='B'):
        now = time.monotonic()
        if phase != self.phase:
            self.end()
            self.phase, self.start, self.last = phase, now, 0.0
        finished = done >= total
        if not finished and now - self.last < (0.1 if self.tty else 5.0):
            return
        self.last = now
        elapsed = now - self.start
        text = f'{phase}: {100 * done / total if total else 100:5.1f}%  {self.amount(done, unit)} / {self.amount(total, unit)}'
        if elapsed > 0.5 and done:
            rate = done / elapsed
            text += f'  {self.amount(rate, unit)}/s'
            text += f'  {(total - done) / rate:4.0f} s left' if not finished else f'  {elapsed:.0f} s'
        if self.tty:
            self.stream.write('\r' + text.ljust(self.width))
            self.width = len(text)
        else:
            self.stream.write(text + '\n')
        self.stream.flush()
        if finished:
            self.end()

    def end(self):
        if self.phase is not None and self.tty:
            self.stream.write('\n')
            self.stream.flush()
        self.phase, self.width = None, 0


def to_pcm16be(samples):
    values = array.array('h', (max(-32768, min(32767, round(v * 32768.0))) for v in samples))
    if sys.byteorder == 'little':
        values.byteswap()
    return values.tobytes()


def interleave(left_be, right_be):
    """Two PCM16BE channels of equal length -> L, R, L, R ... (core 1.8 stereo body)."""
    if len(left_be) != len(right_be) or len(left_be) & 1:
        raise ValueError('stereo channels differ in length')
    out = bytearray(2 * len(left_be))
    out[0::4], out[1::4] = left_be[0::2], left_be[1::2]
    out[2::4], out[3::4] = right_be[0::2], right_be[1::2]
    return bytes(out)


def samp_body(pcm_be, name):
    if len(pcm_be)&1:raise ValueError('partial PCM16 frame')
    frames = len(pcm_be) // 2
    header = bytearray(SAMP_HEADER)
    header[0:4] = b'SAMP'
    struct.pack_into('>I', header, 8, frames)
    header[12:28] = name.encode('cp1252', 'replace')[:16].ljust(16, b'\0')
    return bytes(header) + pcm_be, frames


def write_wav(path, pcm_be, channels=1):
    values = array.array('h', pcm_be)
    if sys.byteorder == 'little':
        values.byteswap()
    data = values.tobytes()
    head = (b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVE' + b'fmt ' + struct.pack('<IHHIIHH', 16, 1, channels, RATE,
            RATE * 2 * channels, 2 * channels, 16) + b'data' + struct.pack('<I', len(data)))
    Path(path).write_bytes(head + data)


class Store:
    """HZFS catalogue transactions over bounded native Data windows.

    No persistent cache: every command rereads both indices. No stock slots,
    projects or /mods are used by this class. Files are published after readback.
    """
    def __init__(self,client,log=print,progress=None):
        """progress: a Progress (or any progress(phase, done, total)); None is silent."""
        self.client,self.log,self.progress=client,log,progress
        self.windows=self.card_bytes=None
    def report(self,phase,base=0,total=None):
        """A Data RPC progress callback for one phase, offset by base bytes."""
        if not self.progress:return None
        return lambda done,size:self.progress(phase,base+done,total if total else size)
    def window(self,k,phase=None,base=0,total=None):
        if not HZ_FIRST_K<=k<0x2000:raise PermissionError('not a high-zone window')
        return self.client.read(f'/samples/{RAW_FIRST_N+k}',progress=self.report(phase,base,total) if phase else None)
    def capacity(self):
        if self.windows is None:
            def size(k):return self.client.read(f'/samples/{RAW_FIRST_N+k}',header_only=True)
            if size(HZ_FIRST_K)!=WINDOW:raise RuntimeError('high-zone core/card unavailable')
            lo,hi=HZ_FIRST_K,0x2000
            while hi-lo>1:
                mid=(lo+hi)//2
                if size(mid):lo=mid
                else:hi=mid
            last=size(lo)
            if not 0<last<=WINDOW or last%512:raise RuntimeError('invalid card geometry')
            self.card_bytes=lo*WINDOW+last
            # HZFS deliberately uses complete windows only.
            self.windows=self.card_bytes//WINDOW
            if self.windows<=DATA_FIRST_K:raise RuntimeError('no high-zone sample space')
        return self.windows
    def units(self):
        """Version 3 capacity: complete 4 KiB units, below 4 GiB."""
        self.capacity()
        return min(self.card_bytes//UNIT,MAX_UNITS)
    def capacity_of(self,index):return self.units() if index.version==3 else self.capacity()
    def read_runs(self,runs,length,phase='Reading sample'):
        """Version 3: `length` bytes from runs of units, one window a read."""
        units=self.units();out=bytearray();total=sum(n for _,n in runs)*UNIT
        if not 0<length<=total or any(not DATA_FIRST_UNIT<=u<u+n<=units for u,n in runs):
            raise ValueError('file read outside high-zone data')
        for u,n in runs:
            end=u+n
            while u<end and len(out)<length:
                take=min(end-u,UNITS_PER_WINDOW)*UNIT
                chunk=self.client.read(f'/hz4k/{u}',progress=self.report(phase,len(out),total) if phase else None)
                if len(chunk)<take:raise RuntimeError('short storage read')
                out.extend(chunk[:min(take,length-len(out))]);u+=take//UNIT
        return bytes(out)
    def write_units(self,first,body,phase=None):
        self.capacity()
        if first<DATA_FIRST_UNIT or not body or len(body)%UNIT or first+len(body)//UNIT>self.units():
            raise PermissionError('write outside high-zone data units')
        self.client.write(f'/hz4k/{first}',body,card_bytes=self.card_bytes,
                          progress=self.report(phase) if phase else None)
    def read_blocks(self,first,count,length,phase='Reading sample'):
        self.capacity()
        if first<DATA_FIRST_K or first+count>self.windows or not 0<length<=count*WINDOW:
            raise ValueError('file read outside high-zone data')
        out=bytearray()
        for k in range(first,first+count):
            # Each window's object is 43 bytes larger than its data: close enough.
            chunk=self.window(k,phase,len(out),count*WINDOW)
            if len(chunk)!=WINDOW:raise RuntimeError('short storage window')
            out.extend(chunk[:min(WINDOW,length-len(out))])
        return bytes(out)
    def write_at(self,k,body,phase=None):
        self.capacity()
        if k<HZ_FIRST_K or not body or k*WINDOW+len(body)>self.windows*WINDOW:
            raise PermissionError('write outside complete high-zone windows')
        self.client.write(f'/samples/{RAW_FIRST_N+k}',body,card_bytes=self.card_bytes,
                          progress=self.report(phase) if phase else None)
    def read_index_copies(self):
        capacity=self.capacity();copies=[];raws=[]
        for i,k in enumerate(INDEX_K):
            raw=self.window(k,f'Reading catalogue {i+1}/2')
            if len(raw)!=WINDOW:raise RuntimeError('short catalogue read')
            index=Index.unpack(raw)
            if index is None and raw[:4]==MAGIC:
                length=u32(raw,36)
                if ENTRIES_OFF<=length<=WINDOW and crc(raw[:CRC_OFF]+bytes(4)+raw[CRC_OFF+4:length])==u32(raw,CRC_OFF):
                    raise RuntimeError('CRC-valid catalogue has an unsupported or inconsistent header')
            if index and (problems(index) or index.windows>self.capacity_of(index)):
                raise RuntimeError('CRC-valid catalogue contains inconsistent entries')
            copies.append(index);raws.append(raw)
        if all(copies) and copies[0].seq==copies[1].seq and copies[0].pack()!=copies[1].pack():
            raise RuntimeError('conflicting catalogues with equal sequence')
        return copies,raws
    def ensure(self):
        """Create an empty catalogue if the zone is blank. Returns both copies as
        read, so a caller need not read the two 512 KiB windows again."""
        copies,raws=self.read_index_copies()
        if any(copies):return copies
        if any(any(b not in (0,255) for b in raw) for raw in raws):
            raise RuntimeError('unknown/corrupt catalogue: automatic formatting refused')
        index=Index(seq=1,windows=self.capacity());body=index.pack()
        for k in INDEX_K:
            self.write_at(k,body)
            if self.window(k)[:len(body)]!=body:raise RuntimeError('initial catalogue readback differs')
        self.log('HZFS created in empty high-zone storage')
        return self.read_index_copies()[0]
    def current(self,copies=None):
        if copies is None:copies,_=self.read_index_copies()
        valid=[i for i in copies if i]
        if not valid:raise RuntimeError('no valid HZFS catalogue')
        return max(valid,key=lambda c:c.seq),copies
    def commit(self,index,copies):
        """Publish index into the older copy (the next sequence), read back."""
        seqs=[c.seq if c else 0 for c in copies]
        if max(seqs)==0xffffffff:raise ValueError('catalogue sequence exhausted')
        target=0 if seqs[0]<=seqs[1] else 1
        index.seq=max(seqs)+1
        if problems(index):raise ValueError(f'inconsistent catalogue: {problems(index)}')
        body=index.pack();self.write_at(INDEX_K[target],body,'Saving catalogue')
        back=self.window(INDEX_K[target],'Checking catalogue')
        if back[:len(body)]!=body or Index.unpack(back) is None:raise RuntimeError('catalogue commit readback differs')


def cmd_ls(store):
    index,copies=store.current()
    store.log(f'HZFS sequence {index.seq}: {len(index.entries)} samples')
    for e in index.entries:store.log(f"{e['id']:5}  {e['name']:<32} {seconds(e):9.3f} s {kind(e)} {e['bytes']/2**20:8.2f} MiB")
    # Safe allocation includes extents still referenced by the other catalogue.
    holes=[length for _,length in free_extents(copies,index.windows,index.version)]
    free,largest=sum(holes),max(holes,default=0)
    store.log(f'Allocatable {free*index.unit/2**20:.1f} MiB; largest hole {largest*index.unit/2**20:.1f} MiB')
    return index

def wav_body(path,name,mono=False,progress=None):
    """-> (SAMP body, flags). A two-channel WAV is stored stereo (interleaved
    L, R; flag STEREO) unless its channels are identical after conversion, or
    mono is asked for; other channel counts are mixed to mono.
    progress(phase, done, total, unit): the conversion to 48 kHz, in samples."""
    def converting(label):
        if not progress:return None
        return lambda done,total:progress(label,done,total,'samples')
    if not name or '\0' in name or len(name.encode('utf-8'))>32:raise ValueError('name must be 1..32 UTF-8 bytes')
    rate,channels=read_wav_channels(path)
    if len(channels)==2 and not mono:
        left,right=(to_pcm16be(resample(c,rate,converting(f'Converting {side} to 48 kHz')))
                    for side,c in zip('LR',channels))
        if left!=right:return samp_body(interleave(left,right),name)[0],STEREO
        return samp_body(left,name)[0],0
    samples=channels[0] if len(channels)==1 else [sum(frame)/len(channels) for frame in zip(*channels)]
    return samp_body(to_pcm16be(resample(samples,rate,converting('Converting to 48 kHz'))),name)[0],0

def wavetable_body(path,name=None):
    """-> (name, SAMP body, notes): the canonical wavetable of a WAV (core 2.8;
    wavetable.py). The name defaults to the file's, without its _wt suffix."""
    _,channels=read_wav_channels(path)
    stored,pcm,notes=wavetable.convert(channels,Path(path).stem)
    name=name or stored
    if not name or '\0' in name or len(name.encode('utf-8'))>32:raise ValueError('name must be 1..32 UTF-8 bytes')
    return name,samp_body(pcm,name)[0],notes

def wavetable_folder(index):
    """The root folder for wavetables, created in this index when absent."""
    for d in index.folders:
        if d['parent']==0 and d['name']==wavetable.FOLDER:return d['id']
    if not index.has_folders:raise ValueError('Enable folders first: wavetables go in the folder '+wavetable.FOLDER)
    return index.mkdir(wavetable.FOLDER)

def cmd_put(store,wav,name=None,folder=0,mono=False,table=None):
    """table: store a wavetable; None means when the name ends in _wt<size>.
    A wavetable goes in the root folder `wavetables` unless folder is given."""
    if table is None:table=wavetable.has_suffix(Path(wav).stem)
    store.log(f'Reading {Path(wav).name}')
    if table:
        name,body,notes=wavetable_body(wav,name);flags=wavetable.WAVETABLE
        for note in notes:store.log(note)
        store.log(f"wavetable, {wavetable.waves(flags,u32(body,8))} waves, {len(body)/2**20:.2f} MiB to send")
    else:
        name=name or Path(wav).stem
        body,flags=wav_body(wav,name,mono,store.progress)
        store.log(f"{(len(body)-SAMP_HEADER)/(2*(2 if flags&STEREO else 1))/RATE:.3f} s "
                  f"{'stereo' if flags&STEREO else 'mono'}, {len(body)/2**20:.2f} MiB to send")
    index,copies=store.current(store.ensure())
    if len(index.entries)>=MAX_ENTRIES or index.seq==0xffffffff:
        raise ValueError('catalogue full/exhausted')
    ident,next_id=next_file_id(index,copies)
    if table and not folder:folder=wavetable_folder(index)
    index.folder(folder)
    if folder and not index.has_folders:raise ValueError('Enable folders first')
    if any(e['name']==name and e.get('folder',0)==folder for e in index.entries):raise ValueError('sample name already exists')
    e=dict(id=ident,bytes=len(body),frames=u32(body,8),crc=crc(body),created=int(time.time()),flags=flags,name=name)
    if index.version==3:
        units=units_bounds(len(body))[1];runs=allocate_runs(units,copies,index.windows)
        logical_length(3,len(index.entries)+1,len(index.folders),index.run_count()+len(runs)-1)
        # The body, then zeros to the last unit: the WAV1 record area reads blank.
        data=body+bytes(units*UNIT-len(body));at=0
        for first,n in runs:
            store.write_units(first,data[at:at+n*UNIT],'Writing sample');at+=n*UNIT
        if store.read_runs(runs,len(data),'Verifying sample')!=data:
            raise RuntimeError('sample readback differs; catalogue unchanged')
        e.update(first=runs[0][0],blocks=runs[0][1],runs=[list(r) for r in runs[1:]])
    else:
        logical_length(index.version,len(index.entries)+1,len(index.folders))
        blocks=(len(body)+WINDOW-1)//WINDOW;first=allocate(blocks,copies,index.windows)
        store.write_at(first,body,'Writing sample')
        if store.read_blocks(first,blocks,len(body),'Verifying sample')!=body:
            raise RuntimeError('sample readback differs; catalogue unchanged')
        e.update(first=first,blocks=blocks)
    if index.has_folders:e['folder']=folder
    index.entries.append(e);index.next_id=next_id;store.commit(index,copies)
    store.log(f"Stored {name}: "+(f"wavetable, folder {index.path(folder)}" if table else
              f"{seconds(e):.3f} s{' stereo' if flags&STEREO else ''}")+f", id {e['id']}")
    return e

def channels(e):
    return 2 if e.get('flags',0)&STEREO and not e['frames']&1 else 1


def kind(e):
    """'st' stereo, 'wt' canonical wavetable (core 2.8), '  ' mono."""
    if channels(e)==2:return 'st'
    return 'wt' if wavetable.waves(e.get('flags',0),e['frames']) else '  '


def seconds(e):
    return e['frames']/channels(e)/RATE


def sample_read(store,e,index=None):
    if index is not None and index.version==3:body=store.read_runs(index.extents(e),e['bytes'])
    else:body=store.read_blocks(e['first'],e['blocks'],e['bytes'])
    if body[:4]!=b'SAMP' or u32(body,8)!=e['frames'] or crc(body)!=e['crc']:
        raise RuntimeError('sample CRC/header differs from catalogue')
    return body

def cmd_get(store,key,out,raw=False):
    if Path(out).exists():raise ValueError('output already exists')
    index,_=store.current();body=sample_read(store,index.find(key),index)
    e=index.find(key);count=wavetable.waves(e.get('flags',0),e['frames'])
    if raw:Path(out).write_bytes(body)
    elif count:write_wav(out,wavetable.level0(body[SAMP_HEADER:],count))   # its 2048-sample waves
    else:write_wav(out,body[SAMP_HEADER:],channels(e))
    return body

def cmd_rm(store,key):
    index,copies=store.current();e=index.find(key);index.entries.remove(e)
    index.slot_map=[0 if i==e['id'] else i for i in index.slot_map];store.commit(index,copies)
    store.log(f"Removed {e['name']}; PCM is left in place until its blocks can be reused")

def cmd_fsck(store,deep=False):
    index,copies=store.current();issues=[]
    for i,c in enumerate(copies):
        if c is None:issues.append(f'Catalogue {"AB"[i]} invalid; using the other copy')
    if deep:
        for e in index.entries:
            try:sample_read(store,e,index)
            except RuntimeError as exc:issues.append(f"{e['name']}: {exc}")
    for message in issues or ['HZFS consistent']:store.log(message)
    return issues

def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',default='Syntakt');p.add_argument('--block',type=int,default=2048)
    sub=p.add_subparsers(dest='cmd',required=True)
    sub.add_parser('ls');sub.add_parser('init')
    check=sub.add_parser('fsck');check.add_argument('--deep',action='store_true')
    get=sub.add_parser('get');get.add_argument('key');get.add_argument('--out',required=True);get.add_argument('--raw',action='store_true')
    put=sub.add_parser('put');put.add_argument('wav');put.add_argument('--name');put.add_argument('--folder',type=int,default=0)
    put.add_argument('--mono',action='store_true',help='mix a stereo WAV to mono (default: keep it stereo)')
    put.add_argument('--wavetable',action='store_true',default=None,help='store a wavetable (implied by a name ending in _wt<size>)')
    rm=sub.add_parser('rm');rm.add_argument('key')
    stock=sub.add_parser('stock');stock.add_argument('wav');stock.add_argument('--slot',type=int,required=True,choices=range(1,65));stock.add_argument('--name')
    for command in (put,rm,stock,sub.choices['init']):command.add_argument('--yes-write-device',action='store_true')
    migrate=sub.add_parser('folders-enable');migrate.add_argument('--backup',required=True);migrate.add_argument('--confirm-firmware',action='store_true')
    units=sub.add_parser('units-enable',help='migrate the catalogue to version 3 (4 KiB units); metadata only')
    units.add_argument('--backup',required=True);units.add_argument('--confirm-firmware',action='store_true')
    mkdir=sub.add_parser('mkdir');mkdir.add_argument('name');mkdir.add_argument('--parent',type=int,default=0)
    move=sub.add_parser('move');move.add_argument('ids',nargs='+',type=int);move.add_argument('--folder',type=int,required=True)
    rmdir=sub.add_parser('rmdir');rmdir.add_argument('id',type=int)
    for command in (migrate,units,mkdir,move,rmdir):command.add_argument('--yes-write-device',action='store_true')
    args=p.parse_args(argv)
    if args.cmd in ('put','rm','stock','init','folders-enable','units-enable','mkdir','move','rmdir') and not args.yes_write_device:
        p.error('this command writes eMMC; pass --yes-write-device')
    stock_body=None
    if args.cmd=='stock':
        from .data_rpc import crop_stock
        original=wav_body(args.wav,args.name or Path(args.wav).stem,mono=True)[0];stock_body=crop_stock(original)  # stock slots are mono
        print(f'Stock slot {args.slot}: {u32(stock_body,8)/RATE:.3f} s'+(' (cropped to 5 s)' if len(original)!=len(stock_body) else ''))
    transport=MidiTransport(args.port)
    try:
        client=DataClient(transport,block=args.block);store=Store(client,progress=Progress())
        if args.cmd=='stock':
            path=f'/samples/{args.slot}';client.write(path,stock_body)
            if client.read(path)!=stock_body:raise RuntimeError('stock sample readback differs')
        elif args.cmd=='ls':cmd_ls(store)
        elif args.cmd=='init':store.ensure()
        elif args.cmd=='put':cmd_put(store,args.wav,args.name,args.folder,args.mono,args.wavetable)
        elif args.cmd=='folders-enable':enable_folders(store,args.backup,firmware_confirmed=args.confirm_firmware)
        elif args.cmd=='units-enable':enable_units(store,args.backup,firmware_confirmed=args.confirm_firmware)
        elif args.cmd in ('mkdir','move','rmdir'):
            index,copies=store.current()
            if args.cmd=='mkdir':print(index.mkdir(args.name,args.parent))
            elif args.cmd=='move':index.move_samples(args.ids,args.folder)
            else:index.rmdir(args.id)
            store.commit(index,copies)
        elif args.cmd=='get':cmd_get(store,args.key,args.out,args.raw)
        elif args.cmd=='rm':cmd_rm(store,args.key)
        elif args.cmd=='fsck':return int(bool(cmd_fsck(store,args.deep)))
        return 0
    finally:transport.close()

if __name__=='__main__':sys.exit(main())


