# Sequencer probe (test only)

A module for the 128-step study ([docs/SEQ-128-STEPS-FEASIBILITY.md](../../../docs/SEQ-128-STEPS-FEASIBILITY.md)).
It finds on the unit what the stock code did not show: where the native Page
Loop keeps its pages, which LED ids are the page LEDs, which code refuses the
80th lock lane, how often the pattern mirror is encoded while editing, what is
in the eMMC gap, and how much the power-off write can add after the stock's.

Never put it in a release bank. Build it into a test bank after
`mods/microtune-st` (any place among the modules works):

```bash
"$PY" -m elekloader.sdk.syntakt.smz <the full machine list> <the full module list> \
    --module tools/probes/seq-probe-st --out <folder>/synfact-machines.smz4
```

`SETTINGS > SEQ PROBE` opens its list over the whole screen. ENC A or UP/DOWN
move, YES acts on the selected row, ENC B changes the LED test's values, NO
closes it. The rows:

| row | YES | shows |
|---|---|---|
| `SNAP A` | copies the playing pattern (`43bd8430`), the sequencer state (`43bd8000`, 2 KiB), the UI globals (`444d8000`, 64 KiB) and up to three watched 1 KiB blocks; hashes every 1 KiB block of `40000000..4741ffff`; after 30 ticks takes a second copy, to mark what changes by itself | state, bytes copied |
| `SNAP B` | the same again, then the differences that did not change by themselves | number of runs and blocks |
| address, length, old, new | — | each changed run in the copied areas (first four bytes before and after) |
| `BLK` address | watch or unwatch this block in the next `SNAP A` | each changed hashed block |
| `TRACE` | puts in or takes out the five trace sites, each only over its stock bytes | `SKIP n` for each site another mod already took (with LFO3 in the bank: 2 and 3, which it replaces) |
| `TRKMIR`, `JOBS` | — | calls of the track mirror copy (`400a7e1a`, the body of the `Track::updateMirror` job; `R1` rows give its destination and source) and of the named job queue (`400bdc48`), and the shortest interval between two, in MAIN timer ticks (120 MHz) |
| `LANES ROWS LED` | — | calls of the lane total (`400171a0`), the row count (`400170ee`) and the LED setter (`40008220`) |
| `S` site caller count | — | up to eight callers per traced site (1 track mirror, 2 lanes, 3 rows, 4 jobs) |
| `R` site caller arg1 arg2 | — | the last 16 traced calls (sites 1..4), oldest first |
| `LED` id mode palette caller count | — | each LED id from 17 up that was set while tracing |
| `LED TEST ID / MODE / PALETTE` | sets that LED (ENC B changes the value) | |
| `GAP SCAN` | starts or stops a read of `03400200..0f3fffff` in 32 KiB pieces, one per tick | MiB read, windows (512 KiB) not blank |
| `USED` address word | — | the first non-blank byte of each such window and its first word |
| `HOLDUP` | arms or disarms the power-off test (below) | `SCAN FIRST`, `AREA NOT BLANK`, `NOT STOCK`, `ARMED` |
| `HOLDUP READ` | reads what the last armed power-off wrote | chunks found, whether the last is complete, ticks from the first to the last |
| `DTMR RR T` | — | DMA timer 0's mode and reference registers (for the tick rate) and the ticks between two UI ticks |

## The hold-up test writes to the eMMC

It is the only part that writes, and only when armed. Armed, the stock
power-off handler (`400bcf7a`) runs a stub at `400bd3fa`, after the stock has
written its state image and the other copy's header: the stub writes 128
numbered 32 KiB chunks (4 MiB) with the stock's own chunk writer (`400bce58`)
to `0f000000..0f3fffff`, the end of the gap, just before the state copy A.
Arming needs a finished `GAP SCAN` and every chunk of that area blank or
already the probe's. On the next start, `HOLDUP READ` counts the chunks that
landed: how much more the power-off can write after the stock's 4 MiB.

The writes start only once the stock has finished its own, so a short
margin can cost only the probe's chunks. A write cut by the power going away
is the case the eMMC has to survive at every stock power-off too, but the test
makes it more likely to happen in the middle of a probe chunk.

## Test

```bash
python tools/probes/seq-probe-st/test_probe_emu.py --stock "$SYNTAKT_STOCK" --sgdk "$SGDK_BIN"
```

Unicorn over the stock MAIN, with a shortened hash and scan: the sites go in
and out over stock bytes, the stubs keep registers and stack as stock, a
snapshot pair reports real changes and hides changes between A and its second
copy, the scan lists a non-blank window, the hold-up stub writes its chunks and
`HOLDUP READ` counts complete and partial chunks.
