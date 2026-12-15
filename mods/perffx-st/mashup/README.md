# MASHUP on Performance FX page 2

Page 2 of Performance FX is a port of **MASHUP 0.6.1 for the Digitakt mk1, by
Robbie** ([ClaidArremer/digitakt-mashup](https://github.com/ClaidArremer/digitakt-mashup),
GPL-2.0-or-later). The effects, the key combinations, the knobs and their
ranges are MASHUP's; `mashup.c` follows its `src/stutter.c`. The port is
GPL-2.0-or-later, as MASHUP and Performance FX are.

It plays from Beat Repeat's history ring and through its MAIN routing;
Beat Repeat's own pads were compared with it and left the pages in 0.8.0.

## Keys

Double-tap TRK, then press PAGE: the bar reads PERF FX 2.

| Trig | MASHUP | LED |
|---|---|---|
| 1 | SCRAMBLE (a random 16th of the last bar, every 16th) | magenta |
| 2 | SCRAMBLE 8 (random 8ths) | magenta |
| 3 | SCRAMBLE REV (some slices backwards) | magenta |
| 4 | SCRAMBLE MIX (16ths and 8ths) | magenta |
| 5 | PITCH DOWN (each pass of a repeat a STEP lower) | magenta |
| 6 | PITCH UP | magenta |
| 7 | ROLL (1/4, 1/8, 1/16, 1/32, a beat each) | magenta |
| 8 | BACKSPIN | magenta |
| 9 | REV | blue |
| 10 | repeat 1/2 bar | orange |
| 11 | repeat 1/4 | orange |
| 12 | repeat 1/8 | orange |
| 13 | repeat 1/8 triplet | orange |
| 14 | repeat 1/16 | orange |
| 15 | repeat 1/32 | orange |
| 16 | HALF | blue |

The lengths run from the longest to the shortest on trigs 10 to 15, between
REV (trig 9) and HALF (trig 16).

Keys combine as on MASHUP:

- a length repeats the last stretch of that length, from the next 16th, for
  as long as it is held. The last length pressed counts; with two held, the
  passes alternate between them;
- REV plays the repeat backwards; alone, it plays the last beat backwards,
  beat by beat (REV + HALF: over two beats);
- HALF plays the repeat at half speed; alone, it plays the mix at half speed
  from the moment it starts (HALF TIME), restarting every half bar;
- PITCH UP or DOWN with a length moves each pass by STEP semitones (up to two
  octaves); both together alternate up and down (WARBLE);
- SCRAMBLE with a length uses slices of that length;
- BACKSPIN spins backwards at 3x and slows to a stop in a beat (+ HALF:
  half the speed, over two beats); BACKSPIN + REV is a TAPE START: from a
  stop up to speed in a beat.

White is a key held, yellow a key latched. **FUNC** while keys are held
latches them, as on page 1; press a latched key to turn it off. **NO**
closes Performance FX and turns MASHUP off, knobs back to neutral.

## The knob page

While a MASHUP key is on (held or latched), the screen shows MASHUP's knob
page instead of the PERF FX bar, on whichever page you are, and goes away
when the last key goes off:

```
PITCH DOWN | 1/8 REV
----------------------------------------
 FILTER   CRUSH    GATE     STEP
 LP30     OFF      100%     2
 [===|]   [    ]   [=====]  [=   ]
 REV CH   MIX
 0%       70%
----------------------------------------
PAGE 2            L2             NO EXIT
```

STEP's cell shows only while PITCH UP, PITCH DOWN or WARBLE plays (with a
length or ROLL); otherwise it is left empty and encoder D does nothing, so
the page shows only knobs that change what you hear. STEP is last on its
row so that, hidden, it leaves no gap.

The top line is always the effect that plays, a bar, and the modifiers that
change it, by one rule:

