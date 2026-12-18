"""Read the 128-step prototype's event log (/seq128-log, prototype 0.26) from
the unit and print it, oldest first.

A diagnostic for the user to run; it only reads. Run from the repository root:

    python tools/probes/seq128-proto-st/read_log.py [--port Syntakt] [--out log.bin]

Each line: the entry's number, what it is, and its values. Slots are shown
1..128 as on the unit (the file keeps them 0..127).
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from elekloader.sdk.syntakt.data_rpc import DataClient, MidiTransport, be32, object_unpack, u32  # noqa: E402

ID_LOG = 0x53130000
MAGIC = 0x5331324C
N = 128
QUERIES = {40: 'saved', 41: 'loaded', 27: 'new project', 42: 'manager'}
WORKERS = {0x4005a788: 'copy', 0x4005a7aa: 'paste', 0x4005a7d0: 'clear',
           0x4005a828: 'clear many', 0x4005a8a2: 'delete many'}
PENDING = {1: 'save', 2: 'new project', 3: 'load'}


def read_raw(client, path, ident):
    """DataClient.read without its path list: this object is the module's own."""
    rx = client.call(0x54, path.encode('ascii') + b'\0' + be32(client.block) + b'\0')
    job = u32(rx, 6)
    out, seq, expected = bytearray(), 0, None
    try:
        while expected is None or len(out) < expected:
            rx = client.call(0x55, be32(job) + be32(seq))
            seq += 1
            size = u32(rx, 23)
            out.extend(rx[27:27 + size])
            if expected is None and len(out) >= 31:
                expected = 43 + u32(out, 25)
            if rx[18] and (expected is None or len(out) < expected):
                raise RuntimeError('truncated Data object')
    finally:
        client.call(0x56, be32(job))
    return object_unpack(bytes(out), ident)


def slot(n):
    return 'none' if n == 0xFFFFFFFF else str(n + 1)


def describe(tag, a, b, x, y, z):
    if tag == 1:
        name = QUERIES.get(a, str(a))
        busy = ' (store busy: later)' if b & 1 else ''
        inside = ' (inside a guard)' if b >> 8 else ''
        if a == 40:
            return f'event {name}: slot {slot(x)} result {y}{busy}{inside}'
        if a == 41:
            return f'event {name}: slot {slot(x)}{busy}{inside}'
        if a == 42:
            return f'event {name}: {WORKERS.get(x, hex(x))} result {y & 255}{busy}{inside}'
        return f'event {name}{busy}{inside}'
    if tag == 2:
        return f'save into slot {slot(a)}: store {b}, image {x:08x}, saved image {y:08x}, base slot {slot(z)}'
    if tag == 3:
        return f'  saved pattern {a + 1}: print {x:08x}, {y} bytes at {z}'
    if tag == 4:
        return f'save end slot {slot(a)}: error {b}, file seq {x}, saves {y}, base slot {slot(z)}'
    if tag == 5:
        if b & 0x100:
            return f'  file of slot {slot(a)}: seq {x}, {y} patterns, {z} bytes'
        return f'load slot {slot(a)}: store {b}, image {x:08x}, load image {y:08x}'
    if tag == 6:
        rec = 'record ok' if b & 1 else 'RECORD UNREADABLE'
        match = 'print matches' if b & 2 else 'PRINT DIFFERS'
        return f'  pattern {a + 1}: {rec}, {match} (file {x:08x}, now {y:08x}), {z} bytes'
    if tag == 7:
        return f'load end slot {slot(a)}: error {b}, loads {x}, dropped {y}, base slot {slot(z)}'
    if tag == 8:
        return f'project encoded into {x:08x} (head {y:08x}; mirror encodes so far {z})'
    if tag == 9:
        return f'new project: store {b}, base slot was {slot(x)}'
    if tag == 10:
        return f'pending {PENDING.get(a, a)} done now: slot {slot(x)}'
    if tag == 11:
        return f'drop file of slot {slot(a)}: store {b}, blocks {x}, base slot {slot(y)}'
    if tag == 12:
        return f'copy file slot {slot(a)} -> slot {slot(b)}: store {x}, base slot {slot(y)}'
    if tag == 13:
        if a:
            return f'slot read into {x:08x}: prints taken (pattern 1 {y:08x}, pattern 9 {z:08x})'
        return f'slot read into {x:08x}: NOT A PROJECT CONTAINER, no prints'
    if tag == 14:
        part = 'info' if b == 0xFFFF else f'part {b}'
        if x == 0xFFFFFFFF:
            return f'import route slot {slot(a)} {part}: REFUSED (store {y}, busy {z})'
        return (f'import route slot {slot(a)} {part}: block/had {x}, open {y & 1} done {(y >> 1) & 1} '
                f'import slot {slot(y >> 8)}, bytes {z & 0xFFFF} capacity {z >> 16}')
    if tag == 15:
        what = {0: 'ok', 1: 'COMMIT FAILED', 8: 'REFUSED: store busy', 9: 'REFUSED: no import open for it'}.get(y, y)
        return f'import written slot {slot(a)} part {b}: {x} bytes -> {what} ({z:08x})'
    if tag == 16:
        why = {0: 'committed', 1: 'header length', 2: 'header unreadable', 3: 'header invalid',
               4: 'too many parts', 5: 'a part missing or of the wrong length', 6: 'a record invalid',
               7: 'catalog write failed'}.get(a, a)
        return f'import commit: {why} ({b} {x:08x} {y:08x} {z:08x})'
    if tag == 17:
        if b:
            return f'adopt: slot {slot(a)} takes orphan {x}\'s file (its project, moved or swapped)'
        return f'adopt: slot {slot(a)} takes a copy of slot {slot(x)}\'s file (its project, moved or copied)'
    if tag == 18:
        if a == 1:
            return f'orphan: slot {slot(b)}\'s own file kept as orphan {x} (seq {y}, {z} blocks)'
        if a == 2:
            return f'orphan {b} dropped (seq {x}, {y} blocks): room'
        if a == 9:
            return f'catalog upgraded to version 3 (seq {x})'
    return f'tag {tag}: {a} {b} {x:08x} {y:08x} {z:08x}'


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--port', default='Syntakt')
    p.add_argument('--out', help='also keep the raw log in this file')
    p.add_argument('--file', help='print a raw log kept before, without the unit')
    a = p.parse_args(argv)
    if a.file:
        body = Path(a.file).read_bytes()
    else:
        transport = MidiTransport(a.port)
        try:
            body = read_raw(DataClient(transport), '/seq128-log', ID_LOG)
        finally:
            transport.close()
        if a.out:
            Path(a.out).write_bytes(body)
    magic, version, size, count, mirror = struct.unpack_from('>5I', body)
    if magic != MAGIC or version != 1 or size != len(body):
        raise SystemExit('not a 128-step log (is prototype 0.26 or later installed?)')
    print(f'{count} entries since start ({min(count, N)} kept); mirror encodes {mirror}')
    for i in range(max(0, count - N), count):
        tag, ea, eb, x, y, z = struct.unpack_from('>BBHIII', body, 32 + 16 * (i % N))
        print(f'{i:5d} {describe(tag, ea, eb, x, y, z)}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
