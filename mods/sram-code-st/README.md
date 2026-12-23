# SRAM code (`sram-code-st`) 0.1

The AUDIO CPU's internal SRAM gives a line of code in 16 cycles; DDR takes 31
([measured on a unit](../../examples/audio-sram-probe-st/README.md)). In a kit of
heavy machines the instruction cache cannot hold every engine's code, and each
block fetches much of it again. This module frees 16.3 KB of that SRAM and the
bank builder puts the machines' busiest code there. It changes no sound, sample
for sample. No UI, no pages, no settings.

Like Chain fast it is an optimization, not a feature: `"always": true` in
`js/config/syntakt-normal.json`. It needs core 2.19.0 or later (AUDIO
initializers) and goes just after `chain-fast-st` in a bank.

## The three windows

| AUDIO SRAM | Bytes | Before |
|---|---:|---|
| `0x8000a080..0x8000c888` | 10,248 | two stock tables. SD VINTAGE's, 2 x 257 words, and from `0x8000a888` the pitch table, 2,048 words: an octave, read a few times per voice and block |
| `0x800040b0..0x800049e0` | 2,352 | nothing: free on the stock OS (the probe watched it for 1.1 million blocks) |
| `0x8000d890..0x8000e898` | 4,104 | SY BITS' table, 2 x 513 words |

At boot, before audio starts, the initializer:

1. copies the three tables from the unit's own SRAM to DDR, word for word (no
   table bytes are in the bank);
2. gives the new address to each instruction that names them: six in the stock
   code for the pitch table and those of the bank, today FM DTONE's engine and MD
   KIT; two in SD VINTAGE's update and three in SY BITS'. Nothing else in the
   stock OS names the last two tables, and the bank may not;
3. copies the code to the windows and drops the instruction cache.

A restart without this module leaves everything as the stock OS has it.

samplers-st's copy of a parameter row reads 28 bytes past track 8's row, which
is the start of the free window. No code uses those words; on the other seven
tracks they are the next track's row.

Do not put the AUDIO SRAM probe in the same bank: both use the free window.

## What goes in

Code marked with `<syntakt/audio-hot.h>`, by priority, until the windows are
full. The rest runs from DDR as before, and so does all of it in a bank without
this module ([SMZ4.md](../core-st/SMZ4.md), "AUDIO SRAM windows"). When a bank
does not have a machine, its place goes to others'. The priorities follow the
misses per KB in five different heavy mixes, not one kit; choosing without any
one of them gives that mix 0.2 to 0.3 points less.

The report (`<bank>.json`, `audio_sram`) lists what each window holds. In the
full bank: the sample voices' update, render and tail, Chain fast's drive and
filter, the stereo engine's sending, FM DTONE's block code and output stage,
WAVETBL's voice, SY MnM's update and gain, MD KIT's render and four of its
parts, SP GRAIN's update and SY CHORD's operators. WAVETBL's oscillator is
marked but does not fit.

## What it saves

Estimates from analog-emu's traces with a cost fitted to a unit's readings
(8.15 points, 0.426 per 1,000 instruction words, 1.83 per 100 lines missed in
DDR, 0.48 per 100 in SRAM; about 3 points of error in the peaks). AUDIO CPU, mean and
worst block, eight digital tracks with a trig on every step. "10 KB" is this
module without SD VINTAGE's and SY BITS' tables:

| Kit | Without | 10 KB | 16 KB |
|---|---:|---:|---:|
| SWARM, CHORD, GRAIN stereo, EFM-CY, FM DTONE, MnM DENS, WAVETBL, REPITCH stereo | 102.1 / 112.4 % | 96.3 / 105.9 % | 93.8 / 103.3 % |
| the same with every filter moving | 109.4 / 113.7 % | 103.0 / 107.0 % | 100.3 / 104.5 % |
| TRX-RS, PI-HH, WAVETBL, WERP, SLICE stereo, MnM WAVE, FM DTONE, GRAIN, filters moving | 88.1 / 97.8 % | 82.0 / 91.1 % | 78.9 / 88.4 % |
| two FM DTONE, ONE SHOT stereo and mono, TRX-RS, WAVETBL, TWINSHOT, GRAIN | 75.5 / 86.3 % | 70.7 / 81.0 % | 68.2 / 78.2 % |
| a new project's kit | 75.8 / 85.4 % | 73.2 / 83.1 % | 73.9 / 83.7 % |
| eight FM DTONE, ALGO 5, FDBK 64 | 48.5 / 57.8 % | 49.6 / 58.4 % | 47.0 / 54.3 % |
| eight SP GRAIN, stereo, PAN | 65.6 / 80.0 % | 63.0 / 77.3 % | 65.1 / 78.6 % |

It helps mixes. Eight equal tracks already fit in the cache: they move a point or
two either way with where the code lands. Eight SY BITS cost the same as with the
table in SRAM and eight SD VINTAGE up to 1.4 points more. On a unit, the 10 KB
took a mixed kit from 74 / 92 to 69 / 85; the 16 KB have not been measured there.

## Tests

- `tests/test_st_sram_code.py`: the initializer in Unicorn, with invented code
  and stand-in tables: the tables, their readers, the windows, nothing else.
- `tests/test_units.py` (`test_smz_audio_sram_windows`) and
  `js/test/smz-link.test.ts`: the builders' choice of windows.
- Twenty-six kits on the emulated unit give the same samples as a control bank
  with the same modules and the code in DDR. Five kits with SY BITS and SD VINTAGE
  give the same ones whether their updates read the copies or the stock tables.