| keys on | effect | modifiers named |
|---|---|---|
| BACKSPIN | BACKSPIN | REV, HALF (it takes no length) |
| a SCRAMBLE | its name | the length (it takes no REV or HALF) |
| a length, with or without PITCH | REPEAT, or PITCH UP / PITCH DOWN / WARBLE | the length that counts, the one it alternates with, REV, HALF |
| ROLL, no length | ROLL | PITCH UP / DOWN / WARBLE, REV, HALF |
| REV, no length | REVERSE | HALF |
| HALF alone | HALF TIME | |
| PITCH alone | PITCH UP / DOWN / WARBLE | NEEDS LENGTH (it plays nothing yet) |

A modifier an effect ignores is not named. Lengths read 1/2, 1/4, 1/8, 1/16,
1/32 and 1/8T. Each knob shows its value and a gauge (from the middle for
FILTER); the knob turned last is framed; the bottom line shows the Perf
FX page and, after L, how many keys are latched. TRK + trig 16, which hides
the bar, hides this page too.

## Knobs

While the knob page shows, encoders A to F are MASHUP's knobs; G and H stay
the sound's, and so do all of them otherwise. STEP moves one a detent (16 raw
encoder steps); the others move 4 a detent, and four times that when the knob is
turned fast (two detents or more in one event). Turning back drops the part
of a detent already turned. When the last key lets go (or the last latch is
taken off, or NO), the knobs go back to their neutral values for the next
effect; the effect's tail still ends with the values it had.

| Encoder | Knob | Range | Neutral |
|---|---|---|---|
| A | FILTER: low-pass below 0, its cutoff falling as you turn down (about 23 kHz to 45 Hz); high-pass above 0, its cutoff rising as you turn up (about 25 Hz to 6 kHz) | -100 to 100 | 0 |
| B | CRUSH (fewer bits, held longer) | 0 to 100 | 0 |
| C | GATE (how much of each pass sounds) | 10 to 100 | 100 |
| D | STEP (semitones a pass for PITCH UP, DOWN and WARBLE; shown only while one plays) | 1 to 12 | 1 |
| E | REV CHANCE (passes played backwards) | 0 to 100 | 0 |
| F | MIX (effect against the live mix) | 0 to 100 | 100 |

MASHUP's BEND (a pitch offset for every voice) is not here: it made room for
the sets below in the Kit. Turning GATE or REV CHANCE off or on while a
repeat plays blends the output over 64 frames, since the repeat then changes
how it ends its slices.

## Knob sets on the arrows

The four arrows light white on page 2, and each keeps a set of the six
knobs. Each pattern has its own four sets (all neutral in a new pattern):

- **Edit.** Hold an arrow with no MASHUP key on: the knob page shows its
  set, titled `SET UP` (`SET DOWN`, `SET LEFT`, `SET RIGHT`), with all
  six knobs, STEP included. A to F change it; let go and the page goes.
- **Play.** Hold an arrow and press a MASHUP effect, with or without its
  modifiers, or press the arrow while the effect plays: the effect plays
  with that set until it ends, held or latched, even once the arrow is let
  go, and the arrow lights red. The footer names the arrow (`PAGE 2  UP`).
  Knobs turned then go into the set. Another arrow switches to its set (it
  turns red, the other white again); the output blends into it over 64
  frames, as after a knob reset. The red arrow pressed again lets the set
  go: it turns white and the knobs go back to neutral, blended the same
  way, as free knobs that no set keeps.
- **Kept.** When the effect ends, the free knobs go back to neutral as before,
  but the sets keep their values; the arrows are all white again.

With TRK held the arrows are taken and do nothing. NO and closing Perf FX
keep the sets.

**Saved with the pattern's Kit** ([kitsets.c](kitsets.c)). The sets are the
playing pattern's: pattern k plays Kit k, and each Kit carries its four
sets. Change pattern and the arrows hold that pattern's sets. They are saved
with the project, copied with a Kit, and neutral in a new Kit or project;
an edit is written to the Kit's stored copy when the arrow and the effect
are let go, so it also survives a power cycle without a project save.

