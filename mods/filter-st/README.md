# Digital Filters

Fifteen more filter types for the Syntakt's digital tracks, after the stock
ones on the FLTR page's **TYPE**, each with its own icon. FREQ, RESO, the filter envelope, LFOs and
p-locks work on them as they do on the stock types. And a **RESO** for
BASE/WDTH, on the knob to the right of WDTH.

Build it with `--module mods/filter-st`, after Microtune
([SYNTAKT-BUILD.md](../../docs/SYNTAKT-BUILD.md)). Needs core 2.19.0 (host API
31). With an older core the module refuses and nothing is installed.
Version 0.1.0 has been tried on a unit: the types, BASE/WDTH's RESO, the icons and
TYPE's order.

| TYPE | what | FREQ | RESO |
|---|---|---|---|
| BP | band-pass, 12 dB/oct | centre | Q |
| NO | notch | centre | Q (narrower) |
| LP1, HP1 | one pole, 6 dB/oct | cutoff | no effect |
| HP4 | high-pass, 24 dB/oct | cutoff | Q |
| OB4, OB2 | ladder low-pass after the OB filters, 24 and 12 dB/oct | cutoff | feedback, oscillates near the top |
| COMB | tuned string: a feedback comb whose treble dies first | its note, 47 Hz up | decay time, 40 ms to 3.9 s at every note |
| VOWL | a tenor's four formants, I E A O U | the vowel | Q |
| BANK | four resonators at fixed ratios | their place | Q |
| FOLD | triangle wavefolder | drive, x1 to x8 | bias (asymmetry) |
| CRSH | sample rate and bit depth | rate, 1.5 to 48 kHz | 16 to 2 bits |
| RING | ring modulator, a sine up to 8 kHz | the sine's frequency | dry to wet |
| PHAS | six-stage phaser, three notches from 150 Hz to 6 kHz | LFO rate | depth and feedback |
| FLNG | flanger | LFO rate | depth and regeneration |

The stock LP and HP are already 12 dB/oct with resonance, so the originals'
LP2 and HP2 are not here. Not ported either, because another type does the
same: BP2, LP4- (OB4 at RESO 0), COMB-, TRASH and TRASH-.

The knob goes through LP, HP, EQ 1 to 5, the new types and **OFF last**. Only the
knob's order changes: the values stay (OFF is 7, as in the stock), so projects
made without the module keep their type. MIDI and LFOs, which send the value,
still find OFF at 7, between EQ 5 and BP.

A saved Sound or pattern with one of these types keeps it. On the stock OS, or
in a bank without this module, that track plays and shows the type as OFF.

## RESO for BASE/WDTH

The free knob to the right of WDTH on the digital tracks' FLTR page is now
**RESO** (Base/Width Reso; Q in the code), 0 to 127. It acts on the base-width filter alone, with any TYPE: a peak
at BASE's cutoff and one at the upper cutoff that WDTH sets, of about +6.5 dB at
32, +11 dB at 64 and +16 dB at 127. The band between them stays near 0 dB and
the 6 dB slopes do not change. With both cutoffs at the same place the peaks add
up to +13 dB, not twice as much.

Its icon is the band with two peaks that rise with the value, in nine steps. The
BASE/WDTH graph beside it shows them at their cutoffs, on those in use.

- At 0, the default, the sound is the stock's, word for word.
- A cutoff that is not in use has no peak: BASE below about 15 Hz, or WDTH fully
  open. From 13 kHz up the upper peak fades out, and it stays at 12 kHz.
- It is saved in the Sound, the Kit and the pattern, and takes p-locks. It is
  **not** an LFO destination; BASE and WDTH still are, and the peaks follow them.
- On a POLY voice group every voice plays its owner's RESO.
- Choosing SY FM DTONE on a track puts it back to 0: that machine sets the same
  word of the Sound when it is selected. The knob works on it afterwards.
- The analog tracks and the FX block are not touched.
- The stock OS, or a bank without this module, ignores a saved value.

## Cost

A new type runs **instead of** the stock multimode filter, not after it.
Instructions for one track and one 32-frame block, counted in analog-emu (not
cycles, so not a CPU percentage). "Still" is with FREQ and RESO unchanged since
the last block, "moving" with an envelope or an LFO on them:

| | still | moving | | still | moving |
|---|---|---|---|---|---|
| **stock LP** | **2522** | **2524** | **stock HP** | **2526** | **2528** |
| BP | 999 | 1119 | VOWL | 1968 | 2514 |
| NO | 1063 | 1183 | BANK | 1953 | 2386 |
| LP1 | 690 | 738 | FOLD | 1732 | 1732 |
| HP1 | 841 | 889 | CRSH | 1203 | 1203 |
| HP4 | 1728 | 1932 | RING | 1284 | 1274 |
| OB4 | 2137 | 2519 | PHAS | 2220 | 2220 |
| OB2 | 2128 | 2510 | FLNG | 2301 | 2301 |
| COMB | 2346 | 2441 | | | |

The single block where TYPE changes can cost more than the stock one (OB4
3047, OB2 3038, FLNG 3059, VOWL 3046, BANK 2925, PHAS 2839): it starts the
filter and fades from the last output, so that the change has no step. A stock
type costs a few instructions more than without the module (one test and one
jump a track). COMB and FLNG read a delay line in AUDIO's DDR; the counts do
not show its cache misses.

