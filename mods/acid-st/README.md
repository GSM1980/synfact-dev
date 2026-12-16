# SY ACID (Syntakt)

Version **0.3.0**, machine type **74**. Built and tested against **core 2.16.0**.
Status: **in development**, not yet heard on a unit.

A 303-style bass voice for the digital tracks, voiced for hypnotic and psy
acid: one oscillator into the machine's own resonant four-pole low-pass
(with the 303's high-pass inside the resonance loop, so the bass stays under
the squelch), a decaying filter envelope, a VCA envelope, accent and slide. The stock FLTR, AMP and FX pages still follow the machine, so the
native filter can clean up the result (a high-pass under the bass, for
example).

## Pages

| SYN 1 | SYN 2 | Range | What it does |
|---|---|---|---|
| CUT | TUNE | 0..127 / -48.00..+48.00 | the filter's base cutoff, about 200 Hz..2.3 kHz / the pitch in semitones |
| RES | WAVE | 0..127 / SAW, SQR, TRI | the filter's resonance / the waveform (saw and square band-limited) |
| ENV | DRIV | 0..127 | how far the filter envelope sweeps the filter (up to 50 semitones; it also lowers the base a little, as on the 303) / drive into the filter |
| DEC | LEV | 0..127 | the filter envelope's decay, about 200 ms..2.5 s / the machine's level |
| ACC | | 0..127 | how hard an accented step hits |
| SLD | | 0..127 | glide time constant of a slide, 2..200 ms; 94 (the default) is the 303's 60 ms |
| ACNT | | OFF, ON | this step is accented: p-lock it on a trig |
| SLDE | | OFF, ON | this step slides in from the last note: p-lock it on a trig |

## GEN page: the acid line generator

SYN page 3 holds the generator. Its settings are stored in the Sound like any
other control (AUDIO ignores them):

| Control | Range | What it does |
|---|---|---|
| DENS | 0..127 | how many steps get a trig (the beat and the offbeat 8th more often than the 16ths between) |
| ACCP | 0..127 | the chance of an accent on a trig |
| SLDP | 0..127 | the chance that a trig slides in from the trig before it |
| RNGE | 0..24 semitones | how far the notes reach above the root (from an octave on, also a fourth below) |
| OCTP | 0..127 | the chance of an octave jump, mostly up |
| MUT | 0..127 | how much MUTATE changes, and how much later bars of a long track vary |

On the GEN page, press **YES** to open the menu, **UP/DOWN** to choose,
**YES** to apply, **NO** to leave:

- **GENERATE NEW LINE**: a new line over the active track's length (up to 64
  steps). It circles the root, with the fifth and octave next, and favours
  repeats, which keeps it hypnotic. On a track longer than 16 steps (and a
  multiple of 16), a 16-step cell repeats, varied by MUT.
- **MUTATE LINE**: changes some steps of the line that is there (a note
  moves one or two scale steps or an octave, a trig comes or goes, an accent
  or a slide is re-rolled), as much as MUT says. Your own edits count.
- **UNDO LAST**: puts back what the last GENERATE or MUTATE replaced.

Notes follow the pattern's **keyboard scale and root** when one is set
(as ARP reads them); with no scale, a natural minor on the track's NOTE.
The root sits nearest to the track's NOTE, so set NOTE (or TUNE) for the
octave. Each line is written as trigs, the trig NOTE, and ACNT/SLDE
p-locks (on as a lock; off as no lock, or an OFF lock if the Sound has the
switch on).

What it leaves alone and what to know:

- steps past the track length, and steps with a trigless lock;
- the other p-locks of a trig that stays; a trig that the generator removes
  loses its p-locks, as a trig cleared by hand does, and UNDO brings back its
  trig, NOTE, ACNT and SLDE but not those other locks. For a complete way
  back, save the pattern first (FUNC + YES) and reload it (FUNC + NO);
- every write is read back; if the OS refuses one (a full lock pool, for
  example), every step written so far is put back and the screen says
  COULD NOT APPLY.

The generator's behaviour (density, accent and slide chances, a mutation that
keeps most of the line) was inspired by Iftah's "Sting" Max for Live device.
The code is written from scratch: no code, table or data of Sting's is used.

## Accent

An accented step (ACNT on) does what the original circuit does:

- it forces the filter envelope's decay short and snappy, whatever DEC says;
- the envelope, scaled by ACC, charges an "accent capacitor" that pushes the
  cutoff up (up to 30 semitones) and the level up (up to about +9.5 dB);
- the capacitor charges faster than it leaks, so accents on steps close
  together do not let it discharge, and their sweep rises from note to note;
  as on the 303, more resonance makes the capacitor slower, for a deeper
  "wow".

## Slide

A step with SLDE on glides from the sounding note to its own pitch, over SLD,
and does not restart the filter envelope or the accent (legato). The stock
AMP envelope still restarts on every trig in this version; for a legato line,
use an AMP envelope that holds through the step.

## How it is built

- `engine.c`, `engine.h`: the voice, in portable integer C (no FPU, no
  64-bit arithmetic, a few divisions per block, none per sample). The
  oscillator is Q14; the filter (four trapezoidal stages, its loop solved
  per sample with coefficients computed per block) and the three
  high-passes (44 Hz in, 150 Hz in the feedback, 24 Hz out) run in Q22.
- `tables.h`: pitch, cutoff and decay tables, generated by
  `tools/gen_tables.py` from plain formulas (nothing from any firmware).
- `audio.c`: the AUDIO glue, on SP WAVETBL's pattern: the native update
  prepares declick and gains, the engine writes the block, then the stock
  declick, gain and mix. Control 6 (ACNT) is read and its word (the native
  drive's mix) is written back to 0 every block.
- `main.c`: the descriptor and the three SYN pages.
- `gen.c`, `gen.h`: the generator, in portable integer C with no firmware
  calls (tested on the host).
- `generate.c`: the GEN page's menu, a module in the bank. It is built on SP
  SLICE's allocation menu (the same view gate, keys and drawing) and writes
  through the OS's own track model setters (trig on `40029faa`, trig off
  `40029f32`, NOTE `4002817a`) and the SYN view's lock calls
  (`syntakt/pattern.h`).

## Tests

```bash
python tests/test_acid_st.py --coldfire --out out/<new folder>
```

Builds the engine for the host and checks the output bound under random and
extreme controls, that the cutoff opens the filter, that an accent is louder,
that consecutive accents climb, that DEC keeps the filter open longer and
that a slide glides. `--coldfire` also builds it with the bank's flags,
runs it in Unicorn's ColdFire V4e and compares it with the host bit for bit
(it needs `unicorn` and `m68k-elf-` binutils and GCC on the path, or the
prefix in `ACID_CROSS`). Cost there: about 9,700 instructions per 32-frame
block on average, 10,500 at worst (instructions, not cycles): about twice
SP GRAIN. To be optimized once the sound is settled.

```bash
python tests/test_acid_gen.py --out out/<new folder>
python tests/test_acid_gen_native_emu.py --bank <bank>.smz4 --core <core build folder>
```

The first builds the generator for the host and checks the scale, the range,
each control, the seed, slides only after trigs, long tracks and MUTATE. The
second runs the bank's menu in Unicorn's ColdFire V4e against OS 1.42's own
track model setters, trig reset and lock calls (with the core's ID
translation) on fixture pattern memory: GENERATE, MUTATE and UNDO on tracks
of 7 to 64 steps with and without a scale, the steps it must leave alone, a
refused lock that rolls back, the drawing, and where the menu must not open.
