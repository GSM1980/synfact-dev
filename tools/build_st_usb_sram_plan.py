#!/usr/bin/env python3
"""Plan which stock audio code the core's USB SRAM lender copies.

While the USB driver is USB MIDI, core 2.15.0 copies per-block stock audio
code into the USB buffer window 0x80008000..0x8000c100 (mods/core-st/usb-sram.c).
This tool chooses that code from an emulator profile and writes
mods/core-st/usb-sram-plan.h: the pieces to copy, the fixups that keep their
control flow right where it now runs, the jump stubs and the stock call sites
redirected into the copy.

A piece is a run of stock instructions copied byte for byte. Its PC-relative
branches, calls and code addresses are rewritten in place (same length):
- a target in a piece gets the copy's displacement;
- any other target goes through a stub, `jmp abs.l target`, near the piece
  (an 8-bit branch reaches 127 bytes), or in the window's stub area;
- a piece that can fall through ends with a stub to the next DDR instruction.
A jump table and all its cases stay in one piece, so their offsets hold.
Pieces never contain instructions that set SR to a constant below level 5.

Only stock call sites whose code ran at interrupt level 5 or more in every
profile run are redirected; the core's own operands are listed in its sources
(core_usb_refs_*). Everything else keeps running the DDR original.

Inputs come from analog-emu with tools/stock-profile/analog-emu-usb-sram.patch,
running the core and a full bank (the procedure is in mods/core-st/README.md):
  --profile  XPROF_OUT of an XPROF_CACHE run without the I-cache lock (iline)
  --xb       XPROF_OUT of an XPROF_XB run (executed halfwords)
  --edges    XPROF_EDGES of runs in history mode (control transfers, levels)
  --patched  XPROF_DUMP of MAIN 40000400 as it runs: the core's and the bank's
             patches (no piece boundary may cut one)
  --code     XPROF_DUMP of the bank (44000000) and the core (46000000), to tell
             their returns from their jumps

A piece the copy is only entered by from DDR code saves nothing, so pieces are
chosen for the misses of the entries that reach the copy: stock call sites the
lender redirects, operands the core lists, other chosen pieces.
--gap names the cold bytes a piece may carry between hot runs; with several,
the plan with the best modelled value is kept. Measure the result: the model
ranks gaps loosely (core 2.15.0 ships --gap 32: 8 and 32 measured the same,
32 with fewer pieces).
The stock image is read from the official OS 1.42 file (--stock or
$SYNTAKT_STOCK); nothing from it is written except addresses, opcode words
the runtime checks, and new displacements.
"""
import argparse
import bisect
import collections
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader import formats  # noqa: E402
from elekloader.isa import coldfire as cf  # noqa: E402

BASE = 0x40000400
WIN, WIN_END = 0x80008000, 0x8000c100
STUB = 6
GAP = 8                 # cold bytes a piece may carry between two hot runs
BLOCKS_PER_PROFILE = 2250


def native_sites():
    """The core rewrites these 8-byte sites at run time (modules.c); the
    lender mirrors the writes, so no fixup may sit inside one."""
    import re
    text = (ROOT / 'mods/core-st/modules.c').read_text()
    body = text.split('native_hooks[]={', 1)[1].split('};', 1)[0]
    return [int(x, 16) for x in re.findall(r'\{0x([0-9a-f]{8})u,\{', body)]


NATIVE_SITES = native_sites()


def core_targets():
    """Stock addresses the core jumps to through an operand it lists for the
    lender (core_usb_refs_*): `.Lur` labels and OUTPUT_SUM's two targets."""
    import re
    out = set()
    for f in sorted((ROOT / 'mods/core-st').glob('*.s')):
        text = f.read_text()
        out.update(int(x, 16) for x in re.findall(r'\.Lur\d+:\s+\S+\s+#?(0x4[0-9a-f]{7})', text))
        for args in re.findall(r'^\s+OUTPUT_SUM\s+(.*)$', text, re.M):
            out.update(int(x, 16) for x in args.split(',')[2:4])
    return out


CORE_TARGETS = core_targets()