A stereo track runs the new type on L, then on R. The stock types keep the
stereo engine's joint L and R pass, about 3,800 instructions for both sides, not
twice 2,522. A new type costs twice its number above, so on a stereo track OB4,
OB2, COMB, VOWL, BANK, PHAS and FLNG cost more than stock: from 3,900 to 4,700
still and up to 5,000 moving. HP4 while moving costs the same as stock. The
others cost less.

## How it works

| file | what |
|---|---|
| `main.c` | MAIN: TYPE's range (parameter 62), its label and the FLTR page's curve |
| `pictures.c`, `icons.h` | MAIN: TYPE's icons and its order on the knob; RESO's icon and its peaks on the BASE/WDTH graph. `icons.h` is written by `tools/gen_icons.py` |
| `q.c` | MAIN: BASE/WDTH's RESO (Q): its parameter, its knob on the page and its value in each block sent to AUDIO |
| `sites.s` | MAIN: the writes to the OS's code and tables, all checked against OS 1.42 first |
| `audio.c`, `dsp.h` | AUDIO: the entry `filter_multimode`, the types and the change of type; BASE/WDTH's Q (`width_q`) |
| `kernels.s` | AUDIO: the loops for the state-variable filter, the ladders, the resonator pairs, COMB and Q's peaks |
| `tables.h` | the cutoff, Q, rate, vowel, comb and interpolation tables, written by `tools/gen_tables.py`; do not edit by hand |

At boot the core calls `filter_audio_init`
([SMZ4.md](../core-st/SMZ4.md), "AUDIO initializers"). It puts
`filter_multimode` in word 3 of the chain directory, where the stock chain
takes its per-track multimode routine from, and keeps the routine it found
there. TYPE 0 to 7 goes on to that routine, or, since 0.1.1, to
[Chain fast](../chain-fast-st/README.md)'s lighter one with the same words when the
bank has it. The samplers' stereo engine
(1.6.6) takes its place in front of the module on its first claim, and passes
the new types on for L and for R.

BASE/WDTH's RESO, Q from here on, is module parameter `0x413`. Its value is word 0 of the Sound, which no other
digital control uses, so Kits, Sounds, copies and p-locks carry it natively.
MAIN writes it in the low byte of the row's TYPE word, which the stock filter
does not read. AUDIO runs up to two band-pass resonators after the stock
base-width filter and adds them to its output, one at each cutoff. The base-width
filter itself is not changed. For stock types on stereo tracks, the samplers'
engine calls the module once a side for Q alone.

The cutoff is the word the stock filter reads, with its envelope and modulation
already in it, so FREQ covers the same range. Differences from the originals:
FREQ follows the stock Syntakt law; HP4 has RESO; FOLD's RESO is the bias; BANK is
6 dB louder. Six types use other published designs, written for this budget:

- **COMB**: the string of Mutable Instruments' Rings. The delay is the cutoff's
  period, read between samples with four-point Hermite interpolation, and a
  symmetric filter in the loop damps the treble without moving the note (within
  a cent or so). RESO sets the decay time, not the gain, so high notes ring as long as low
  ones. A soft curve bends the feedback and the input is lowered as it grows, as
  in Surge and Vital, so the level stays near the dry one.
- **VOWL**: the tenor's formants from the Csound manual, each with its own
  frequency, level and bandwidth.
- **FOLD**: its corners are smoothed with first-order antiderivative
  antialiasing, 9 to 11 dB less aliasing in the test, and the treble between
  corners is not dulled. One sample late.
- **CRSH**: samples at the exact time and band-limits each step (polyBLEP), as
  Plaits does: what is left are the images of the held signal. One sample late.
  FREQ 127 passes every sample.
- **PHAS**: six stages with feedback, swept along a logarithmic scale.
- **FLNG**: read with COMB's interpolation, which keeps more treble.

**Q adds to all this**, per track and block, only while it is above 0:

| | still | cutoff moving |
|---|---|---|
| both cutoffs in use | 1,231 | 1,541 |
| one cutoff in use | 856 | 1,006 |
| none in use (BASE 0, WDTH open) | 57 | |

That is about half a stock filter for both cutoffs and a third for one. A stereo
track pays it twice, once a side. One more block runs after Q returns to 0, to
fade the peaks out.

On MAIN, sending Q takes about 250 instructions a block for the eight tracks,
whatever its value.

The bank's AUDIO image grows by about 95 KB, 64 KB of it the delay lines.

## Tests

[TESTS.md](../../docs/TESTS.md): `tests/test_st_filters_cfbench.py` (AUDIO: cost,
response, level, stereo, Q's peaks), `tests/test_st_filters_emu.py` (MAIN: range,
labels, curves, refusals), `tests/test_st_filters_q_emu.py` (MAIN: Q on a real
core and bank, the icons, the pages' pictures and TYPE's order) and `tests/test_st_audio_init_emu.py` (the core's installer).

## Credits

The filters are Digital Alchemy DSP's, from
[FILTER-PLUS](https://github.com/DigiAlchemydsp/FILTER-PLUS),
[DigiFilter](https://github.com/DigiAlchemydsp/DigiFilter) and
[Filter-FX](https://github.com/DigiAlchemydsp/Filter-FX) for the Digitakt and
Digitone, GPL-2.0-or-later, written again for the Syntakt's chain. COMB, CRSH and
the interpolation follow Mutable Instruments'
[Rings, Plaits](https://github.com/pichenettes/eurorack) and
[stmlib](https://github.com/pichenettes/stmlib) (Emilie Gillet, MIT). All credits
and references are in [NOTICE](../../NOTICE).
