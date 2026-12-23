# Chain fast (`chain-fast-st`) 0.1

A lighter overdrive and a lighter filter for the digital tracks, on the AUDIO
CPU, and lighter loops for two stock machines, SY SWARM and SY CHORD. It changes
no sound: all of them give the stock routines' words, sample for sample. It leaves
out work whose result the stock code multiplies by 0, drops or does twice. No UI,
no pages, no settings.

The gain is for every machine, the stock ones included, because every digital
track goes through the stock chain. Like Mix fast it is an optimization, not a
feature: `"always": true` in `js/config/syntakt-normal.json`. It needs core
2.19.0 or later (AUDIO initializers).

## What it leaves out

- **The overdrive with the drive at 0** (`drive.c`; stock `4000112c`). The
  stock routine computes the clipped signal of all eight tracks and then fades
  it in by 0. Here a track with its drive at 0, now and in the last block, only
  gets the pass the stock makes over its dry signal. Tracks with drive are done in
  pairs, as the stock does; an odd one takes an idle track along.
- **The filter's second stage** (`multimode.c`; stock `400019d6`). LP, HP and
  OFF mix it with weight 0. When the weight is already 0 the loop is skipped;
  the only state it leaves is its last input, which the filter's memory holds.
- **Ramps with step 0.** A filter whose coefficients are at their targets runs
  without its six additions a frame.
- **LP's mix** is one product, not three.
- **The whole computation of a filter that stands still** (`st_chain_steady`).
  The stock works out the coefficients of every track in every block. They depend
  only on the cutoff word (envelope and modulation included), RESO and TYPE. When
  the three are the ones of the track's last block, and its ramps have ended, the
  coefficients in place are already the ones to use: they are not computed again, and
  the filter and its mix run in one loop. A filter that an envelope or an LFO moves
  takes the longer path, as does a block that resets the filter.

The stereo sampler engine skips the second stage, the ramps and LP's extra
products for L and R in its own pass (samplers 1.6.7,
`mods/samplers-st/stereo/multimode.s`), and uses this module's drive for R and
its path for a filter that stands still.

- **SY SWARM's modulation, worked out six times** (`voices.c`; stock `400096e8`).
  Six of its seven operators are phase modulated by three sines and one noise, and
  each multiplies both again. Here each sine's two modulations are made once, in the
  sine's own loop, and the operators add up in the output instead of in seven buffers.
  Two cases go to the stock routine: a voice another machine has just left, and a
  modulation deep enough to saturate the stock's sum with the phase. The machine's own
  words reach 1/30 of that depth.
- **SY CHORD's unused products** (`voices.c`; stock `40007b38`). Its operators ramp
  and multiply two modulation words and drop the result, and read a second wave
  whose weight is 0. The mix, the overdrive and the filters after them are the stock's.
- **An operator whose envelope stays at 0** only moves its phase.

A module that runs the multimode on its own must say so with `st_chain_ran`
(`<syntakt/chain.h>`), or this one would take a state it did not leave for its own.

## Cost

Instructions of a block, analog-emu (`tests/test_st_chain_fast_cfbench.py`):

| | stock | here |
|---|---:|---:|
| drive, 8 tracks, all at 0 | 8,108 | 1,367 |
| drive, 8 tracks, one on | 8,109 | 3,112 |
| drive, 8 tracks, four on | 8,112 | 4,859 |
| drive, 8 tracks, all on | 8,116 | 8,350 |
| filter, one track, LP, still | 2,369 | 763 |
| filter, one track, HP, still | 2,373 | 802 |
| filter, one track, OFF, still | 2,373 | 807 |
| filter, one track, EQ 1, still | 2,402 | 1,816 |
| filter, one track, LP, cutoff moving | 2,371 | 1,547 |
| filter, one track, HP, cutoff moving | 2,375 | 1,713 |
| filter, one track, EQ 1, cutoff moving | 2,405 | 2,446 |
| SY SWARM, a held note | 9,079 | 7,221 |
| SY SWARM, a held note, every parameter at 0 | 9,079 | 5,822 |
| SY CHORD, a held note | 6,933 | 4,695 |

The worst case, eight tracks with drive and an EQ whose frequency moves, costs
562 instructions more than the stock, about 0.3 points of the AUDIO CPU.

Complete banks in the emulator, eight equal tracks with a trig on every step,
as an estimate of the unit's CPU A (mean / worst block), before (samplers 1.6.6
and SP WAVETBL 0.1.1, without this module) and after (samplers 1.6.7, SP WAVETBL
0.1.2 and this module). The filter's envelope and LFO are at rest in these kits;
the worst block is one with a trig, which takes the longer path:

| eight tracks of | before | after |
|---|---:|---:|
| the stock machines of a new project's kit | 84 / 89 % | 79 / 85 % |
| SP TWINSHOT | 40 / 41 % | 31 / 36 % |
| SP ONE SHOT, mono | 48 / 49 % | 26 / 34 % |
| SP ONE SHOT, stereo | 69 / 75 % | 43 / 56 % |
| SP GRAIN, stereo sample, PAN | 85 / 97 % | 63 / 77 % |
| SP WAVETBL, two oscillators | 75 / 82 % | 56 / 62 % |
| SY MnM, DENS | 87 / 89 % | 71 / 76 % |

