#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Replay complete AUDIO blocks from analog-emu's audio-cache-trace patch.

Model DDR demand-line traffic for the MCF5441x. A line is 16 bytes, and
each of the 128 sets has four ways. Locking reserves ways 0 and 1 even in
sets for which the preload has no candidates. No hardware timing is inferred.
"""
import argparse
from array import array
from collections import Counter
import json
from pathlib import Path
from statistics import mean
import sys

BASE, END = 0x40000000, 0x48000000
SETS = 128
INSTRUCTION, READ, WRITE = 4, 5, 6


def blocks(path):
    words = array("I")
    words.frombytes(path.read_bytes())
    if sys.byteorder != "little":
        words.byteswap()
    starts = [i for i, value in enumerate(words) if value == 0]
    if not starts or starts[0] or any(
        value and (value >> 28 not in (INSTRUCTION, READ, WRITE)
                   or value & 0x0800000F) for value in words
    ):
        raise ValueError(f"{path}: malformed AUDIO trace")
    ends = starts[1:] + [len(words)]
    if any(end - start <= 1 for start, end in zip(starts, ends)):
        raise ValueError(f"{path}: empty AUDIO block")
    compact = []
    for start, end in zip(starts, ends):
        accesses = array("I")
        last_instruction = last_data = 0
        for value in words[start + 1:end]:
            # The caches are independent. Consecutive references to the same
            # line of either cache cannot allocate or evict it a second time.
            if value >> 28 == INSTRUCTION:
                if value == last_instruction:
                    continue
                last_instruction = value
            else:
                if value == last_data:
                    continue
                last_data = value
            accesses.append(value)
        compact.append(accesses)
    return compact


def address_range(text):
    start, end = (int(part, 0) for part in text.split(":"))
    if start % 16 or end % 16 or not BASE <= start < end <= END:
        raise argparse.ArgumentTypeError("use an aligned DDR interval, e.g. 0x42050000:0x42050400")
    return start, end


class Cache:
    def __init__(self, pinned):
        self.tags = [[-1] * 4 for _ in range(SETS)]
        self.dirty = [[False] * 4 for _ in range(SETS)]
        self.first = 0 if pinned is None else 2
        if pinned is not None:
            for address in pinned:
                tags = self.tags[(address >> 4) % SETS]
                tags[0 if tags[0] == -1 else 1] = address
        self.replacement = 0
        self.writebacks = 0

    def miss(self, address, write):
        index = (address >> 4) % SETS
        tags, dirty = self.tags[index], self.dirty[index]
        if address in tags:
            if write:
                dirty[tags.index(address)] = True
            return False
        for way in range(self.first, 4):
            if tags[way] == -1:
                break
        else:
            # CACR: the half-lock uses the high bit of the same 2-bit counter.
            way = 2 + (self.replacement >> 1) if self.first else self.replacement
            self.replacement = (self.replacement + 1) & 3
        self.writebacks += dirty[way]
        tags[way], dirty[way] = address, write
        return True


def replay(trace, ipins=None, dpins=None, sram=(), warm=(), histograms=None):
    icache, dcache = Cache(ipins), Cache(dpins)
    counts = []
    for segments, record in ((warm, False), (trace, True)):
        for block in segments:
            imisses = dmisses = 0
            writebacks = dcache.writebacks
            for value in block:
                tag, address = value >> 28, BASE | (value & 0x07FFFFF0)
                if tag == INSTRUCTION:
                    if sram and any(start <= address < end for start, end in sram):
                        continue
                    if icache.miss(address, False):
                        imisses += 1
                        if record and histograms is not None:
                            histograms[0][address] += 1
                elif dcache.miss(address, tag == WRITE):
                    dmisses += 1
                    if record and histograms is not None:
                        histograms[1][address] += 1
            if record:
                counts.append((imisses, dmisses, dcache.writebacks - writebacks))
    return counts


def select(histogram, ranges=(), excluded=()):
    by_set = [list() for _ in range(SETS)]
    for address, _ in sorted(histogram.items(), key=lambda pair: (-pair[1], pair[0])):
        if address in excluded or (ranges and not any(lo <= address < hi for lo, hi in ranges)):
            continue
        group = by_set[(address >> 4) % SETS]
        if len(group) < 2:
            group.append(address)
    return [address for group in by_set for address in group]


def summarize(counts, baseline):
    return {
        "mean": dict(zip(("instruction_misses", "data_misses", "dirty_writebacks"),
                         (round(mean(column), 2) for column in zip(*counts)))),
        "max": dict(zip(("instruction_misses", "data_misses", "dirty_writebacks"),
                        map(max, zip(*counts)))),
        "instruction_misses_saved": round(mean(base[0] - result[0]
                                                for base, result in zip(baseline, counts)), 2),
        "worst_block_extra_instruction_misses": max(result[0] - base[0]
                                                    for base, result in zip(baseline, counts)),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traces", type=Path, nargs="+", help="validation scenes")
    parser.add_argument("--train", type=Path, action="append",
                        help="training scenes; default is the first half of each validation trace")
    parser.add_argument("--code", type=address_range, action="append", default=[],
                        help="limit I-lock candidates to a DDR address range; may be repeated")
    parser.add_argument("--data", type=address_range, action="append", default=[],
                        help="limit D-lock candidates to a known read-only range; may be repeated")
    parser.add_argument("--sram", type=address_range, action="append", default=[],
                        help="model ideal relocation of an aligned DDR code range into SRAM")
    parser.add_argument("--out", type=Path, help="also write the replay results as JSON")
    args = parser.parse_args()

    scenes = {path: blocks(path) for path in args.traces}
    if any(len(trace) < 4 for trace in scenes.values()):
        parser.error("each validation trace needs at least four complete blocks")
    if args.train:
        training = [blocks(path) for path in args.train]
        split = {path: max(1, len(trace) // 8) for path, trace in scenes.items()}
    else:
        split = {path: len(trace) // 2 for path, trace in scenes.items()}
        training = [trace[:split[path]] for path, trace in scenes.items()]
    histograms = Counter(), Counter()
    written = set()
    for trace in training:
        warm = max(1, len(trace) // 8)
        if warm >= len(trace):
            parser.error("each training trace needs at least two complete blocks")
        replay(trace[warm:], warm=trace[:warm], histograms=histograms)
        written.update(BASE | (value & 0x07FFFFF0)
                       for block in trace for value in block if value >> 28 == WRITE)
    ipins = select(histograms[0], args.code)
    dpins = select(histograms[1], args.data, written) if args.data else []
    variants = {"instruction_lock": (ipins, None, ())}
    if args.data:
        variants.update(data_lock=(None, dpins, ()), both_locks=(ipins, dpins, ()))
    if args.sram:
        variants["sram_ideal"] = (None, None, args.sram)
    report = {
        "instruction_preload": [f"{line:08x}" for line in ipins],
        "data_preload": [f"{line:08x}" for line in dpins],
        "scenes": {},
    }
    for path, trace in scenes.items():
        index = split[path]
        warm, measured = trace[:index], trace[index:]
        baseline = replay(measured, warm=warm)
        report["scenes"][str(path)] = {
            "blocks": len(measured),
            "baseline": summarize(baseline, baseline),
            **{name: summarize(replay(measured, *config, warm=warm), baseline)
               for name, config in variants.items()},
        }
    rendered = json.dumps(report, indent=2) + "\n"
    if args.out:
        args.out.write_text(rendered, encoding="utf-8")
    print(rendered, end="")


if __name__ == "__main__":
    main()