def core_sites():
    """[start, end) of every site in the core's mod.json."""
    import json
    mod = json.loads((ROOT / 'mods/core-st/mod.json').read_text())
    return [(int(x['addr'], 16), int(x['addr'], 16) + max(2, len(x.get('stock', '')) // 2))
            for x in mod.get('sites', [])]


def s8(v):
    return ((v & 0xff) ^ 0x80) - 0x80


def s16(v):
    return ((v & 0xffff) ^ 0x8000) - 0x8000


class Image:
    def __init__(self, data, base=BASE):
        self.data = data
        self.base = base
        self.end = base + len(data)
        self.rd = cf.reader(data, base)
        self.cache = {}

    def w16(self, a):
        i = a - self.base
        return self.data[i] << 8 | self.data[i + 1]

    def w32(self, a):
        return self.w16(a) << 16 | self.w16(a + 2)

    def dec(self, a):
        d = self.cache.get(a)
        if d is None:
            d = self.cache[a] = cf.decode(self.rd(a), a)
        return d


def load_profile(path):
    il = {}
    for line in open(path):
        f = line.split()
        if f and f[0] == 'iline':
            il[int(f[1], 16)] = int(f[2])
    return il


def load_xb(path):
    xb = {}
    for line in open(path):
        f = line.split()
        if f and f[0] == 'xline':
            xb[int(f[1], 16)] = int(f[2], 16)
    return xb


def load_edges(paths):
    edges, ipl = collections.Counter(), {}
    for p in paths:
        for line in open(p):
            f = line.split()
            if not f:
                continue
            if f[0] == 'edge':
                edges[(int(f[1], 16), int(f[2], 16))] += int(f[3])
            elif f[0] == 'ipl':
                l, v = int(f[1], 16), int(f[2])
                ipl[l] = min(ipl.get(l, 7), v)
    return edges, ipl


def pcrel_field(img, pc, d):
    """-> (offset of the 16-bit d16 field, target) of a one-EA (d16,PC) insn."""
    w = img.w16(pc)
    if (w & 0x3f) == 0x3a and d.length == 4:      # EA in bits 5-0, mode 7 reg 2
        return 2, pc + 2 + s16(img.w16(pc + 2))
    return None, None


def index_pcrel(img, pc, d):
    """(d8,PC,Xi) in bits 5-0 -> its base address (pc+2+d8), else None."""
    w = img.w16(pc)
    if (w & 0x3f) == 0x3b and d.length == 4:
        return pc + 2 + s8(img.w16(pc + 2))
    return None


def table_extent(img, base, executed):
    """A switch table of 16-bit offsets from `base` -> (end, case targets)."""
    tg, i, lo = [], 0, None
    while (lo is None or base + 2 * i < lo) and (base + 2 * i) not in executed:
        t = base + s16(img.w16(base + 2 * i))
        if t & 1 or t <= base + 2 * i or t > base + 0x800:
            break
        tg.append(t)
        lo = t if lo is None else min(lo, t)
        i += 1
    return (base + 2 * i, tg) if tg else None


ABS_OPS = (0x4ef9, 0x4eb9, 0x4879, 0x2ebc, 0x2f3c)


def patches(stock, patched):
    """Byte ranges [s, e) where the running image differs from the stock one."""
    out, i, n = [], 0, min(len(stock), len(patched))
    while i < n:
        if stock[i] == patched[i]:
            i += 1
            continue
        j = i
        while j < n and any(j + k < n and stock[j + k] != patched[j + k] for k in range(3)):
            j += 1
        out.append((BASE + i, BASE + j))
        i = j
    return out


def fnv(data):
    h = 0x811c9dc5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xffffffff
    return h


EDGE = 6        # bytes each side of a piece boundary the lender hashes


class Plan:
    def __init__(self, img, il, xb, edges, ipl, budget, patched=None):
        self.img, self.il, self.xb, self.edges, self.ipl = img, il, xb, edges, ipl
        self.budget = budget
        self.executed = {(l << 4) + 2 * b for l, m in xb.items() for b in range(8)
                         if m >> b & 1 and BASE <= (l << 4) < img.end}
        self.notes = []
        self.code = []
        self.frozen = []
        # Code the core and a full bank patch in DDR: pieces may carry a
        # patch whole when it is an absolute jump or an absolute operand,
        # and no piece boundary comes within EDGE bytes of one.
        self.diffs = patches(img.data, patched) if patched else []
        self.unsafe_diffs = [(s, e) for s, e in self.diffs if not self.safe_patch(s, e, patched)]
        # the core's native hook sites change at run time: no boundary near them
        # A jump the core itself writes at a site of its mod.json is part of
        # the image this core runs: a boundary may touch it, and the hashes
        # include it. Bank patches and native sites (rewritten at run time)
        # keep boundaries away.
        sites = core_sites()
        frozen = []
        for s_, e_ in self.diffs:
            if (s_, e_) not in self.unsafe_diffs and any(a < e_ and s_ < b for a, b in sites) \
                    and not any(n < e_ and s_ < n + 8 for n in NATIVE_SITES):
                frozen.append((s_, e_))
        # the hashes leave out the core's own sites: their jump targets move
        # with every core build
        self.frozen = sorted(set(frozen) | set(sites))
        self.diffs = sorted([d for d in self.diffs if d not in frozen] + [(a, a + 8) for a in NATIVE_SITES])

    def hash_window(self, b):
        """(before, after): the bytes around boundary b the lender hashes,
        up to EDGE each side, stopping at a core site."""
        lo, hi = b - EDGE, b + EDGE
        for s, e in self.frozen:
            if s < b and e > lo:
                lo = max(lo, e)
            if e > b and s < hi:
                hi = min(hi, s)
        return max(0, b - lo), max(0, hi - b)

    def safe_patch(self, s, e, patched):
        def pw(a):
            i = a - BASE
            return patched[i] << 8 | patched[i + 1]
        p = s & ~1
        if pw(p) in (0x4ef9, 0x4eb9) or (p >= BASE + 2 and pw(p - 2) in (0x4ef9, 0x4eb9) and e <= p + 4):
            return True
        for q in (p - 2, p - 4):
            w = self.img.w16(q)
            if (w in ABS_OPS or (w & 0xf1ff) in (0x41f9, 0x203c)) and q + 2 <= s and e <= q + 6:
                return True
        return False

    def near_patch(self, b):
        return any(s < b + EDGE and b - EDGE < e for s, e in self.diffs)

    def respect_patches(self, a, e, items):
        """Split [a, e) around unsafe patches and move its ends away from any
        patch -> list of spans (instruction boundaries)."""
        starts = [pc for pc, d in items if isinstance(d, cf.Insn)] + [e]
        cuts = []
        for s, t in self.unsafe_diffs:
            if s < e and a < t:
                cuts.append((s, t))
        spans, lo = [], a
        for s, t in sorted(cuts):
            hi = max([b for b in starts if b <= s - EDGE and b >= lo] or [lo])
            if hi > lo:
                spans.append((lo, hi))
            nxt = [b for b in starts if b >= t + EDGE]
            lo = nxt[0] if nxt else e
        if lo < e:
            spans.append((lo, e))
        out = []
        for lo, hi in spans:
            while lo < hi and self.near_patch(lo):
                nxt = [b for b in starts if b > lo]
                lo = nxt[0] if nxt else hi
            while hi > lo and self.near_patch(hi):
                prv = [b for b in starts if b < hi]
                hi = prv[-1] if prv else lo
            if hi > lo:
                out.append((lo, hi))
        return out

    def ex(self, h):
        return h in self.executed

    # -- pieces ---------------------------------------------------------
    def runs(self):
        hs = sorted(self.executed)
        out, i = [], 0
        while i < len(hs):
            j = i
            while j + 1 < len(hs) and hs[j + 1] == hs[j] + 2:
                j += 1
            out.append([hs[i], hs[j] + 2])
            i = j + 1
        return out

    def decode_span(self, a, e):
        """Linear decode of [a, e) -> (items, end, ok); a jump table is an
        item ('table', base, end, targets) and decoding resumes after it."""
        img, items, pc = self.img, [], a
        while pc < e:
            d = img.dec(pc)
            if d.flags & (cf.ILLEGAL | cf.LINEF | cf.FPU):
                return items, pc, False
            items.append((pc, d))
            base = index_pcrel(img, pc, d)
            if base is not None and d.op == 'jmp':
                te = table_extent(img, base, self.executed)
                if te is None or base != pc + d.length:
                    return items, pc, False
                end, tg = te
                items.append((base, ('table', end, tg)))
                pc = end
                e = max(e, max(tg) + 2)
                continue
            pc += d.length
            if d.flow in (cf.F_BRA, cf.F_JMP, cf.F_RTS, cf.F_RTE) and pc < e and pc not in self.executed:
                # padding between functions (zero, nop, illegal words) is
                # copied but never decoded
                q = pc
                while q < e and q not in self.executed and img.w16(q) in (0x0000, 0x4e71, 0x4afc):
                    q += 2
                if q < e and q in self.executed and q > pc:
                    pc = q
        return items, pc, True

    def candidates(self):
        rr = []
        for a, e in self.runs():
            if rr and a - rr[-1][1] <= GAP:
                rr[-1][1] = e
            else:
                rr.append([a, e])
        # a jump table pulls its cases into its piece: merge until stable
        out = []
        for a, e in rr:
            items, end, ok = self.decode_span(a, e)
            if out and a < out[-1][1]:
                pa, pe, pitems, pok = out.pop()
                items, end, ok = self.decode_span(pa, max(pe, end))
                a = pa
            out.append([a, max(end, e), items, ok])
        good = []
        for a, e, items, ok in out:
            if not ok:
                self.notes.append('skip %08x: undecodable' % a)
                continue
            for sa, se in self.respect_patches(a, e, items):
                sitems, end, sok = self.decode_span(sa, se)
                if not sok or end != se:
                    self.notes.append('skip %08x: undecodable after a patch cut' % sa)
                    continue
                bad = self.unsafe(sitems)
                if bad:
                    self.notes.append('skip %08x: %s' % (sa, bad))
                    continue
                good.append((sa, se, sitems))
        return good

    def unsafe(self, items):
        img = self.img
        for pc, d in items:
            if not isinstance(d, cf.Insn):
                continue
            if d.op == 'move_to_sr' and d.extra != -1 and (d.extra >> 8 & 7) < 5:
                return 'sets SR level %d at %08x' % (d.extra >> 8 & 7, pc)
            if d.op in ('stop', 'halt', 'strldsr', 'trap', 'movec'):
                return '%s at %08x' % (d.op, pc)
            if d.flags & cf.PCREL:
                base = index_pcrel(img, pc, d)
                if base is not None:
                    continue            # tables: checked when placed
                off, t = pcrel_field(img, pc, d)
                if off is None:
                    return 'unhandled PC-relative %s at %08x' % (d.op, pc)
                if d.op not in ('jsr', 'jmp', 'lea'):
                    return 'PC-relative data %s at %08x' % (d.op, pc)
        return None

    def value(self, spans):
        """Misses per profile of lines whose executed code all lies in spans."""
        starts = [s for s, e in spans]

        def inside(h):
            i = bisect.bisect_right(starts, h) - 1
            return i >= 0 and spans[i][0] <= h < spans[i][1]
        v = 0
        lines = set()
        for s, e in spans:
            lines.update(range(s >> 4, (e + 15) >> 4))
        for l in lines:
            if all(not self.ex(h) or inside(h) for h in range((l << 4), (l << 4) + 16, 2)):
                v += self.il.get(l, 0)
        return v

    def audio(self, a, e):
        """Code of [a, e) runs at audio level, or is called from code that does."""
        if any(self.ipl.get(l, 0) >= 5 for l in range(a >> 4, (e + 15) >> 4) if l in self.ipl):
            return True
        return any(a <= t < e and self.ipl.get(f >> 4, 0) >= 5 for f, t in self.edge_list)

    # -- where each piece's copy is entered --------------------------------
    def entries(self, cands):
        """For candidate k: the transfers into it from outside it, as
        (source candidate or -1, kind, count). kind 1: the copy can be entered
        (a stock call site the lender redirects, a listed core operand);
        0: DDR keeps running (any other stock code, the bank, other core code);
        2: from another candidate, whose own mode decides."""
        src = [c[0] for c in cands]

        def cand_of(t):
            i = bisect.bisect_right(src, t) - 1
            return i if i >= 0 and cands[i][0] <= t < cands[i][1] else -1
        into = collections.defaultdict(list)
        for (f, t), n in self.edges.items():
            k = cand_of(t)
            if k < 0 or not self.transfer(f):
                continue
            j = cand_of(f)
            if j == k:
                continue
            if j >= 0:
                into[k].append((j, 2, n))
            elif BASE <= f < self.img.end:
                d = self.img.dec(f)
                root = d.length == 6 and self.img.w16(f) in (0x4eb9, 0x4ef9) and self.ipl.get(f >> 4, 0) >= 5
                into[k].append((-1, int(root), n))
            elif 0x46000000 <= f < 0x47000000:
                into[k].append((-1, int(t in CORE_TARGETS), n))
            else:
                into[k].append((-1, 0, n))
        return into

    def modes(self, chosen, into):
        """Share of each chosen candidate's entries that land in the copy."""
        s = {k: 1.0 for k in chosen}
        for _ in range(30):
            ch = 0.0
            for k in chosen:
                tot = sram = 0.0
                for j, kind, n in into.get(k, ()):
                    tot += n
                    if kind == 1:
                        sram += n
                    elif kind == 2 and j in s:
                        sram += n * s[j]
                v = sram / tot if tot else 0.0
                ch = max(ch, abs(v - s[k]))
                s[k] = v
            if ch < 1e-4:
                break
        return s

    def flow_select(self, cands):
        """Choose candidates for the misses they save where the copy really
        runs: start from the densest, then add what brings the most entries
        into the copy and drop what the copy is never entered by."""
        self.edge_list = list(self.edges)
        cands = [c for c in cands if self.audio(c[0], c[1])]
        into = self.entries(cands)
        val = [self.value([(a, e)]) for a, e, _ in cands]
        size = [e - a + STUB for a, e, _ in cands]

        def total(ch):
            m = self.modes(ch, into)
            return sum(val[k] * m[k] for k in ch), m
        order = sorted(range(len(cands)), key=lambda k: -val[k] / size[k])
        chosen, used = set(), 0
        for k in order:
            if val[k] and used + size[k] <= self.budget:
                chosen.add(k)
                used += size[k]
        best, m = total(chosen)
        for _ in range(400):
            # feeders: unchosen candidates with transfers into chosen ones
            gain = collections.Counter()
            for k in chosen:
                if m[k] > 0.98:
                    continue
                for j, kind, n in into.get(k, ()):
                    if kind == 2 and j not in chosen:
                        gain[j] += n * val[k] / max(1, sum(x[2] for x in into[k]))
            for k in range(len(cands)):
                if k not in chosen and val[k]:
                    gain[k] += val[k] * 0.5
            tried = False
            for j, g in sorted(gain.items(), key=lambda x: -x[1] / size[x[0]])[:12]:
                new = set(chosen) | {j}
                over = sum(size[k] for k in new) - self.budget
                if over > 0:
                    mm = self.modes(new, into)
                    for k in sorted(new - {j}, key=lambda k: val[k] * mm[k] / size[k]):
                        if over <= 0:
                            break
                        new.discard(k)
                        over -= size[k]
                t, mm = total(new)
                if t > best * 1.0005:
                    chosen, best, m, tried = new, t, mm, True
                    break
            if not tried:
                break
        # nothing enters a copy that is never entered: give its bytes back
        chosen = {k for k in chosen if m[k] > 0.02}
        self.flow_value = sum(val[k] * m[k] for k in chosen)
        self.flow_modes = {cands[k][0]: m[k] for k in chosen}
        return sorted((cands[k] for k in chosen), key=lambda c: c[0])

    def select(self, cands):
        scored = []
        self.edge_list = list(self.edges)
        for a, e, items in cands:
            if not self.audio(a, e):
                continue
            v = self.value([(a, e)])
            if v:
                scored.append((v / (e - a + STUB), v, a, e, items))
        scored.sort(key=lambda x: -x[0])
        dead = set()
        while True:
            used, ch = 0, []
            for dens, v, a, e, items in scored:
                if a not in dead and used + (e - a) + STUB <= self.budget:
                    ch.append((a, e, items))
                    used += e - a + STUB
            ch.sort(key=lambda x: x[0])
            live = self.reachable(ch)
            gone = {p[0] for p in ch if p[0] not in live}
            if not gone:
                return ch
            dead |= gone

    def transfer(self, f):
        """Edge source f is a call, branch or jump (not a return or an
        interrupt), by its decoding: the stock image, or the core's and the
        bank's code as dumped from the run (--code); without a dump, any
        core or bank source counts."""
        img = self.img if BASE <= f < self.img.end else next(
            (c for c in self.code if c.base <= f < c.end - 6), None)
        if img is None:
            return 0x44000000 <= f < 0x48000000
        return img.dec(f).flow in (cf.F_BCC, cf.F_BRA, cf.F_BSR, cf.F_JMP, cf.F_JSR)

    def reachable(self, pieces):
        """Pieces the copy can enter: from a stock call site at audio level,
        from the core or bank, or from another reachable piece."""
        src = [p[0] for p in pieces]

        def piece_of(t):
            i = bisect.bisect_right(src, t) - 1
            return src[i] if i >= 0 and pieces[i][0] <= t < pieces[i][1] else None
        into = collections.defaultdict(list)
        for (f, t) in self.edge_list:
            pt = piece_of(t)
            if pt is not None and self.transfer(f):
                into[pt].append(f)
        live, grew = set(), True
        while grew:
            grew = False
            for pt, fs in into.items():
                if pt in live:
                    continue
                for f in fs:
                    pf = piece_of(f)
                    if pf == pt:
                        continue
                    if pf in live or (pf is None and (f >= 0x44000000 or self.ipl.get(f >> 4, 0) >= 5)):
                        live.add(pt)
                        grew = True
                        break
        return live

    # -- layout and fixups ------------------------------------------------
    def layout(self, pieces):
        """Place pieces in address order, each followed by its own stubs.
        -> (placed, fixes, stubs) or raises ValueError naming the piece."""
        src = [p[0] for p in pieces]

        def piece_of(t):
            i = bisect.bisect_right(src, t) - 1
            return i if i >= 0 and pieces[i][0] <= t < pieces[i][1] else None
        img = self.img
        dst, at = [], WIN
        # first pass: sizes with stubs, assuming every exit needs a stub
        stubs_of = []
        for a, e, items in pieces:
            insns = [(pc, d) for pc, d in items if isinstance(d, cf.Insn)]
            pc, d = insns[-1]
            fall = None
            if d.flow not in (cf.F_BRA, cf.F_JMP, cf.F_RTS, cf.F_RTE):
                fall = pc + d.length
            need = [fall] if fall is not None else []
            for pc, d in insns:
                t = self.exit_target(pc, d)
                if t is not None and not (a <= t < e) and t not in need:
                    need.append(t)
            dst.append(at)
            stubs_of.append((need, fall))
            at += (e - a) + STUB * len(need)
            at = (at + 3) & ~3
        if at > WIN_END:
            raise ValueError('plan needs %d bytes, window has %d' % (at - WIN, WIN_END - WIN))

        def sram(t):
            i = piece_of(t)
            return None if i is None else dst[i] + (t - pieces[i][0])
        fixes, stubs = [], []
        for k, (a, e, items) in enumerate(pieces):
            need, fall = stubs_of[k]
            base = dst[k] + (e - a)
            stub_at = {}
            for j, t in enumerate(need):
                s = base + STUB * j
                stub_at[t] = s
                tt = sram(t)
                # a stub to code in another piece jumps to its copy
                stubs.append((s, tt if tt is not None else t))
            for pc, d in items:
                if not isinstance(d, cf.Insn):
                    if d[0] == 'table':
                        _, end, tg = d
                        for t in tg:
                            if not (a <= t < e):
                                raise ValueError('table at %08x leaves its piece' % pc)
                    continue
                tb = index_pcrel(img, pc, d)
                if tb is not None and not (a <= tb < e):
                    raise ValueError('table read at %08x leaves its piece' % pc)
                f = self.fix(pc, d, a, e, dst[k], sram, stub_at)
                if f:
                    fixes.append(f)
        return dst, fixes, stubs, at - WIN

    def exit_target(self, pc, d):
        """Static target of a PC-relative transfer or code address, else None."""
        if d.flow in (cf.F_BCC, cf.F_BRA, cf.F_BSR) and d.target is not None:
            return d.target
        if d.flags & cf.PCREL:
            off, t = pcrel_field(self.img, pc, d)
            if off is not None and d.op in ('jsr', 'jmp', 'lea'):
                return t
        return None

    def fix(self, pc, d, a, e, dst, sram, stub_at):
        f = self.fix1(pc, d, a, e, dst, sram, stub_at)
        for site in NATIVE_SITES:
            if f and pc < site + 8 and site < pc + d.length:
                raise ValueError('fixup at %08x inside native hook site %08x' % (pc, site))
        return f

    def fix1(self, pc, d, a, e, dst, sram, stub_at):
        img = self.img
        here = dst + (pc - a)
        t = self.exit_target(pc, d)
        op = img.w16(pc)
        if t is None:
            # absolute calls/jumps (and code addresses) into a piece
            if d.length == 6 and op in (0x4eb9, 0x4ef9):
                v = img.w32(pc + 2)
                s = sram(v)
                if s is not None:
                    return (pc, 4, op, v, s)
            if d.length == 6 and ((op & 0xf1ff) == 0x203c or (op & 0xf1ff) == 0x41f9):
                v = img.w32(pc + 2)
                s = sram(v)
                if s is not None and self.called(v):
                    return (pc, 4, op, v, s)
            return None
        if a <= t < e:
            return None                  # same piece: offsets hold
        s = sram(t)
        if d.flow in (cf.F_BCC, cf.F_BRA, cf.F_BSR) and d.length == 2:
            to = s if s is not None and -128 <= s - (here + 2) <= 127 else stub_at[t]
            disp = to - (here + 2)
            if not -128 <= disp <= 127 or disp == 0:
                raise ValueError('8-bit branch at %08x cannot reach %08x' % (pc, t))
            return (pc, 1, op, op & 0xff, disp & 0xff)
        if d.length == 4:
            to = s if s is not None else stub_at[t]
            return (pc, 2, op, img.w16(pc + 2), (to - (here + 2)) & 0xffff)
        if d.length == 6 and (op & 0xff) == 0xff:   # bcc.l / bra.l / bsr.l
            to = s if s is not None else stub_at[t]
            return (pc, 4, op, img.w32(pc + 2), (to - (here + 2)) & 0xffffffff)
        raise ValueError('unhandled transfer at %08x' % pc)

    def called(self, v):
        return any(t == v for (f, t) in self.edges)

    # -- roots --------------------------------------------------------------
    def roots(self, pieces):
        src = [p[0] for p in pieces]

        def in_piece(t):
            i = bisect.bisect_right(src, t) - 1
            return i >= 0 and pieces[i][0] <= t < pieces[i][1]
        out = []
        img = self.img
        starts = sorted(h for h in self.executed)
        seen = set()
        for h in starts:
            if in_piece(h) or h in seen:
                continue
            d = img.dec(h)
            seen.update(range(h, h + d.length, 2))
            if d.length != 6 or img.w16(h) not in (0x4eb9, 0x4ef9):
                continue
            v = img.w32(h + 2)
            if not in_piece(v):
                continue
            if self.ipl.get(h >> 4, 0) < 5:
                self.notes.append('root %08x -> %08x left: runs below level 5' % (h, v))
                continue
            out.append(h + 2)
        return out


def edge_hash(data, b, before, after):
    return fnv(data[b - before - BASE:b + after - BASE])


def emit(path, plan, img, pieces, dst, fixes, stubs, roots, size, notes, value, args):
    L = []
    w = L.append
    n = '_' + args.name if args.name else ''
    N = n.upper()
    w('/* SPDX-License-Identifier: GPL-2.0-or-later')
    w(' * Generated by tools/build_st_usb_sram_plan.py: do not edit.')
    w(' * %d pieces, %d fixups, %d stubs, %d stock call sites; %d of %d window bytes.'
      % (len(pieces), len(fixes), len(stubs), len(roots), size, WIN_END - WIN))
    w(' * Profile value: %.0f I-cache misses per audio block. */' % value)
    w('#define USB_PLAN%s_PIECES %d' % (N, len(pieces)))
    w('#define USB_PLAN%s_FIXES %d' % (N, len(fixes)))
    w('#define USB_PLAN%s_STUBS %d' % (N, len(stubs)))
    w('#define USB_PLAN%s_ROOTS %d' % (N, len(roots)))
    w('#define USB_PLAN%s_BYTES %d' % (N, size))
    w('#define USB_PLAN%s_WINDOW 0x%08xu' % (N, WIN))
    w('#define USB_PLAN%s_EDGE %d' % (N, EDGE))
    w('/* DDR source, length, window address; FNV-1a of the stock bytes around')
    w(' * its start and its end, and how many bytes before and after each (no')
    w(' * patch may cross a boundary; the core\'s own sites are left out). */')
    w('static const struct usb_sram_piece plan%s_pieces[USB_PLAN%s_PIECES] = {' % (n, N))
    for (a, e, _), s in zip(pieces, dst):
        hb, ha = plan.hash_window(a)
        tb, ta = plan.hash_window(e)
        w('    {0x%08xu, %4d, 0x%08xu, 0x%08xu, 0x%08xu, %d, %d, %d, %d},'
          % (a, e - a, s, edge_hash(img.data, a, hb, ha), edge_hash(img.data, e, tb, ta), hb, ha, tb, ta))
    w('};')
    w('/* DDR opcode address, stock field, field in the copy, stock opcode word,')
    w(' * field (1: opcode low byte, 2: d16 at +2, 4: 32 bits at +2). */')
    w('static const struct usb_sram_fix plan%s_fixes[USB_PLAN%s_FIXES] = {' % (n, N))
    for pc, k, op, was, now in fixes:
        w('    {0x%08xu, 0x%08xu, 0x%08xu, 0x%04x, %d},' % (pc, was, now, op, k))
    w('};')
    w('/* Window address of a jmp abs.l, its target. */')
    w('static const struct usb_sram_stub plan%s_stubs[USB_PLAN%s_STUBS] = {' % (n, N))
    for s, t in stubs:
        w('    {0x%08xu, 0x%08xu},' % (s, t))
    w('};')
    w('/* Operands of stock jsr/jmp abs.l outside the pieces, run at level 5. */')
    w('static const u32 plan%s_roots[USB_PLAN%s_ROOTS] = {' % (n, N))
    for i in range(0, len(roots), 5):
        w('    ' + ' '.join('0x%08xu,' % r for r in roots[i:i + 5]))
    w('};')
    Path(path).write_text('\n'.join(L) + '\n', newline='\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'))
    ap.add_argument('--profile', required=True)
    ap.add_argument('--xb', required=True)
    ap.add_argument('--edges', action='append', required=True)
    ap.add_argument('--patched', help='MAIN image as it runs with the core and a full bank (XPROF_DUMP)')
    ap.add_argument('--code', action='append', default=[],
                    help='ADDR:FILE, core or bank code as it ran (XPROF_DUMP), to tell returns from jumps')
    ap.add_argument('--gap', default='32',
                    help='cold bytes a piece may carry between hot runs: each is tried, the best kept')
    ap.add_argument('--budget', type=int, default=16600,
                    help='bytes for pieces and their stubs; the window refuses more than it holds')
    ap.add_argument('--window', default='80008000:8000c100',
                    help='START:END of the window, hex (USB AUDIO/MIDI: 80009700:8000c100)')
    ap.add_argument('--name', default='',
                    help='plan name in the identifiers: plan_NAME_pieces, USB_PLAN_NAME_PIECES')
    ap.add_argument('--out', default=str(ROOT / 'mods/core-st/usb-sram-plan.h'))
    ap.add_argument('--free', help='also write the covered lines (XPROF_IFREE) here')
    a = ap.parse_args()
    lo, hi = (int(x, 16) for x in a.window.split(':'))
    globals()['WIN'], globals()['WIN_END'] = lo, hi
    if not a.stock:
        ap.error('--stock or $SYNTAKT_STOCK: the official Syntakt OS 1.42 file')
    stock, dev, release = formats.load(a.stock)
    if dev.key != 'syntakt' or release.version != '1.42':
        raise SystemExit('requires official Syntakt OS 1.42')
    img = Image(stock.section(3))
    edges, ipl = load_edges(a.edges)
    patched = Path(a.patched).read_bytes() if a.patched else None
    plan = Plan(img, load_profile(a.profile), load_xb(a.xb), edges, ipl, a.budget, patched)
    for spec in a.code:
        at, f = spec.split(':', 1)
        plan.code.append(Image(Path(f).read_bytes(), int(at, 16)))
    best = None
    for gap in (int(g) for g in a.gap.split(',')):
        globals()['GAP'] = gap
        plan.notes = []
        got = plan.flow_select(plan.candidates())
        print('gap %3d: flow value %.0f misses/block' % (gap, plan.flow_value / BLOCKS_PER_PROFILE))
        if best is None or plan.flow_value > best[0]:
            best = (plan.flow_value, gap, got, plan.notes, plan.flow_modes)
    plan.flow_value, gap, pieces, plan.notes, plan.flow_modes = best
    plan.notes.append('cold gap %d bytes' % gap)
    while True:
        try:
            dst, fixes, stubs, size = plan.layout(pieces)
            break
        except ValueError as exc:
            if 'window has' in str(exc):
                pieces = pieces[:-1]
                continue
            bad = int(str(exc).split(' at ')[1][:8], 16)
            plan.notes.append('drop piece holding %08x: %s' % (bad, exc))
            pieces = [p for p in pieces if not (p[0] <= bad < p[1])]
    roots = plan.roots(pieces)
    value = plan.value([(p[0], p[1]) for p in pieces]) / BLOCKS_PER_PROFILE
    print('flow value %.0f of %.0f misses/block (entries that reach the copy)'
          % (plan.flow_value / BLOCKS_PER_PROFILE, value))
    for a_, m_ in sorted(plan.flow_modes.items(), key=lambda x: x[1])[:10]:
        print('  piece %08x: %.0f %% of entries reach the copy' % (a_, 100 * m_))
    emit(a.out, plan, img, pieces, dst, fixes, stubs, roots, size, plan.notes, value, a)
    if a.free:
        spans = [(p[0], p[1]) for p in pieces]
        starts = [s for s, e in spans]
        free = []
        for s, e in spans:
            for l in range(s >> 4, (e + 15) >> 4):
                ok = True
                for h in range(l << 4, (l << 4) + 16, 2):
                    if plan.ex(h):
                        i = bisect.bisect_right(starts, h) - 1
                        if not (i >= 0 and spans[i][0] <= h < spans[i][1]):
                            ok = False
                if ok:
                    free.append(l)
        Path(a.free).write_text(' '.join('%x' % l for l in sorted(set(free))) + '\n')
    for n in plan.notes:
        print('note:', n)
    print('%d pieces, %d fixups, %d stubs, %d roots, %d bytes, %.0f misses/block covered'
          % (len(pieces), len(fixes), len(stubs), len(roots), size, value))


if __name__ == '__main__':
    main()