SWARM's and CHORD's loops came later, with SP WAVETBL's `osc.s`; the bank with
`sram-code-st` before and after them:

| eight tracks of | before | after |
|---|---:|---:|
| SY SWARM | 83 / 90 % | 66 / 74 % |
| SY CHORD | 70 / 74 % | 52 / 58 % |
| SP WAVETBL, two oscillators | 55 / 61 % | 44 / 56 % |
| the stock machines of a new project's kit | 77 / 84 % | 70 / 79 % |

These are estimates with up to 6 points of error. On a unit (System info's A / APK),
between an earlier bank and the one with this module, samplers 1.6.7, FM DTONE 1.1.3
and MD KIT 0.5.1, eight equal tracks: SP ONE SHOT stereo 63 / 68 to 52 / 53, SP WAVETBL
54 / 68 to 48 / 64, and a mixed kit 89 / 102 to 74 / 92.

## How it is installed

The core runs `chain_fast_init` at boot, before audio starts
([SMZ4.md](../core-st/SMZ4.md), "AUDIO initializers").

- **The filter** goes in word 3 of the chain directory, the entry the core
  offers (docs/ADAPTING.md, "a stage in the digital tracks' chain"), and only
  over the stock routine. The first part of the stock routine, which computes
  the block's targets, is used as it is: `copy_first` copies it on the unit from
  the unit's own AUDIO image, after comparing its fingerprint. No firmware byte
  is in the source or in the bank. With another fingerprint the stock filter stays.
- **The overdrive** has no entry in the core: the core's AUDIO window has no
  free bytes for one. `drive-site.c` writes the operand of the stock call
  (`40000a46 jsr 4000112c`) and does nothing if the six bytes are not the
  stock's. It is in a file of its own so that it can become a word of the
  chain directory if another module wants the overdrive's place.

- **SWARM and CHORD** go in the core's table of renders (`40040ec0`, slots 10 and 5),
  each only over the stock routine's address.

A module that puts its own routine in word 3 should pass the stock types on to this
filter, as Digital Filters does since 0.1.1. One that passes them on to the stock
filter (Digital Filters 0.1.0) leaves only the overdrive's saving. `<syntakt/chain.h>`
has the names; refer to them weakly, so a bank without this module still links.

| file | what |
|---|---|
| `main.c` | MAIN: the module's descriptor; it has no event |
| `drive.c` | AUDIO: `st_chain_drive` |
| `multimode.c` | AUDIO: `st_chain_multimode`, the copy and `chain_fast_init` |
| `drive-site.c` | AUDIO: the write to the stock's call |
| `kernels.s` | AUDIO: the loops |
| `voices.c`, `voices.s` | AUDIO: SY SWARM and SY CHORD |

## Checks

`tests/test_st_chain_fast_cfbench.py` runs both routines against the stock ones
in analog-emu, block after block with random rows, drives, types, trigs and
signals: 2,880 blocks of the overdrive and 9,216 track blocks of the filter,
outputs and all state equal, but for the scratch words a still filter does not
write (every reader writes them first). It also checks that every shortcut was taken, and that
the initializer writes nothing over other bytes.
`tests/test_st_stereo_natives_emu.py` runs the stereo engine with and without it.

The same test plays SY SWARM (3,840 blocks) and SY CHORD (15,360 operators) from the
machines' own setup and update, with random notes, trigs and parameters and with the
operators' words replaced: the samples, every word of the voice, CHORD's operator
buffers, the accumulators and the mode are the stock's. The buffers hold rubbish before
each render, every case must be visited, and it fails if what it compares is mostly
silence.

In complete banks, the eight tracks' audio was equal, sample for sample, to a
control bank with the same module calling the stock routines, in kits with drive
on none, some and all tracks, with several filter types, and with mixed machines.
The same comparison for the filter that stands still, with samplers 1.6.7's voice
tail and SP WAVETBL 0.1.2's gain pass, gave equal audio in ten kits of eight tracks
(ONE SHOT mono, stereo and with RESO, REPITCH stereo, WAVETBL, GRAIN stereo, FM DTONE,
MnM, a filter module's type, the stock kit). Compare with such a control, not with an
older bank: a bank that boots a block earlier plays a block earlier, and MAIN's
modulation then falls on other blocks (differences of a few units of 16 bits).
A kit estimated above 100 % of the AUDIO CPU cannot be compared this way: there
the time a block takes changes what is played, and so does a plain delay.

## Measuring it on the unit

Same core, same pattern, and System info's CPU A: the bank before and the bank
with this module. Turn OVERDRIVE up on one track, then on all, and turn the
filter's TYPE and FREQ while it plays: there must be no click and no change of level.
