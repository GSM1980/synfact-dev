# SP GRAIN (Syntakt)

Version **0.1.1**, machine type **73**. Requires **core 2.8** (the tempo
control); an older core refuses a bank with it. The grains on SYN 1 need
**core 2.11** (display marks); on core 2.8 to 2.10 the page shows the sample
and the playhead without them.

A granular sample machine after the Tonverk's **Grainer** SRC machine (Tonverk
User Manual, OS 1.5.0, appendix A.2.4): it cuts a pool sample into grains and
plays them back by density, size, position, scan, spread, pan spread,
direction and a grain window, in three modes. On the Tonverk Grainer has eight
voices of eight grains; on the Syntakt a track is one voice, so SP GRAIN plays
**up to seven grains on each track, four with PAN** (the Syntakt's AUDIO CPU:
eight tracks of seven mono grains, or of four panned grains, fit; Limits,
below). The Tonverk's Grainer filter page (LO.G,
LO.F, HI.F, HI.G, FREQ, RESO, TYPE, SPRD) is left out: the track's own FLTR,
AMP and FX follow the grains, as on every Syntakt machine.

On a unit, this README records CPU A and PK readings and cycle timings of the
grain runs, taken with test banks and measurement builds (the 71 to 87 % under
Pages, the tables under Limits and Cost). docs/MACHINE-REFERENCE.md ("The AMP on
a trig with AENR") records the click on every trig of a smooth, steady sound for
SP GRAIN and four other machines. Not recorded: how the grains sound apart from
that click, the pages and the knobs.

## Pages

The two SYN pages follow the Tonverk's knob order. SYN 2's F, G and H are
empty, as on the Tonverk.

| Page | Knob | Control | Range (default) | What it does |
|---|---|---|---|---|
| SYN 1 | A | TUNE | -24.00..+24.00 (0) | the grains' pitch in semitones, on top of the note |
| | B | DENS | 0..127 (64) | depends on MODE: RAND the chance a grain plays; SYNC the tempo division; OSC the overlap |
| | C | SIZE | 0..127 (64 = about 140 ms) | the grain's length, 10 ms..2 s, exponential; the pop-up shows ms or s |
| | D | SAMP | pool position 1..128 (1) | the sample; p-lockable; never randomized |
| | E | POS | 0..127, fine steps (0) | where in the sample the grains start, 0 its start, 127 its end |
| | F | SCAN | -2.00..+1.97 (0) | the playhead's speed from POS, in times real time; negative goes backwards; it wraps at the sample's ends |
| | G | SPRD | 0..127 (0) | a random offset around the playhead for each grain: 0 none, 127 anywhere in the sample (control 14, below) |
| | H | PAN | 0..127 (0) | each grain's random balance between L and R; above 0 the track is stereo |
| SYN 2 | A | AMNT | 1..7 (4) | the most grains sounding at once; at most 4 while PAN is above 0 |
| | B | DIR | 0..100 % (100 %) | the chance a grain plays forward; the rest play in reverse |
| | C | FADE | 1..127 (127) | how much of the grain the window covers: 1 the least (each ramp at least 16 frames), 127 all. The Tonverk goes down to 0, no window at all; here 0 clicked on every grain, so 1 is the minimum and a Sound saved with 0 plays as 1 |
| | D | SHAP | 0..127 (64) | the window's attack against its release: 0 percussive, 64 a triangle, 127 reverse-like |
| | E | MODE | RAND, SYNC, OSC (RAND) | when grains start (below) |

Control 13 (`TMPO`) is hidden: its alias `ST_MACHINE_TEMPO_PARAMETER` makes
the core send AUDIO the tempo in it (mods/core-st/README.md, 2.8.0).

**SPRD is control 14, and control 6 is hidden and always 0.** A machine's
control 6 is stored in Sound word `1a`, and the stock AUDIO interrupt copies
the Sound's words `11..1a` into the track's native parameter row, where word
`1a` is row word `28`: the native drive's dry/wet mix (docs/MACHINE-REFERENCE.md,
"After the render"). In the first test banks SPRD sat there, so any SPRD
above 0 sent the grains through the native drive's clipper, and on a stereo
track (PAN above 0) made the stereo engine run the native drive on all eight
R buffers instead of its dry path: about 8,000 instructions a block, seen on
the unit as CPU A going from 71 to 87 % when one track's PAN went up. Now the
row word stays 0: control 6 is `-` (range 0..0, on no page) and the AUDIO
update also writes 0 there every block, so neither an old Sound nor a
modulation can turn the drive on. SP GRAIN has no drive of its own.

