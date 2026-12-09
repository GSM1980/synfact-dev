"""ARP steady blocks (1.11.2): two banks, the same random changes, every block compared.

Runs the real linked arp_frame of two banks (before/after) in the analog
fixture over long runs of consecutive blocks. On random blocks the same change
reaches both: tempo (in and out of range), pattern, Kit, transport, held keys,
MODE/SPEED/RANGE/LEN root locks, MIDI-owned tracks, a new sequence root or a
jump in time. After each block the complete ARP state, queued templates,
pools, emitted notes and native note effects must be equal. Root locks are
written directly, as NOTE_ACCEPT (arp_native) writes them; arp_native
advances the steady epoch first, so the fixture does too. Uses the OS 1.42
addresses of tempo (402d7360), pattern (43bd8430), Kit (43bd843c), transport
(43bd83bc) and the held-note sets (455406e0). No device I/O; instructions are
not cycles: the cycle measurement is in docs/ARP-MAIN-PERFORMANCE.md.

    python tools/bench_st_arp_steady.py --core <core>/main.bin --before <main bank.smz4> --after <bank.smz4> [--seeds 4]
"""
import argparse
import json
import random
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tests'), str(ROOT / 'tools')]
from test_st_arp_analog_emu import AnalogMachine
from test_st_arp_generator_emu import W, KIT, SEQ
from bench_st_arp_main import snapshot


def bump(m):
    # Root locks change only in arp_native (NOTE_ACCEPT), which advances the
    # steady epoch first; this fixture writes them directly.
    if 'arp_steady' in m.sym:
        m.w(m.sym['arp_steady'], (m.word(m.sym['arp_steady']) + 1) & 0xffffffff)


def held(m, t, notes):
    data = bytearray(0x420); mask = [0] * 4; base = 0x455406e0 + t * 0x2e18
    for i, note in enumerate(notes):
        mask[note >> 5] |= 1 << (note & 31)
        struct.pack_into('>II', data, 16 + note * 8, 0, base + 16 + notes[i - 1] * 8 if i else 0)
    struct.pack_into('>4I', data, 0, *mask)
    if notes:
        struct.pack_into('>I', data, 0x410, base + 16 + notes[-1] * 8)
    m.u.mem_write(base, bytes(data))


def steady_random(core, before, after, seed, kind, count, blocks=1500):
    import random
    rnd = random.Random(seed)
    machines = [AnalogMachine(core, p) for p in (before, after)]
    speeds = [rnd.choice((12, 15, 16, 17, 9)) for _ in range(count)]
    lengths = [rnd.choice((0, 10800000, 2400000)) for _ in range(count)]
    for m in machines:
        for t in range(count):
            assert m.configure(track=t, mode=1 + t % 4, range_=t % 7)
            m.u.mem_write(W + 0x101, bytes([speeds[t]]))
            assert m.call('arp_experiment_configure', t, W + 0x100)
            if kind == 'live':
                for note in (48 + t, 52 + t, 55 + t):
                    m.key(note, track=t)
            else:
                m.event(note=48 + t, length=lengths[t], track=t)
    begin, tempo, fast = 0, 14400, [0, 0]
    log = []
    for k in range(blocks):
        r = rnd.random() * 3; what = None
        if r < 0.04: what = ('tempo', rnd.choice((7200, 9000, 14400, 20000, 36000, 3600)))
        elif r < 0.05: what = ('tempo_bad', rnd.choice((3599, 36001)))
        elif r < 0.06: what = ('pattern', None)
        elif r < 0.07: what = ('kit', None)
        elif r < 0.08: what = ('transport', None)
        elif r < 0.11 and kind == 'live': what = ('keys', rnd.randrange(count) if count else 0)
        elif r < 0.13: what = ('lock', rnd.randrange(count) if count else 0)
        elif r < 0.16 and kind != 'live': what = ('root', rnd.randrange(count) if count else 0)
        elif r < 0.17: what = ('midi', None)
        elif r < 0.18: what = ('jump', None)
        log.append(what)
        for m in machines:
            if what and count:
                w, v = what
                if w in ('tempo', 'tempo_bad'): m.w(0x402d7360, v)
                elif w == 'pattern': m.w(0x43bd8430, SEQ + 0x22000 * random.Random(k * 7919 + seed).choice((0, 1)))
                elif w == 'kit': m.w(0x43bd843c, KIT + 0x30000 * random.Random(k * 7919 + seed).choice((0, 1)))
                elif w == 'transport': m.w(0x43bd83bc, random.Random(k * 7919 + seed).choice((1, 2)))
                elif w == 'keys':
                    rr = random.Random(k * 7919 + seed); n = rr.choice(((), (48 + v,), (48 + v, 55 + v), (48 + v, 52 + v, 55 + v), (60,)))
                    held(m, v, list(n))
                elif w == 'lock':
                    rr = random.Random(k * 7919 + seed)
                    at = m.track_address('arp_root_lock', v)
                    m.u.mem_write(at, struct.pack('>I8H', rr.choice((0, 1, 2, 4, 8, 3, 15)), rr.choice((0, 1, 2, 4)),
                                                  rr.choice((0, 9, 17, 3)), rr.randrange(7), rr.randrange(128), 0, 0, 0, 0))
                    bump(m)
                elif w == 'root':
                    m.event(note=48 + v + random.Random(k * 7919 + seed).randrange(5), length=random.Random(k * 7919 + seed).choice((0, 10800000, 1200000)), track=v, when=begin)
                elif w == 'midi': m.u.mem_write(KIT + 0x1550, random.Random(k * 7919 + seed).choice((bytes([0, 0]), bytes([0, 1]), bytes([15, 255]))))
                elif w == 'jump': pass
        if what and what[0] == 'jump':
            begin += 900000
        if what and what[0] in ('tempo', 'tempo_bad'):
            tempo = what[1]
        for i, m in enumerate(machines):
            m.w(0x800046ec, begin & 0xffffffff)
            m.count = 0
            m.call('arp_frame')
            if i == 1:
                fast[0] += m.count < 60
                fast[1] += 1
            m.drain(begin, begin + 2 * max(tempo, 1))
        a, b = snapshot(machines[0]), snapshot(machines[1])
        assert a == b, (seed, kind, count, k, what)
        begin += 2 * (tempo if 3600 <= tempo <= 36000 else 14400)
    notes = len(machines[0].log)
    return dict(seed=seed, kind=kind, tracks=count, blocks=blocks, notes=notes, fast=round(fast[0] / fast[1], 3),
                changes=sum(1 for w in log if w))



def main():
    p = argparse.ArgumentParser(description=__doc__)
    for n in ('core', 'before', 'after'):
        p.add_argument('--' + n, type=Path, required=True)
    p.add_argument('--seeds', type=int, default=4)
    p.add_argument('--out', type=Path)
    a = p.parse_args()
    rows = []
    for seed in range(a.seeds):
        for kind in ('sequence', 'live'):
            for count in (1, 3, 12):
                row = steady_random(a.core, a.before, a.after, seed, kind, count)
                rows.append(row)
                print(row, flush=True)
    if a.out:
        a.out.write_text(json.dumps(dict(ok=True, runs=rows, device_access=False), indent=1))
    print('PASS: %d runs, %d blocks, every block equal; %d notes' % (
        len(rows), sum(r['blocks'] for r in rows), sum(r['notes'] for r in rows)))


if __name__ == '__main__':
    main()
