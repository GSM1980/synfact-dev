# SY ACID (Syntakt)

Version **0.7.0**, machine type **74**. Built and tested against **core 2.16.0**.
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
| | DTYP | PRE, OVDR, DIST, FUZZ, FOLD | where DRIV drives (0.6.0): PRE into the filter (the 303's input); the others a distortion after the filter |
| | DTON | 0..127 | the distortion's tone: a low-pass from about 470 Hz (0) to open (127) |

## The generator

The acid line generator that was SYN page 3 in 0.3.0 is now ACID GEN
(`mods/acid-gen-st`), its own TRIG page for every audio track. On SY ACID it
writes accents and slides as ACNT/SLDE p-locks.

## Accent

An accented step (ACNT on) does what the original circuit does:

- it forces the filter envelope's decay short and snappy, whatever DEC says;
- the envelope, scaled by ACC, charges an "accent capacitor" that pushes the
  cutoff up (up to 30 semitones) and the level up (up to about +9.5 dB);
- the capacitor charges faster than it leaks, so accents on steps close
  together do not let it discharge, and their sweep rises from note to note;
  as on the 303, more resonance makes the capacitor slower, for a deeper
  "wow".

## Drive and distortion (0.6.0)

DRIV drives the stage DTYP picks:

- **PRE**: into the filter, as on a 303 fed hot (1x to 8x; 1x to 4x before 0.6). It thickens and gets louder, the filter keeps it round.
- **OVDR**: an asymmetric soft overdrive after the filter (up to 12x): warm, even harmonics.
- **DIST**: the same curve, symmetric and much harder (up to 32x): the classic psy acid scream.
- **FUZZ**: clipped with a crossover gap (up to 40x): spitting, broken.
- **FOLD**: a wavefolder (up to 8x): overtones that move as DRIV turns; p-lock or modulate it.

After the distortion, DTON low-passes it and the output high-pass takes any
DC away. The post types make up their level (1/sqrt of the drive), so DRIV
changes the character more than the loudness (+3 dB at most). A post type
costs about 25 instructions a sample more.

The triangle (WAVE TRI) is three times as hot into the input drive since
0.6.0: a plain triangle has almost no overtones, so the filter had nothing
to sweep and it sounded dull and quiet; now it is a rounded trapezoid.

## Level
Since 0.7.0 the output has a soft limiter: straight up to 2.5 dB under full
scale, then a smooth curve that never reaches it, so LEV 127 with accent,
RES and drive at the top rounds off instead of clipping hard. The filter's
input is bounded, so RES 127 with the cutoff falling fast cannot wrap into a
tick, and the gain stops at 4.0 (it only came near at LEV 127 with a full
accent and RES).


0.5.0 raises the output by 6 dB: at LEV 127 a plain note peaks about 7 dB
below full scale and stacked accents about 2 dB below it (0.4 was 6 dB
quieter than the other machines).

## Slide

A step with SLDE on glides from the sounding note to its own pitch, over SLD,
and does not restart the filter envelope or the accent. Since 0.4.0 it is
legato all the way through: while the AMP envelope is still sounding, a slide
trig does not restart it, the native filter keeps its state, and the voice's
gain does not dip. For a 303 line, use an AMP envelope that holds through the
step (HOLD up, or a long decay). In ADSR mode, give the trig before the slide
a LEN that reaches the slide step, or its note-off starts the release first.
A slide trig after the AMP has gone quiet starts its note like any trig.

How: the AMP page's AENR (row word 41h, params[33h]) decides whether a trig
restarts the AMP envelope (40001476) and resets the native filter. The stock
code copies it from MAIN's frame every block, so on a slide trig's block the
machine writes it to 0 for that block only, and its render skips the stock
gain ramp's dip on the trig (400045a0 reads the voice's +34h).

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
- `main.c`: the descriptor and the two SYN pages.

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
prefix in `ACID_CROSS`). Cost there (0.4.0, PRE): about 7,700 instructions per 32-frame
block on average, 8,500 at worst (instructions, not cycles), down from 9,700
and 10,500 in 0.3: the filter's loop solve and the edge rounding use one
multiply where the result is not integrated by a slow filter state (the
output moves by -75 dB against 0.3's; the slow high-passes and the four
stages keep the exact two-part product). With 0.6.0's random DTYP in the mix the
mean is about 8,500 and the worst block about 10,100.

```bash
python tests/test_acid_legato_emu.py --stock "$SYNTAKT_STOCK" --out out/<new folder>
```

Runs the AUDIO glue (`audio.c`) with the engine in Unicorn's ColdFire V4e
on OS 1.42's AUDIO image, and records what the stock gain ramp and AMP stage
receive: a slide trig over a sounding note reaches neither restart, a plain
trig and a slide from silence reach both, and AENR changes for one block
only. (Unicorn does not run the stock EMAC loops faithfully, so those
routines are hooked at their entries.)

The generator's tests are in `mods/acid-gen-st/README.md`.