## Screen

Both pages are drawn as the Tonverk's Grainer SRC pages (`page.c`; manual
OS 1.5.0, A.2.4). The two screens are 128 x 64 with the header on top and
the track rail on the left, so the layout carries over almost pixel for pixel.
Values show in the native pop-up while a knob turns; a p-locked control's
cell is inverted.

- **SYN 1**: TUNE in a box, DENS, SIZE, the sample's pool position
  inverted. TUNE turns in hundredths of a semitone: the box shows whole
  semitones between dots only when the value is exactly on one, else the
  hundredths (tenths past 10 semitones) without dots, so that it shows what
  plays. On the note's C and its octaves, TUNE exactly 0, +-12 or +-24
  (the default, or FUNC + the knob) lets the grains take the whole-frame
  runs, about half the cost of interpolating; an LFO on TUNE moves the pitch
  in 1/256 semitone, and crossing a whole value changes nothing in the sound. In the middle the sample from the core's waveform cache
  (L above R for a stereo sample), the playhead (POS plus SCAN, where AUDIO
  has it while the track plays, else POS) as a dotted line, and a small square
  on every sounding grain: across, where it reads now (it moves while the
  grain plays and goes when it ends); up and down, its balance, left on top,
  centre in the middle, right at the bottom (all in the middle with PAN 0).
  POS, SCAN, SPRD and PAN at the bottom.
- **SYN 2**: the grains that can sound around a dotted line (one square per
  grain: AMNT, at most four while PAN is above 0), DIR's
  arrow over a scale with a tick at the share forward, and the grain window
  across FADE and SHAP as the engine shapes it (raised-cosine ramps, dotted
  fill). MODE's icon and name (RAND scattered dots, SYNC even ticks, OSC the
  Tonverk's switch) and three empty slots.