An encoded Kit slot (1600h bytes) has two gaps that nothing else uses: 14
bytes at `14d2h`, after the native codec and before LFO3's trailer, and 8
bytes at `15f8h`, after Playhead's record. The sets take both, 22 bytes:

- bytes 0 to 18: the 24 values (4 sets of 6 knobs, each set in the order
  FILTER, CRUSH, STEP, GATE, REV CHANCE, MIX) as one number in mixed
  radix, each value less its knob's minimum, the radix its range (201, 101,
  12, 91, 101, 101: 151 bits), big-endian;
- bytes 19 to 21: a 24-bit check of those bytes (FNV-1a, salted).

Four neutral sets write 22 zero bytes. A slot with no valid record (an older
project, a Kit saved before) loads neutral sets: the check refuses stray
bytes with one chance in about 16 million. The stock OS never reads those
bytes, so a project saved here still loads on it.

The record follows the Kit codec through the Sound metadata events that
LFO3 publishes on the core's native bus, as Playhead's modes do: encode,
decode, copy and relocate of a Kit, a new Kit, a freed buffer and a new
project. Without LFO3 in the bank the sets still work but are not saved.
Playhead and Perf FX now keep a per-Kit record the same way; that part could
become a core service.

## What changed from MASHUP

- **No buffer of its own.** MASHUP keeps a 262,144-frame ring that it records
  even when idle. Here MASHUP reads Beat Repeat's history ring (24-bit
  stereo, 1,310,720 frames, about 27 s), which is recorded anyway, so idle
  costs nothing and no memory is added. MASHUP's lengths and limits (half
  its window per slice) are kept.
- **The grid is the sequencer's.** 16ths come from `br_grid_phase`, the
  clock Beat Repeat uses; with the sequencer stopped, changes take effect at
  once and 16ths run at the tempo from there.
- **Seams.** A plain repeat blends from its last frame into its first over
  64 frames, as Beat Repeat's do, so each pass lasts exactly its length.
  MASHUP crossfaded the seam inside the loop, which made each pass 64 frames
  short and drifted from the grid.
