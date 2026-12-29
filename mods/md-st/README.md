# MD MACHINEDRUM for Syntakt (prototype)

## The same sound for less AUDIO CPU (0.5.1)

The loops that cost most are rewritten; every voice plays the same words as 0.5.0.
`tests/test_md_st_same.py` compares the two, one track a voice, in analog-emu.

| voices | change | instructions a block, one track |
|---|---|---|
| TRX-RS | its filter's two accumulators are the EMAC's own | -27 % |
| TRX-CP, MA, CB, CH, OH, CY, CL, SD | the shared filters in assembly (`audio/native/trx-kernels.c`) | -12 to -2 % |
| EFM-CY | its operator loop in assembly | -6 % |
| PI-RC, CC, HH | the coupling's tap loop | -4 % |

The other 17 voices run the code they had. Estimated for eight equal tracks in the full
bank (analog-emu's words and cache misses; the model is up to 6 points off): TRX-RS -10
points of AUDIO, MA -7, CP -6, CY -5, CB and OH -4, EFM-CY -4, CH -3, CL -2. A voice whose
code did not change moves by up to 4 points either way with where the bank puts it, so
the 1 to 3 points of the PI metals are within that. On a unit (System info's A / APK), between an earlier
bank and one with 0.5.1 and [Chain fast](../chain-fast-st/README.md), whose part is in the
difference: eight TRX-RS 56 / 70 to 44 / 57.

## The note tunes the voices (0.5.0)

Until 0.4.3 `md_update` ignored its pitch, as the Machinedrum has no notes: only PTCH
tuned a voice. Trig NOTE, KEYBOARD mode, MIDI notes, ARP, POLY, Microtune and the pitch
of Performance FX reach a machine through that argument, so none moved an MD voice.

Now **C4 is the voice as its PTCH knob has it**, word for word as in 0.4.3, and another
note moves it from there by the interval, also while it sounds. A pattern whose MD trigs
are not on C4 sounds different from 0.4.3.

- **How.** Each voice's oscillator steps are multiplied by 2^((pitch - 60) / 12) where
  the voice makes them from its knobs (`audio/native/md_note.h`; the edits are in
  `tools/md_port.py`, `NOTE`). `md.c` has them made again only when the pitch moves.
- **What follows.** The 24 voices with PTCH. A second oscillator with a knob of its own
  follows too (TRX-CL's TUNE, EFM-RS's SPTC). A TRX voice's sweep (RAMP, BUMP) keeps its
  size in Hz, as when PTCH is turned, and so do fixed filters (TRX-CB, TRX-RS).
- **What does not.** TRX-CP, CH, OH, CY, MA and PI-MA have no PTCH.
- **Limits.** PI-RC, CC and HH are delay lines: they move only as far as PTCH does, an
  octave each way from 64. The other PI voices stop at PTCH 127's end of the range
  (an octave over 64), and a low PTCH with a low note is only near the interval.
- **Cost** (analog-emu, one track, instructions a block): about 28 more with a held
  pitch, any note. With the pitch moving every block 50 to 350 more for most voices,
  about 700 for EFM-BD and PI-MT and 1,160 for PI-RS, the most.

`tests/md_st_note.c` checks it. **Not checked on a unit.**

## The voice list's encoder takes 8 steps a voice (0.4.3)

Until 0.4.2 the voice list moved one voice for every encoder event, whatever its
size (`stp_enc_global` in the shared `<syntakt/subtype-picker.h>` used the sign
of the event's delta), which the owner found too fast on the unit. Since 0.4.3 an
encoder moves the cursor one voice per 8 raw encoder steps, counted as the
samplers count their discrete choices (`mods/samplers-st/input.c`): the event's
signed step count, without acceleration and whether or not the encoder is
pressed. An event counts its whole distance; a reversal, and opening the list,
drop the partial voice. UP/DOWN and FUNC+UP/DOWN are unchanged. SY MnM's list is
the same code (SY MnM 0.9.2).

**Not checked on a unit:** the feel of 8 steps a voice. `STP_ENC_STEPS` in
`subtype-picker.h` (default 8) is the one number to tune there.
`tests/md_st_picker_check.c` checks the steps, the whole-distance event and both
resets; it fails on 0.4.2.

## TRX and PI without high artifacts, TRX-MA and PI-ML's partials (0.4.2)

A/B recordings against a Machinedrum (2026-12-21) found high artifacts on
TRX-BD, SD, XT, XC and B2, and a thinner TRX-MA. Below 3 kHz the voices matched
the Machinedrum within tenths of a dB; mdkit's own renders were clean.

- **The TRX output stage** (`md_trx_linear_out`, `audio/md.c`) resamples, halves
  the level and removes DC in one loop. Since 0.4 its DC blocker moved once a
  32-sample block, so the correction it subtracted was a 1.5 kHz staircase that
  followed the signal: lines at 1.5, 3, 4.5 kHz ... ± the voice's pitch, about
  44 dB under it, heard on the low sine voices. The blocker now follows every
  sample, with the stock filter's coefficient (twice 0x000ab845 a sample): those
  lines fall from -50 to -123 dB in analog-emu, for about 70 instructions a block
  per TRX track. `tests/test_md_st.py` checks it (`tests/md_st_trx_out_bench.c`).
- **TRX-MA's room branch** used a shortened EMAC filter since 0.4 (V23-P), 25 dB
  low below 1 kHz. It now runs mdkit's filter, as the C build always did, its
  output mdkit's: about 430 more instructions a block on MA tracks only.

On the unit (2026-12-21) the TRX voices sound like the Machinedrum's recordings, and
eight TRX-MA tracks, the heaviest change, run at 80 % CPU A.

TRX-SD still has less top above 11 kHz than the Machinedrum: mdkit's model does
too, so the port is not the cause.

The same recordings of the nine PI voices (2026-12-21), with analog-emu's captures
of the voices as built (they match the unit's recordings band by band), gave:

- **The PI voices' DC blocker** (`md_voice_filter_highpass`, `md_voice_filter_gain`)
  moved once in eight samples: lines at 6 kHz ± the voice's partials, about 60 dB
  under it on the unit. It now follows every sample, as TRX's does (about 40 more
  instructions a block per PI track but PI-MA, which keeps the stock filter).
  `tests/test_md_st.py` checks both functions.
- **PI-BD, MT and ML** run their bodies at a quarter of 44.1 kHz. md_render drew
  straight lines between those words at 11,025 Hz, and PI-BD sharpened them
  (`MD_PI_AIR`'s edge): images at 11,025 Hz ± the partials, 15 to 35 dB above
  mdkit's top, the hiss the recordings have. Each word now gets a midpoint from the
  four around it, (-1, 9, 9, -1) / 16, and the three voices give words at 22,050 Hz
  (`native/pi_quarter_out.h`, MT and ML moved from `MD_RATE_QUARTER` to
  `MD_RATE_HALF`): those images fall 20 to 40 dB, under mdkit's own top; the voice
  is one quarter-rate word (91 µs) later. PI-BD costs what it did, PI-MT about 350
  more instructions a block.
- **PI-ML** left out modes 2 and 4 (`PI_STRUCT`); at its load values one of them is
  its loudest partial (743 Hz), so it sounded off pitch. It keeps all eight now,
  and loads with DEC 64, the Machinedrum's value (it was 54). PI-ML costs about
  570 more instructions a block with the output above.

- **PI-RC, CC and HH's lines** (`native/pi_metal_half.c`): each of the four coupling
  lines (63, 54, 44 and 33 samples at the load values) reads through a one-pole that
  adds a sample; at half rate it adds two, and D / 2 was rounded down: the lines were
  1 to 2 samples long and the partials 3 to 6 % low, heard as off pitch. A line is
  now D / 2 rounded toward zero (odd lines exact, even ones a sample long), at no
  cost. Several partials land on the Machinedrum's; others, from what the half-rate
  form leaves out, do not.

Not changed, each with its reason:
- **PI-SD, RS, RC, CC and HH** run the whole voice at 22,050 Hz (`MD_PI_HALF`), so
  they have nothing above 11 kHz and less from 7 kHz: duller than the Machinedrum,
  and RC, CC and HH keep partials of their own. At 44.1 kHz they match it
  (analog-emu), but cost about 9,600 (SD) and 12,300 (RC, CC, HH) more instructions
  a block per track, several times what they cost now.
- **PI-MA** is mdkit's word for word; mdkit's model is the one that differs from
  the Machinedrum (more low end), so the port is not the cause.
- **PI-BD, MT and ML** keep their quarter-rate bodies: what they lose above 5 kHz
  needs a body at twice the rate.

The spectrum test (`tests/md_st_voice_spectrum.c`) changed with them, on the user's
decision (2026-12-21):
- **PI-BD, MT and ML**: their 10 kHz band, which 0.4.1's images filled near mdkit's
  level, is now empty, 20 to 32 dB under mdkit's. From 5.5 kHz up (`ONE_SIDED` in
  `tests/test_md_st.py`) a band may be quieter than mdkit's but not more than 2 dB
  louder, mdkit's counted as at least 30 dB under its top band; below, the two-sided
  limits stay. Over the 60 cases 0.4.2 goes 0, 0 and 1.25 dB over mdkit there, 0.4.1
  12.2, 2.6 and 9.2 dB. A negative control renders PI-ML with 0.4.1's straight lines
  between quarter-rate words (`-DQUARTER_LINEAR`, 7.7 dB over) and must be refused.
- **PI-RC, CC and HH**: the lines above move the bands mdkit's broad sweep measures:
  worst band 19.0 to 20.4 dB (RC), 20.9 to 22.6 (CC), level 3.30 to 3.52 dB (HH);
  medians 11.6 to 10.2, 9.3 to 9.4, 15.7 to 16.0 dB. The limits are now 20.5 and
  22.7 dB, HH's level 3.6 dB.

## The native drive stays dry (0.4.1)

A machine's control 6 is stored in Sound word `1a`, which the stock AUDIO
interrupt copies every block into row word `28`, the native drive's dry/wet
mix (docs/MACHINE-REFERENCE.md, control 6). A voice whose seventh control was
above 0 was mixed with the native drive's clipper. The update now reads the
controls and then writes the row word back to 0 every block, as SP GRAIN and
the SP samplers do. Voices with a seventh control sound without that clipper
now; the others do not change.

## Eight-track playback (0.4)

This version removes MD's estimated admission limit and renders every loaded
voice on each AUDIO block. Hardware tests covered individual PI types, mixed
PI and TRX kits, and a kit with one of each EFM type. Triggering several tracks
at once is part of the playback test. See [WORK.md](WORK.md) for the patterns
and measurements.

EFM-BD, XT, CP and RS synthesize at 22.05 kHz with phase and decay steps
scaled for that cadence. The AUDIO callback interpolates to 48 kHz. SD, CB,
HH and CY match the previous bank's 32-bit DSP output in the dense kit
capture. The selected PI and TRX kernels also use reduced-rate stages where
needed. The generated mdkit port is reproduced by applying the maintained
`tools/md-native-optimizations.patch` during regeneration.

## A voice loads its own knobs (0.3)

**A chosen voice's knobs.** YES in the voice list now also sets the voice's
eight knobs to the values a Machinedrum gives that machine in a new kit
(`md-load.h`, read from photographs of a Machinedrum SPS-1UW+), through the
same native edit as a turned knob. A knob turned afterwards stays. The PTCH
of PI-BD, PI-SD, PI-MT, PI-ML and PI-RS now shows centred, -64..63, as on the
Machinedrum (PI-MT loads at -42); the Sound still stores 0..127 (64 more), which
is what the voice reads. TRX-XC and TRX-B2 come from values given by hand; TRX-MA and
TRX-CL keep mdkit's defaults until theirs are known.

## Subtype list during a held trig or live REC (0.2)

The subtype list's confirmation and its deferred TYPE edit refuse while a
trig is held or live REC runs. Their getters were swapped
(`<syntakt/subtype-picker.h>`): a held trig still refused, by luck, but live
REC never did. They are now `400c3582` (trigs held within the track length)
and `400c3062` (live REC); see the SP machines 1.6.1 notes and
`tests/test_st_sampler_natives_emu.py`, which pins them.

Machine type **70**, **MD MACHINEDRUM** (short name **MDRM**), category 10,
rank 15. One machine holds Machinedrum voices, so the Machinedrum costs one
machine type, not one per voice: selecting the machine shows the list of voices,
and the one chosen stays on the track (below, "Pages").

This prototype has 30 voices: every voice mdkit has (13 TRX, 8 EFM, 9 PI). Built
with `MD_ST_EXACT`, all but EFM-BD are mdkit's output word for word; EFM-BD is a
fixed-point port of a model (below, "EFM-BD"). As the bank builds them, most voices
take a few cheaper products that are not (below, "Approximate forms"): their error
against mdkit stays under -85 dBFS.

| TYPE | voice | knobs |
|---|---|---|
| 0 | TRX-BD | PTCH DEC RAMP RDEC STRT NOIS HARM CLIP |
| 1 | TRX-SD | PTCH DEC BUMP BENV SNAP TONE TUNE CLIP |
| 2 | TRX-XT | PTCH DEC RAMP RDEC DAMP DIST DTYP |
| 3 | TRX-CP | CLPY TONE HARD RICH RATE ROOM RSIZ RTUN |
| 4 | TRX-RS | PTCH DEC DIST |
| 5 | TRX-CB | PTCH DEC ENH DAMP TONE BUMP |
| 6 | TRX-CH | GAP DEC HPF LPF MTAL |
| 7 | TRX-OH | GAP DEC HPF LPF MTAL |
| 8 | TRX-CY | RICH DEC TOP TTUN SIZE PEAK |
| 9 | TRX-MA | ATT SUS REV DAMP RATL RTYP TONE HARD |
| 10 | TRX-CL | PTCH DEC DUAL ENH TUNE CLIC |
| 11 | TRX-XC | PTCH DEC RAMP RDEC DAMP DIST DTYP |
| 12 | TRX-B2 | PTCH DEC RAMP HOLD TICK NOIS DIRT DIST |
| 13 | EFM-BD | PTCH DEC RAMP RDEC MOD MFRQ MDEC MFB |
| 14 | EFM-SD | PTCH DEC NOIS NDEC MOD MFRQ MDEC HPF |
| 15 | EFM-XT | PTCH DEC RAMP RDEC MOD MFRQ MDEC CLIC |
| 16 | EFM-CP | PTCH DEC CLPS CDEC MOD MFRQ MDEC HPF |
| 17 | EFM-RS | PTCH DEC MOD HPF SNAR SPTC SDEC SMOD |
| 18 | EFM-CB | PTCH DEC SNAP FB MOD MFRQ MDEC |
| 19 | EFM-HH | PTCH DEC TREM TFRQ MOD MFRQ MDEC FB |
| 20 | EFM-CY | PTCH DEC FB HPF MOD MFRQ MDEC |
| 21 | PI-BD | PTCH DEC HARD HAMR TENS DAMP |
| 22 | PI-SD | PTCH DEC HARD RING TENS RVOL RDEC |
| 23 | PI-MT | PTCH DEC HARD HAMR TUNE DAMP SIZE POS |
| 24 | PI-ML | PTCH DEC HARD TENS |
| 25 | PI-MA | GRNS DEC GLEN SIZE HARD |
| 26 | PI-RS | PTCH DEC HARD RING RVOL RDEC |
| 27 | PI-RC | PTCH DEC HARD RING AG AU BR GRAB |
| 28 | PI-CC | PTCH DEC HARD RING AG AU BR GRAB |
| 29 | PI-HH | PTCH DEC CLSN RING AG AU BR CLOS |

The labels are mdkit's. The user measured the TRX and EFM voices on a unit (banks
0.6 to 0.13); the PI voices after PI-SD and EFM-BD had not run there by then. Later
unit results are under "Not done" below and in [WORK.md](WORK.md).

## Credits

The voices are **[mdkit](https://github.com/soejrd/mdkit)** by Soejrd: the
Machinedrum's TRX, EFM and PI machines in standalone C99, dedicated to the
public domain under **CC0 1.0**. `mdkit/` is mdkit's `src/` and `include/` at
commit `96157fe` (2026-10-22), unchanged, with its `LICENSE`, `NOTICE` and
README (`mdkit/UPSTREAM-README.md`). Everything Synfact adds to them is
generated from that copy and marked "Synfact" where it changes a line.

mdkit and this machine are not made, affiliated with or endorsed by Elektron.
*Machinedrum* is Elektron's name, used only to say what the voices model.
mdkit's sources carry words that come from the Machinedrum (the knobs'
control-word tables and some of its ROM curves); they are here as mdkit
publishes them.

## Pages

- **The voice list.** Double-tap SYN for the machine selector; YES on MD MACHINEDRUM
  shows the list of the 30 voices ("CHOOSE A TYPE") over it, on the voice the track has:
  an encoder moves the cursor one voice per 8 raw steps, UP/DOWN one voice (FUNC+UP/DOWN:
  a page), **YES** loads MD MACHINEDRUM with that voice (a track with a voice or without),
  **NO** goes back to the machine list (another NO closes it, as always). This is the
  shared subtype picker (`<syntakt/subtype-picker.h>`,
  [docs/SUBTYPE-PICKER.md](../../docs/SUBTYPE-PICKER.md)), SY MnM's too. Every MD
  subtype is selectable on each digital track.
- **The voice's name.** Arriving at an MD track's SYN page (from another page,
  another track or the machine selector), or loading a voice, shows the voice's
  name in a box in the middle of the screen for about a second (the picker's).
- **SYN 1**: the voice's eight knobs, 0 to 127, under the voice's own names.
  The labels follow the voice of the Sound on screen (`main.c`: the core reads
  a control's label through its pointer each time it draws it, and `idle`
  refills the buffers). A voice has 3 to 8 knobs (the table above); the places
  past its last one are empty (the machine's draw paints them over) and their
  encoders are taken, so no value or popup changes: md.c sends a voice its own
  controls only (`tests/md_st_spare_knobs.c` checks it).

The voice (TYPE in the table above) is a ninth control on no page and a configuration
control (`ST_MACHINE_CONFIG_PARAMETER`, core 2.3.1 and up): a Sound keeps it, it cannot be
locked or modulated, it is no destination, and FUNC+NO's SYN reload keeps it. Its default
is the first voice; an older Sound's "none chosen" (TYPE 30) shows and plays as the first
voice. YES with a trig held, or while recording, does nothing (the edit would be a lock).
A Sound's first knob values are the first voice's defaults.

**Testing high CPU loads.** The picker offers every MD voice. All configured MD tracks
render even when the estimated load exceeds the former budget, so overload is audible
during testing. The historical voice weights and hardware readings are in [WORK.md](WORK.md).

## How it sounds on the Syntakt (`audio/md.c`)

- **The voice is taken at a note.** A track changes voice when it is triggered.
  A knob reaches the voice through mdkit's own control clock, which applies it
  at the voice's next block: a turned knob glides to its value (a quarter of the way every 12 blocks,
  as in mdkit), and a note plays its knobs as they are from its first block, as the
  Machinedrum's sequencer gives a p-lock, or a Sound lock that brings another voice
  (`md_snap`).
- **The note tunes the voice from its PTCH (0.5.0).** C4 is the voice as PTCH has it;
  see [the section above](#the-note-tunes-the-voices-050). The stock TwinShot update
  still gets a fixed C4 (`60 << 16`): its reader is off.
- **44.1 kHz.** Each voice runs at the Machinedrum's rate, block by block, and
  the track resamples to 48 kHz. Full-rate voices use Hermite or linear
  interpolation depending on the voice. The reduced-rate paths interpolate
  the synthesized endpoints in `audio/md.c`.
- **Always rendered.** A loaded voice renders every block, including before its
  first note and after its tail. This keeps the synthesis state advancing during
  transport stops and quiet passages.
- **The track chain.** As the sample machines do, the stock TwinShot update sets
  up the track's gain and AMP, and the four stock calls of the TwinShot render
  take the machine's PCM through the track (`mods/samplers-st/audio/sampler.c`).
  The Syntakt's filters, drive and AMP follow as for any machine.
- The voices are mono, at full scale (24-bit words to Q31): their level beside
  the stock machines has not been heard.

## How the voices are built for the Syntakt

The AUDIO CPU is an MCF54415: EMAC, no FPU, no 32x32->64 multiply, no libgcc in
the bank. mdkit models the Machinedrum's DSP56303 in integers (24-bit words, a
56-bit accumulator in a `uint64_t`), with a few functions in double precision.
`tools/md_port.py` writes `audio/voices/` from `mdkit/`, per voice:

1. **The accumulator helpers** (`mid`, `add`, `mpy`, `acc_to_word`...) call
   `audio/voices/md-acc.h`, which keeps the same 56-bit values as a signed
   32-bit high word (bits 24..55) and a 24-bit low word: A1 is a mask and a
   56-bit wrap is a 32-bit one.
2. **The double-precision functions** the recipe names (the sines, the fitted
   curves, the TRX model memory, PI's ROM) read tables: those functions evaluated
   on the host by the voices' own code (`tools/md-tables.c`), identical tables kept
   once (`audio/md-tables.c`). A function that depends on its argument only through
   a key (TRX-CP's room decay, `raw >> 8`) is read at the key, and the host proves
   f(x) = table[key(x)] for every x it can take; a computation written inline (TRX-CL's
   decay, EFM-XT's pitch and decay tables, EFM-HH's and EFM-RS's two pitch
   polynomials) is read at its statement. The TRX voices share one model memory (its
   256 offset words and 8,192 cos/exp words are the same in all of them). A sine is
   kept as a quarter wave and one range of exceptions, and the voices' three sines
   differ only by rounding, so one quarter is kept and the other two are it less the
   bits of a 1 KB bitmap. 119 KB of tables in all.
3. **The render** writes the voice's words as `int32_t`; the float one stays for
   the host.
4. **Native blocks** (`NATIVE` in `md_port.py`, `audio/native/`): the hot
   functions of a voice rewritten in plain integers, each file saying why it is
   the same: the DSP's address registers become fixed indices, "mac a,g then sub
   mpy b,g" one product of g and a - b, three MACs into one state one
   accumulation, a 48-bit phase its two 24-bit halves, a bus the modes add into
   a local array. TRX-BD's block and control clock, EFM-SD's render and clock
   (a control at its target is not computed again, and the coefficients are
   rebuilt only when a control changes), PI-SD's block, modes, delays, modulo
   addressing and control clock; the renders or cores of EFM-XT, CP, RS, CB and HH
   in EFM-SD's scheme, TRX-SD's tone, TRX-CL's scan, the PI voices' modal excitation
   (a ROM read between two words at a 48-bit phase), TRX-SD's and TRX-MA's blocks
   (each loop a word plus products: one read of the EMAC and a limit). TRX-CY, CH and
   OH's metal source goes by runs in which no square changes sign, its six limited adds
   composed into one (limit(limit(x + C) + c) is one limit of x + C + c). The TRX
   metal and CP filters keep in registers, signed, what mdkit's loops read back of
   their own writes (the input window, the last outputs, the history pair). In the PI
   voices `MAC_DIFF` writes "mac a,k then sub mpy p,k" as one product of a - p.
5. **The EMAC** (`audio/voices/md-native.h`). In fractional mode (MACSR 0x20,
   truncating, not saturating), with the words shifted left by 8 and 6, a MAC
   adds floor(x*y / 2^9) and a read gives the product's high bits, floor(x*y /
   2^17); a 32-bit `muls.l` gives its low 32 bits, and the two together are the
   whole product, exactly (the read is short of the true value by less than
   2^17 + 2^9 a product, which the low bits make up). So "multiply and keep the
   high word" is mac, movclr and a shift; a full 48-bit product, a rounded one
   (mpyr) and a sum of two or three products are exact too, and no read can
   overflow. `md_emac_begin`/`md_emac_end` (`md.c`) set the mode and give the
   stock code back MACSR, ACC0 and ACCext01 as they were.
6. **The self-test** (`md.c`). The first update compares every EMAC primitive with
   its C form on fixed and pseudo-random words. If any differs the machine stays
   silent: a unit whose EMAC is not what the emulator models would play wrong
   words. (Up to bank 0.7 a copy of the voices built without the EMAC ran instead;
   it cost as much AUDIO memory as the voices themselves and was dropped once a
   unit had passed: a bank that forced the EMAC without the test measured the same
   CPU as one that tested it.)
7. **The control clock** of TRX and PI is in integers (their floats only hold
   1/128ths); EFM's stays in float32, a few operations every 12 blocks, through
   `audio/md-runtime.c` (IEEE binary32 and the 64-bit multiply by their libgcc
   names).

### EFM-BD

mdkit's EFM-BD is not the Machinedrum's DSP code but a model of it in double precision
(two sine operators, three exponential envelopes, phases in doubles), so it cannot be
generated as the others are. `audio/native/efm_bd.c` is a port of that model written by
hand (`HAND` in `tools/md_port.py`): mdkit's control clock in float32, its own 2^x
polynomial, the envelopes in Q31 (a base times its decay's power, one rounding a block),
the decays as 1 - decay in Q37, phases in Q15.17, the sine from TRX-BD's table.

It is **not word for word**, and cannot be: its FM feedback (MFB) has a loop gain past 1
from MFB about 21, so any difference from mdkit's doubles grows sample by sample there.
`tests/md_st_voice_model.c` checks instead, over 60 random scenarios each: the three
envelopes within 1e-5 of mdkit's (relative, or 1e-6 absolute below 0.1; measured 1.1e-6);
and without feedback the first 2048 samples of a note at 90 dB signal to error or better
(measured 95 dB) and each operator's phase within 1e-5 of mdkit's over a second (measured
8e-7, about 0.001 cent).

### Approximate forms

To fit more tracks, a voice may take forms that drop the last bits of a few
computations (`MD_ST_APPROX` in `audio/voices/md-native.h`; `APPROX` in
`tools/md_port.py` says which voice takes which; `-DMD_ST_EXACT` turns them off):

- `mid`: a rounded product, or the word of a sum of two, from the EMAC's read alone,
  without the 32-bit products that make it exact (short by a unit at most).
- `floor`: md-floor.h's words of a filter likewise.
- `sine`: the sine quarter without its fix word and its minus bit (1 LSB).
- `acc` (`MD_AP_ACC`, `md-acc.h`): a product into an accumulator from the read alone:
  A0 keeps the read's 6 bits below the word (2^-6 of an LSB) plus half a unit, so that
  the error has no mean. Where an accumulator starts a block from a word and only its
  word is read (the PI voices' modes and delay lines, `pi_modal_filter.c`, `pi_modes.c`,
  `pi_delays.c`), it is one 32-bit word, floor(acc / 2^18), stepped by the read and by a
  unit every other sample.
- `fm` (`MD_AP_FM`, EFM-SD, XT, RS, CB and HH): the FM operators' 48-bit phases as one
  32-bit word, the top bits of the 39 the sine reads (`native/efm_fm.h`): the phase
  plus its modulation is one add, the sine's index a shift; a step floor(x y / 2^k)
  comes from the EMAC's read alone; the rounded MAC is the read's; the sines are their
  quarter as it is (as `sine`). Each phase is off by under 2^-31 of a turn a sample.
- `struct` (`MD_AP_STRUCT`, every PI voice but PI-MA; `PI_STRUCT` in `md_port.py`): the
  PI voices' structural forms. Each leaves out the modes that weigh least on its sound
  (`MD_PI_SKIP_MODES`: PI-SD and RS modes 4, 6 and 7; PI-MT 2 and 4
  to 7; PI-BD 2 to 7). PI-SD, RS, MT and BD run their three delay lines at half rate
  (`pi_delays.c`, `pi_mt_block.c`, `pi_bd_block.c`); PI-SD and RS limit their bus of modes
  once, after the last mode, and keep the noise filter in one word (`pi_modes.c`); PI-BD's excitation,
  coefficients, modes and hammer filter take `acc` and `mid`; PI-RC, CC and HH's metal
  filter takes its products from the read, its accumulator in one word, and the four
  products before each stored word as one read (`pi_metal.c`); the metal's EMAC operands are
  shifted once, with the words' sign extension in the shift, and its delay loops test the
  limits once a sample and use straight pointers (the same words).
- `MD_PI_HALF` (with `struct`; PI-SD, RS, RC, CC and HH, `PI_STRUCT_DEFINES`): the whole voice
  at 22.05 kHz, 16 samples a block, its 16 words made the block's 32 (each sample and its mean
  with the one before). Each stage takes its two-step form: one-poles 2 g - g^2, the modes' and
  the feedbacks' poles squared, the excitation's phase and window stepping two samples, the
  delays halved, decays squared and steps doubled (`pi_sd_half_*.c`, `pi_rs_half_block.c`,
  `pi_metal_half.c`). The metal's three filters take their rows from
  `native/pi_metal_half_rows.h` (`tools/pi_metal_half_rows.py`: poles and zeros squared, those
  above 11 kHz put at 11 kHz, the power under 11 kHz kept). What is above 11 kHz is gone: PI-SD
  and RS pass the spectrum test; PI-RC, CC and HH do not (their 10 kHz band is 4-17 dB down) and
  were approved by ear, with their own limits (`SPECTRUM_LIMITS`).

Dropping A0 altogether was tried first and broke the filters and phases of most voices
(a floor at every product is a bias the recursions add up). Under `acc` the products that
stay exact take the `_x` forms: a voice's coefficients, made once a block (`ACC_EXACT` in
`md_port.py`: the modes' frequencies and dampings took the approximation at -60 to -90
dBFS), an address made from A0 (PI-RC, CC, HH's `metal_activate`), PI-RC, CC and HH's
fourth-order metal filter (-27 dBFS with it), EFM-SD's phase step, the PI noise filter
(its level feeds a threshold) and the TRX filters' coefficients. They were found product
by product, each approximated alone against mdkit.

Each voice was measured against mdkit over 60 scenarios (`tests/md_st_voice_ser.c`, the
error's RMS level): the forms are kept where the error stays under -85 dBFS, which is why
EFM takes no sine change outside `fm` (its FM feedback amplifies one LSB), EFM-CB and CY no `mid`, and
TRX-CP's `cp_filter6` keeps the exact floor (`MD_CP6_EXACT`; -35 dBFS with it), and PI-BD
takes no `acc` in its modes or its hammer filter (`MD_MODAL_EXACT`: its long low modes
amplify the read's error to -72 dBFS). Voice errors as built: -89 dBFS (TRX-MA) to below
-150 dBFS.

`fm` and `struct` are the exceptions: `fm` was taken so that one instance of each of
these voices fits next to seven SY SWARM (the heaviest stock machine), `struct` so that
one instance of each PI voice fits in 15 % of AUDIO CPU. A left-out mode changes the
waveform outright; with `struct` PI-ML is within 0.78 dB of level and 5.0 dB in every
band, PI-SD 0.29 and 2.3 dB, PI-RS 0.77 and 3.4 dB, PI-MT 0.96 and 3.7 dB, PI-BD 0.03
and 1.2 dB, PI-RC 0.57 and 4.6 dB, PI-CC 0.40 and 2.3 dB, PI-HH unchanged. Under `fm`, with MOD (or feedback) high, an operator's
pitch follows its modulator's words so closely that any change, however small, puts the
waveform elsewhere after a few milliseconds. These voices are compared by what is heard
instead (`tests/md_st_voice_spectrum.c`): each scenario's level within 1.5 dB of mdkit's,
and its third-octave bands (those within 30 dB of the loudest) within 12 dB. As built:
bands within 0.2 dB (EFM-SD, RS), 0.7 (CB), 2.8 (HH), 8.5 (XT, one scenario with MOD and
feedback high); levels within 0.5 dB. A 16-bit half-period sine was tried first: 2 to 5 %
fewer instructions, but 32 KB the AUDIO reserve does not have, and bands up to 10 dB off.

To change a voice or add one: edit the recipe (`VOICES`, `NATIVE` in
`tools/md_port.py`), then

```bash
python mods/md-st/tools/md_port.py           # needs $LLVM_MINGW_BIN (docs/SETUP.md)
python tests/test_md_st.py                   # host steps: $LLVM_MINGW_BIN; 6: $SGDK_BIN + unicorn; 7: also $MD_CFBENCH
```

`tests/test_md_st.py` checks the generated files are current; the runtime against
the host's arithmetic; every `md-acc.h` helper against mdkit's; every voice word
for word against mdkit's own code (60 scenarios, then each knob swept 0 to 127 with
the others at 0, 64 and 127: 8 to 16 million samples a voice), built so that a table
read outside its table fails the test (`MD_ST_DOMAIN_CHECK`); `md.c`
on the host; each voice built without the EMAC in Unicorn; and, with
`MD_CFBENCH` set to analog-emu's `cfbench` (a ColdFire V4e interpreter with the EMAC), each voice and
one track built as the bank builds them, with the EMAC, whose words must hash as
the host's, and the self-test, which must pass. Unicorn is not used for the EMAC:
its integer mode loses the extension bytes and its fractional mode does not
compute what the MCF5441x reference manual says. analog-emu's ColdFire core
models the EMAC on its physical registers, as that manual does.

## Cost

Instructions per Syntakt block (32 frames at 48 kHz) of one sounding track, the
voice with its resampler and glue, knobs `100 40 64 20 90 10 64 30`
(`tests/test_md_st.py`). Instructions, not cycles, and not the unit's CPU: a block
is about 166,000 cycles of the AUDIO CPU, and the stock engine uses 43 % of it in
STOP (docs/MACHINE-REFERENCE.md).

| track | first port | exact, C (Unicorn) | exact, EMAC (analog-emu) |
|---|---|---|---|
| TRX-BD | about 20,000 | 10,949 | 7,768 |
| EFM-SD | 24,858 | 18,675 | 11,497 |
| PI-SD | 123,221 | 71,364 | 32,327 |
| EFM-BD | 19,255 (port) | - | 6,538 |

Every column is mdkit's output word for word, the EMAC track too (its hash is
the host's), except EFM-BD's (a port of a model, above): its first port, at 19,255,
spent a third in float32 rebuilding the coefficients twice a block; they and the decays'
powers are now rebuilt only when the control clock moves. The resampler and the glue
are about 1,800 instructions per track block. An EMAC form of the resampler (four mac.w an output) measured
slower than the C one and was dropped. The hot loops as GCC compiles them are
already close to what this arithmetic needs (PI-SD's modes 47 instructions a
sample for three exact products, EFM-SD's operators 166 for ten, a resonator 25),
so hand-written assembly was estimated at 5 to 15 % more and not written.

**`MD_ST_FAST`** computes TRX-BD's signal products from one 16 x 16 multiply
(each word's top 16 bits) and keeps the products that feed back exact. It is not
mdkit's word for word (worst signal-to-error ratio 78.9 dB over the 60 test
scenarios; the test's floor is 70 dB) and gains nothing once the EMAC is there.
It is off; a test bank turns it on with an `md-fast.h` (`#define MD_ST_FAST 1`)
beside `md-native.h` in a copy of the folder.

## Not done

- **On a unit**: the voices play and their CPU A was read (banks 0.37 to 0.40, below); not
  yet read there: PI-CC and HH at half rate (bank 0.42; PI-RC, which they share their code with, was).
- **The voice list's encoder (0.4.3)**: 8 raw steps a voice is not checked on a unit;
  `STP_ENC_STEPS` in `subtype-picker.h` is the number to change.
- **The PI voices' cost** (CPU A over all tracks TwinShot, 37 %, one track MD; bank 0.38 read on
  the unit, the rest from the cache model fitted to those readings): TRX-XT 7 points, PI-MA 7,
  TRX-BD and EFM-CP 10, PI-ML ~14, PI-BD ~15, PI-MT ~17, and at half rate (bank 0.42) PI-SD and
  RS ~17, PI-RC, CC and HH ~18 (22 at full rate). A project of seven different stock machines
  takes about 40 points (77-78 %), leaving about 17-18 at 95 %: PI-SD, RS and RC fit there (95 %, no
  break-up). The meter is a mean over a second, not the dearest block. PI-RC, CC and HH keep the
  1,024 words of DSP delay memory they use, not the 65,536 mdkit gives them (WORK.md).
  The 30 voices fill the AUDIO reserve to 3.7 KB (bank 0.17).
- **EFM-BD on a unit**: played in a kit with the other seven EFM types on the unit
  (V32-A; the user confirmed that all eight fit together, WORK.md, "EFM synthesis
  rate after V31-C"). Not recorded: EFM-BD heard on its own, and a hardware CPU figure
  for that run. GND-SN, GND-NS, GND-IM and TRX-S2 are not in mdkit.
- **TYPE's order** is fixed at the first release (a saved Sound keeps its number);
  until then it is the recipe's order.
- **Native blocks for the voices that come after these three**; PI-SD stays the
  heaviest by far (eight resonant modes and three delay lines a sample).