The grains reach MAIN as core 2.11's display marks: every 4 blocks AUDIO
publishes one 16-bit mark per sounding grain (bit 15 set, bits 14..10 the
balance 1..31, bits 9..0 the place in 1/1024 of the sample; engine.c
`grain_marks`) and the playhead in the track's cursor record; MAIN reads them
only when the page asks. The page redraws at most every other idle call while
grains move: about 16,400 instructions a draw with a stereo sample and five
grains in the emulator (`tests/test_grain_st_page_emu.py`), the native text
and the LCD transfer not counted. The Tonverk's icons for RAND and SYNC are
not in the manual (only OSC's is): those two are this machine's own.

**FUNC + a knob sticks to typical values**, one per detent of travel (16 raw
encoder steps, the SP machines' discrete travel), from the value it is at to
the next one in the turning direction, so that nothing needs fine tuning:

| Control | Stops |
|---|---|
| TUNE | -24, -12, 0, +12, +24 (octaves) |
| DENS | 0, 32, 64, 96, 127; in SYNC the first value of each division (1 bar .. 1/64) |
| SIZE | 10, 20, 50, 100, 200, 500 ms, 1 s, 2 s |
| POS | 0, 16, 32 .. 112, 127 (eighths) |
| SCAN | -2, -1, -1/2, -1/4, 0, +1/4, +1/2, +1, the top (+1.97) |
| SPRD | 0, 8, 16, 32, 64, 96, 127 |
| PAN, SHAP | 0, 32, 64, 96, 127 |
| FADE | 1, 32, 64, 96, 127 |
| DIR | 0, 25, 50, 75, 100 % |

SAMP keeps its own steps. AMNT and MODE always take one choice per detent of
travel, with FUNC or without. Turning SAMP opens SP WAVETBL's pool list
(`mods/wavetable-st/slot-list.c`) when SP WAVETBL is in the bank; without it
SAMP turns as a plain control and its pop-up still names the sample.

## Modes

- **RAND**: an opportunity every SIZE / AMNT, jittered between half and one and a
  half of that, taken with the chance DENS / 127. DENS 0 plays nothing.
- **SYNC**: one grain on each division of the tempo, counted from the trig.
  DENS picks the division, sparse to dense: 1 bar, 1/2, 1/2T, 1/4, 1/4T, 1/8,
  1/8T, 1/16, 1/16T, 1/32, 1/32T, 1/64 (DENS shows 0..127, not the division).
- **OSC**: the next grain starts DENS / 127 x SIZE after the last: 0 all
  AMNT grains at once, 64 half of each grain overlapping, 127 one grain after
  another with no gap. When AMNT grains are sounding, the next one waits until
  one ends.

In every mode a grain that would exceed AMNT is skipped (RAND, SYNC) or waits
(OSC).

**At most 2 grains start in one block on a track, and 8 on all SP GRAIN
tracks together**; the others start on the next block's first frame, 0.67 ms
later. OSC with DENS 0 so lays its AMNT grains over a few blocks instead of
one frame (7 grains: 2.7 ms), and a trig on every track on one step does not
put every track's starts in one block. It keeps the worst block near the
mean (Cost, below): the grains ending and the grains starting no longer all
pay their part in the same block.

## Sound

- A trig restarts SCAN at POS and the grain clock: the first grain is due on
  the trig's first frame. Grains already playing play to their end.
- A grain takes, when it starts: its place (POS plus SCAN, plus SPRD's random
  offset), its direction (DIR), its balance (PAN), its length (SIZE) and its
  window (FADE, SHAP). It follows the pitch (note plus TUNE, +-48 semitones
  around C4) while it plays. It reads the sample with linear interpolation
  (a mono frame `a + ((b - a) x (f >> 1) >> 15)`; a stereo one `(A + ((B - A)
  x (f >> 3) >> 13)) >> 1` with A and B the frames' L + R); a whole-frame step
  from a whole frame, unity pitch or octaves, reads the frames themselves, the
  same words without the interpolation. At the sample's ends it wraps, as
  SCAN does.
- The window is two raised-cosine ramps, attack FADE x SHAP and release FADE x
  (1 - SHAP) of the grain, each at least 16 frames,
  evaluated at each block's ends and ramped linearly in between.
- Level: each grain is scaled by 1 / sqrt(AMNT). One grain at full scale with
  AMNT 1 is as loud as an SP machine's sample; seven grains in phase saturate.
  With PAN above 0 the AMNT that counts is the one played (at most 4).
- A stereo sample is read as (L + R) / 2; the stereo picture comes from PAN.
- **A trig on a smooth, steady sound clicks** with AENR on, as on every
  Syntakt machine: the OS's AMP holds the trig block's first sample and ramps
  it to 0 before the attack (docs/MACHINE-REFERENCE.md, "The AMP on a trig
  with AENR"). Grains that play through the trig make it easy to hear; a
  rougher sample or a shorter SIZE hides it.
- The voice sleeps when the native AMP envelope has been closed for 32 blocks,
  and the next trig wakes it. Until a track's first trig the OS does not run
  the machine at all. So what a track costs depends on what plays: nothing
  before its first trig, the native tail alone while it sleeps, and with its
  grains the number sounding in that block (MODE, DENS, SIZE, AMNT), the
  pitch (a whole-frame step is cheaper) and PAN.
- **A measurement build** keeps every voice computing from its first trig
  on: add a file `grain-test.h` with `#define GR_ALWAYS_LIVE 1` to a copy of
  this folder and build the bank from the copy. The grains keep starting
  after the AMP envelope has closed (silent), so CPU A, and System info's PK
  (core 2.11), show what each track costs while it plays. Not for a release.
- **A profile build** adds `#define GR_PROFILE 1` to that `grain-test.h`:
  every SP GRAIN track's update and render are timed by parts with the DMA
  timer System info's meter runs (open System info once so that it counts),
  and SYN 1 shows, instead of the grains, the sum of all SP GRAIN tracks in
  permille of the block over 512 blocks: `N` the native update, `U` the rest
  of the update, `S` the grains' block work (clock, windows, gains, the
  grains at a sample's end), `L` the runs, `B` the rest of grain_block, `T`
  the tail, `R` the whole render, `G` the grains sounding a block in tenths,
  then the shown track's `P` pitch >> 8 (60 x 256 is C4), `W` TUNE word
  (16384 is 0) and `F` its step's fraction (0: the whole-frame runs), and the
  stereo engine's
  `D` drive and base-width on R, `M` the fused multimode (L and R), `V` AMP
  on R, `E` the send.
- **A bench build** adds `#define GR_BENCH 1` as well (`bench.c`): every
  fourth block it times small kernels (one grain's job in grains.s's order
  and in the previous one, warm and cold; stalls after a multiply, a load and
  an index) and the odd tracks' SYN 1 shows their mean in timer ticks, the
  even tracks' the profile. It turns cfbench's instruction counts into the
  unit's cycles; `bench.c` keeps what the first bench bank measured.

## Stereo

With PAN above 0 the grains are spread between L and R, and the track is a
stereo track (docs/MACHINE-REFERENCE.md, "Stereo tracks") while it sounds: R
goes through the same native chain and MAIN mixes it on the right buses.
The stereo engine is samplers-st's (`st_stereo_claim`), referenced weak: in
a bank without the SP machines the track stays mono and L carries (L + R) / 2.
With PAN at 0 the grains are mono and the track costs no R pass, except to
finish a stereo tail.

## Limits

A fixed rule, the same on every track, so that eight SP GRAIN tracks fit the
AUDIO CPU whatever they play:

- **AMNT goes from 1 to 7.**
- **While PAN is above 0, at most 4 grains sound** (a panned grain costs its
  two sides, and the track the stereo engine's R pass). AMNT keeps its value:
  with PAN back at 0 up to AMNT play again. SYN 2 draws the grains that can
  sound.
- **PAN going up while more than 4 grains play** (a p-lock, an LFO, a pasted
  Sound): the grains past the first 4 fade out over 5 ms (`GR_CUT`, 240
  samples) from the level they had, without a step, and the rule holds from
  then on. A grain with 5 ms or less left plays to its end. The track stays
  mono until no more than 4 sound (those 5 ms; a grain starting then starts
  centred), so that turning PAN up on every track at once (TRK + PAN) never
  has seven grains a track on both sides in one block.

On the unit, eight tracks (OSC, DENS 0, SIZE mid), CPU A / PK:

| Case | TUNE +7 (+6.72) | TUNE 0 exactly |
|---|---|---|
| mono, 8 grains (before the limit) | 81 / 89 % | 66 / 75 % |
| PAN, 4 grains | 87 / 95 % | 79 / 90 % |
| PAN, 8 grains (before the limit) | 99 / 110 %, breaks | 99 / 110 %, breaks |

## Files

| File | What |
|---|---|
| `engine.c`, `engine.h` | the granular engine: portable integer C, no firmware calls; the host test builds it |
| `grains.s` | the runs on the unit: n frames of one grain, interpolating or whole-frame, mono or stereo sample, one side or both; the same words as engine.c's C runs |
| `audio.c` | AUDIO glue: the native update, the start limit, the stereo decision |
| `tail.c` | the grains' sum to the track's output with the native gain and output ramps, in one pass (L, or L and R) |
| `bench.c` | a bench build's micro benchmark (above); not in a normal build |
| `main.c` | the descriptor, the page layout and the values |
| `page.c` | both SYN pages, drawn as the Tonverk's |
| `input.c` | module `SP GRAIN INPUT`: SAMP's list, FUNC + a knob's stops, AMNT and MODE steps |

## Cost

Instructions per 32-frame block of one track's grains, on analog-emu's
ColdFire (`tests/test_grain_st_cfbench.py`; instructions, not cycles; the
native tail and a stereo track's R pass not counted), with the most grains a
track plays (7 mono, 4 with PAN), the mean and the worst block of 300:

| Scenario | whole step (unity, octaves) | interpolated (a fifth) |
|---|---|---|
| OSC steady, mono, AMNT 7 | 3,169 / 3,733 | 5,178 / 5,741 |
| OSC steady, PAN, AMNT 4 | 3,167 / 3,748 | 4,443 / 5,023 |
| RAND texture, mono, AMNT 7 | 2,734 / 3,435 | 4,390 / 5,273 |
| RAND texture, PAN, AMNT 4 | 2,691 / 3,458 | 3,676 / 4,710 |
| OSC DENS 0 (bursts), mono, AMNT 7 | 3,185 / 4,353 | 5,195 / 6,360 |
| OSC DENS 0 (bursts), PAN, AMNT 4 | 3,180 / 4,319 | 4,458 / 5,593 |

(0.1.0's C engine took 10,058 / 10,400 for eight grains, OSC steady, PAN.)

These include a C `grain_output` per side that the unit no longer runs (the
tail below takes it in). The track's tail, measured apart
(`tests/test_grain_st_natives_emu.py`): mono 937 instructions with
grain_output and the native ramps, 509 in one pass; stereo 1,881 and 831.

What made it cheaper:

- **The runs in assembly** (`grains.s`): 17 instructions a frame and a grain
  mono, 21 for both sides (the C took 22 and 26); a whole-frame step skips
  the interpolation: 7 and 11. Checked word for word against the C runs on
  the target (2,000 random runs of the eight kinds, every test run).
- **One call for all of a block's grains** (`grains.s`, `grain_jobs_*`): the
  grains whose block stays inside the sample go as a list, registers saved
  once, each loop unrolled by two; only grains at a sample's end go segment
  by segment. Checked against `grain_jobs_c` (1,000 random lists).
- **The tail in one pass** (`tail.c`): the sum x 4 saturating (`add, sats`
  twice), the native gain ramp and the native output ramp, L and R together,
  instead of a C pass and two native calls a side; the same words, checked
  against the natives of the core's AUDIO image in analog-emu (2,000 cases,
  four MACSR modes). The mono form of the same ramps, for the other machines, is
  `<syntakt/voice-gain.h>`.
- **Each grain's block work** (its window, gains, slopes, direction and the
  test that its reads stay inside the sample) in one tight loop, with the
  segment-by-segment path of a grain at a sample's end in a function of its
  own and the grain clock out of line: about 100 instructions a block less,
  and 25 a grain (400 with eight). Checked against the previous engine block by
  block on the target (50,000 blocks of random parameters: every
  accumulator word, every voice word).
- **The native update reads the row itself**: SYN 1's words are set neutral
  in the row around the call and put back after, instead of a copy of its 71
  words every block (about 220 instructions a track). The native update only
  reads its parameters, and none past word 70 (checked on the routine in
  analog-emu with random rows and voices), so it gets what the copy gave.
- **The frame's order in grains.s** follows the unit (`bench.c`): the cursor
  moves on as soon as a frame's reads are issued, and a gain's slope is added
  between a multiply and the add that reads it. The same instructions and
  words (the runs and job lists check above); on the unit one grain's job
  went from 926 to 836 cycles interpolating, 502 to 420 whole-frame, 1,116
  to 1,080 on both sides. With one side only (mm, sm) the product's shift is
  one `asr` by a register (d7 is free there) instead of two by constants:
  about 4 % less in a mono track's grains.
- **A grain's state in 40 bytes** (68 before), and whether a slot sounds a
  bit of the voice's `on`: the 16 slots of eight tracks were 8.7 KiB, more
  than the 8 KiB data cache, and every block read a word of each slot. The
  free slots are skipped and a block reads only the sounding grains' 40
  bytes. It costs 45 to 90 instructions a block more (16-bit fields), for
  fewer cache lines. The same words: checked against the previous engine
  over 50,000 random blocks, field by field, marks included.
- **Not done: the interpolation on EMAC.** A 32 x 32 `mac.l` could give the
  same words (fractional, truncating), but it saves one instruction of 17 and
  trades the multiply for the MAC's latency before `movclr`: no gain worth it.
- **No division in a grain's block**: the window's ramps use reciprocals
  taken when the grain starts, the gain slope of a partial block a table,
  and balance x level is one product taken at the start.
- **The values a grain takes when it starts** (the Sound's words through
  their divisions, the window's lengths and reciprocals) are computed once a
  block, not once a grain: a burst of eight grains on one frame paid them
  eight times. SIZE's curve is computed when SIZE changes.
- **Reads near the sample's ends** go one frame at a time only there; the
  rest of the block stays in the runs (0.1.0 took the whole block one frame
  at a time with a wrap test).
- **Accumulators in AUDIO SRAM** (the stock sample render's two buffers and
  the stereo engine's render scratch) instead of the stack in DDR: fewer
  cycles, the same instructions.
- **The start limit** (Modes, above): the bursts' worst block went from
  about twice the mean to about a quarter above it.
- **The window once a block**: a block's start value is the last block's end.
- **The stereo decision without looking at the signal** while the track has
  grains (four 32-sample scans a block before), and a mono track looks at R
  only after a stereo block.
- **The native drive stays dry** (control 6, above): in the first test banks
  SPRD switched it on, and a stereo track then paid the native drive on eight
  R buffers.

An SP machine's mono PCM is 344..679 a block. A stereo track's R pass (the
stereo engine's drive, base-width, multimode and AMP on R) is about 2,500
more and its D send about 650 (`tests/test_st_stereo_natives_emu.py`):
with PAN, that is about two thirds of what a track adds.

On the unit (profile build before the 40-byte state, 8 tracks, OSC, DENS 0,
SIZE mid, a block taken as 166,667 cycles):

| Case | CPU A / PK | SP GRAIN | runs a grain-frame | block work a grain |
|---|---|---|---|---|
| mono, AMNT 8, TUNE 0 | 87 / 96 % | 59 % | 30 cycles | 390 cycles |
| mono, AMNT 8, TUNE +7 | 89 / 98 % | 61 % | 31 cycles | 400 cycles |
| PAN, AMNT 4, TUNE +7 | 93 / 103 % | 45 % + stereo engine 32 % | 38 cycles | 560 cycles |

About two cycles an instruction in the runs and the block work. The stereo
engine's multimode (`M`, 22 % for eight tracks) runs L and R together: the
L half is the filter every track pays, so the stereo engine adds about 20 %
for eight PAN tracks. The tail is about 1.7 cycles an instruction (875
cycles a mono track, 1,375 a stereo one). With the 40-byte state (mono,
AMNT 8, TUNE +7): CPU A 84 %, PK 93 % (89 and 98 before); the block work
went from 132 to 102 permille, the whole render from 551 to 508.

## Tests

- `tests/test_grain_st.py --cc <clang> --out <folder>` (in the common
  regressions as `SP GRAIN engine`): the engine on the host, block by block
  (no read outside the sample in 400 random scenarios, headroom, AMNT, OSC
  overlap frame-exact, SYNC timing, RAND, PAN, DIR, SCAN, pitch, window, the
  display marks and playhead), the descriptor, and `SP GRAIN INPUT`'s init run against the service version the
  core grants its subscriptions (`tests/grain_st_input_host.c`): a refused
  init rejects the whole bank, as 0.1.0's first test bank did.
- `tests/test_grain_st_page_emu.py --stock <OS 1.42> --bank <bank> [--out
  <folder>]` (in the common regressions as `SP GRAIN SYN pages (Unicorn)`):
  the bank's `grain_draw`/`grain_idle` on the stock fill routine, with a
  waveform cache entry, a cursor record and marks as fixtures: both pages in
  the content area (a stereo sample with grains, a mono one at POS, locks, an
  empty slot; SYN 2 in each mode and window), the dotted playhead, the squares
  by balance, and idle redrawing moving grains at most every other call. The
  PNGs it writes are the pictures above, not photos of a unit.
- `tests/st_bank_modules.py` knows machine 73 and `grain_input_module` (its
  name and its two events) for the regressions' bank checks.
- `tests/test_grain_st_cfbench.py --cfbench <cfbench> --out <folder>`:
  grains.s against the C runs and its job lists against `grain_jobs_c`,
  word for word on the target, then the table above (`--c-runs` measures
  the C runs instead).
- `tests/test_grain_st_natives_emu.py --core <core build folder> --cfbench
  <cfbench>`: `tail.c` against grain_output and the native ramps of that
  core's AUDIO image, word for word, and both costs.
- `tests/test_st_common_regressions.py ... --grain-added` compares a bank
  with SP GRAIN against the same bank without it: machine 73 last, its module
  after the machines' own, its own AUDIO folder, every other object identical.