- **Recording.** While a repeat, a slice or a spin plays, nothing is recorded
  (as on MASHUP). When recording resumes, the first 64 stored frames blend
  from the last one before the gap, so a later repeat across it does not
  click. An effect that reads behind the writes (HALF TIME, a tape start,
  REV's beat) records from the block it starts in, also over the tail of a
  frozen one, so it never reads frames not yet written.
- **Replacement blocks.** While a frozen voice plays steadily (fully wet, no
  crossfade, no 16th in the block), the block replaces the native MAIN mix,
  as Beat Repeat's frozen blocks do, and the core skips that mix.
- **Knobs reset.** MASHUP's knobs keep their values between effects; here
  they return to neutral each time the last key lets go, and the arrows'
  sets keep values instead.
- **Rendering by runs.** A block is rendered in at most two runs (split at
  the 16th), each voice in its own loop, then the crossfade, the knobs and
  the ramp; a steady voice with neutral knobs is written straight into the
  block, and a plain forward repeat is copied from the ring with Beat
  Repeat's copy kernel (only its seam goes frame by frame). The knobs are
  worked out again only when they change, and what the keys want only when
  the keys or the 16th count change. The output is the frame-by-frame
  loop's, bit for bit (the host test compares the two builds).
- **The steady block in assembly.** Most blocks of a held effect are steady:
  one plain voice (a repeat, REV, HALF, both, or HALF TIME) with no
  crossfade, no pitch, no knob effect, no 16th inside the block and no knob
  turned. `steady.s` (`mu_steady`) does such a block in one short run of
  code: the same checks and frames as `steady()` in `mashup.c`, which the
  host builds use. A word worked out after each full block
  (`steady_ready()`, `mu_state.sready`) holds what only the audio interrupt
  changes, so the checks read one word; the host test asserts it is never
  stale. Around it, Beat Repeat's `hot.s` does the block's MASHUP entries
  without the C (`br_physical_begin`, `br_audio` with its grid phase,
  `mu_can_replace` when `want()` is cached, `br_physical_output`), and its
  output copies run two frames a turn. Anything else goes to the C as
  before. On ColdFire, `tests/test_st_perffx_mashup_steady.py` requires the
  assembly, the C and frame-by-frame rendering to give the same output and
  state, and `br_hot_grid` the C grid phase.

## CPU

Instructions of one 32-frame block of `mu_block` on analog-emu's cfbench
(`tools/bench_st_perffx_mashup.py`, production ring). These are instructions,
not cycles; the project's model reads about 0.85 cycles an instruction plus
cache misses, and a MAIN point is about 1,667 cycles.

| state | instructions a block |
|---|---:|
| no key on | 0 (not called; Beat Repeat's idle entries check MASHUP's state themselves) |
| a key held before its 16th | 195 |
| 1/16 repeat, or SCRAMBLE (steady) | 256 |
| the same as a replacement block | 256 |
| REV 1/16 (steady) | 788 |
| HALF TIME (steady) | 1,441 |
| PITCH DOWN on 1/8 | 1,841 |
| BACKSPIN | 2,833 |
| the block a repeat starts in | 2,818 |
| 1/16 with FILTER, CRUSH and MIX 70 | 3,695 |

Before the rendering by runs (Perf FX 0.8.0 as first built) the resampled
states took 4,000 to 6,300 instructions a block. What costs MAIN, though,
is mostly I-cache misses: the OS's audio code evicts a block's code before
the next one. On analog-emu with the cache model (default project playing,
Performance FX open on page 2, one key held), over no key on:

| held | by runs, in C | with the steady block in assembly |
|---|---:|---:|
| REV | +7.0 | +3.4 |
| HALF TIME | +6.7 | +3.2 |
| PITCH DOWN + REV + HALF | n/a | +3.5 |
| 1/16 repeat (a replacement block) | +3.3 | +0.3 |
| 1/2 repeat (a replacement block) | n/a | +0.2 |

A replacement block skips the native mix (about 3,800 instructions a block,
some 2 points), and the effect's own code costs about as much again in
cache misses, so a frozen repeat comes out about even. REV and HALF TIME
keep recording, so the native mix stays, and they read the ring backwards
or between frames. Not measured on the unit.

## Tests

- `tests/test_st_perffx_mashup.py` (host C compiler) builds
  `tests/test_st_perffx_mashup.c` twice, with and without the fast path, and
  requires the same output: key mapping, idle passthrough bit for bit, an
  exact 1/16 repeat on the grid and back to the live mix, replacement blocks
  equal to native ones through random play, no jump over half the amplitude
  with a sine in (random keys, latches, knobs and arrow sets), ring reads
  inside the ring, and the steady block's state word never stale.
- `tests/test_st_perffx_mashup_steady.py` (SGDK, analog-emu's cfbench)
  builds `tests/st_perffx_mashup_steady.c` with `steady.s`, with `steady()`
  in C and frame by frame, plays 12 seeds of random keys, arrows, knobs and
  tempi, playing and stopped, and requires the same checksum of every
  output frame and of the engine's state; every steady voice kind must run.
  It also runs `hot.s`'s `br_hot_grid` against `grid_phase()` on 200,000
  random sequencer clocks (`tests/st_perffx_hot_grid.c`).
- `tests/test_st_perffx_module.py` checks page 2's keys, latches, LEDs,
  knobs, the knob page (drawn while a key is on, on either page; not with
  the bar hidden), the arrows' sets (edit, play, switch, kept, per Kit,
  re-encoded once an edit ends, LEDs 29 to 32), `pf_state.mashup` and NO in
  the compiled module.
- `tests/test_st_perffx_kitsets.py` (i686 host compiler) checks the Kit
  record: a million random sets and the extremes round-trip in 22 bytes,
  neutral is zeros, every single-bit change and an overflowing number are
  refused, encode writes only the two gaps of a known slot, and decode, copy,
  paste, relocate, new, free and new project follow the Kit.
