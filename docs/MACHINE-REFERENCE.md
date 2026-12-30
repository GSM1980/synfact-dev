[Synfact docs](README.md) › Machine reference

# Machine reference

The facts a machine or a module depends on, with the place each one comes from:
a header, the SMZ4 contract, the builder, the parser, or code in this repository
that uses it. [MACHINES.md](MACHINES.md) is the guide that uses them. Where a
fact is not recorded anywhere in the repository, this page says so.

## 1. Bank limits and descriptor fields

Checked by the core's parser (`mods/core-st/smz.c`) before anything runs.

| Field | Rule |
|---|---|
| machine type | 64 to 79. Each type once. At most 16 machines per bank |
| parameter count | 1 to 28 |
| `name`, `short_name`, `group` | printable ASCII, at most 15 characters |
| parameter short label | printable ASCII, at most 8 characters |
| parameter long label | printable ASCII, at most 63 characters |
| `min`, `max`, `default` | 16-bit. `min <= default <= max` and `max <= 0xffff` |
| parameter alias | at most `0x1f8`; core 2.3.1 also accepts `ST_MACHINE_CONFIG_PARAMETER` at indices 8..23 only |
| `borrow` | must be 44 (the stock SYN presentation template) |
| `category` | 1 to 14 |
| `rank` | 0 to 127 |
| SMZ4 feature bits | `sample-pool-v1` and `machine-ui-v1`, the only names the builder accepts |

The builder (`elekloader/sdk/syntakt/smz.py`) checks structure and sources. It
does not check label lengths or alias ranges; the parser does.

Values are fixed point with 8 fraction bits: `0x0100` is 1.00, `0x7f00` is 127.00.

## 2. Control to Sound word

Control `i` of a machine is stored in a Sound word. The mapping is the same for
every machine (`mods/core-st/SMZ4.md`):

| Control index | Sound word (hex) |
|---|---|
| 0 to 7 | `12, 13, 14, 15, 16, 17, 1a, 19` |
| 8 to 23 | `36` to `45` (16 words) |
| 24 to 27 | `0, 11, 18, 46` |
| 28 to 31 | reserved. Declaring them is refused |

Controls 0 to 7 are stored in the native words that the stock machines use.
Controls 8 to 27 reach AUDIO through the extension transport (section 6).

### Control to SYN page

Without a UI descriptor, page `k` holds controls `8k` to `8k+7`, and the page
count is `ceil(params / 8)`. With a UI descriptor, each page's slots come from
the layout (`MACHINES.md`, section 6). A layout entry is a control index, and
`0xffffffff` is an empty slot.

## 3. Engine and UI IDs

- Engine IDs of type `t` are `0x1f9 + (t - 64) * 32`.
- UI IDs of type `t` are `0x2e0 + (t - 64) * 32`.
- The parameter providers for modules use `ST_MODULE_ID` (`0x3f9`) and
  `ST_MODULE_UI` (`0x4e0`), 128 of each (`machines.h`).
- Allocations: LFO3 +0..+9, Chorus +10..+16, COMP +17..+23
  (engine `40a..410`, UI `4f1..4f7`; +23 is SCF, COMP 0.3), Chorus sends +24, +25,
  Digital Filters' Q +26 (engine `413`, UI `4fa`). COMP uses page 39 after FX DRIVE (32).
- Q's Sound slot is **0**, the "None" slot: native storage, codec and lock lane 0.
  The OS adds the modulation of an LFO routed to None to the working word 0, so
  read the mirror (`0x800021cc + 8e * track`), and it cannot be a modulation
  destination. A machine's control 24 is the same word (section 2).

The numbers next to a range are not free because they look free. Check every
consumer of an ID before you assign it: arrays, comparisons, maps, the codec,
conversions and dispatch. A menu entry that shows a machine does not prove the
rest of the code accepts it.

## 4. Menu: category, rank, and the stock order

- **Category** (`category`, 1 to 14). The native registry reads it through its
  menu-category hook. Values used in this repository: **5** (the generic example
  and older banks), **10** (a Digitone-style FM machine), **11** (samples, which
  share it with the stock TwinShot machine, `mods/core-st/SMZ4.md`).
  **The names of categories 1 to 14 are not recorded in this repository.**
  Category 13 (unused by the stock table) shows a machine after the MIDI machines, with no
  icon (MD KIT, bank 0.46, 2026-11-20).
  Check the unit before you choose one.
- **Rank** (`rank`). The native menu builder sorts its entries by a rank that it
  asks for per machine type. The core answers that query from the descriptor
  (`elekloader/sdk/include/syntakt/host.h`, query 22). Stock machines keep a fixed
  order. The stock types in the special menu group, in that fixed order, are
  37, 5, 4, 36, 20, 38, 39, 40 and 44 (44 is TwinShot). In one menu test, a bank
  machine placed directly after TwinShot was given rank 9.

## 5. Aliases

The parameter alias is the native dial behaviour a control borrows. These are the
aliases in use:

| Alias | Dial | Use |
|---|---|---|
| `0x13` | NONE: a scalar, unipolar dial that works with parameter locks | most controls. Sample START, LEN, LOOP, PLAY and GRID use it |
| `0x1f1` | TUNE: the native TUNE dial, with its FUNC snap | TUNE controls. Do not put a start position on it: it reads -64 to +64 |
| `0x1f2` | SAMP: the project sample slot | sample slot controls. Randomize never draws it (`docs/ADAPTING.md`) |
| `0x1f7` | OVER: the stock OVER dial | overdrive controls that keep the stock behaviour |
| `0xfffffffe` | `ST_MACHINE_CONFIG_PARAMETER`, scalar editor (`0x13`) | core 2.3.1 / host API 17: saved configuration at indices 8..23; zero modulation flags and unmodulated Sound mirror sent to AUDIO |
| `0xfffffffd` | `ST_MACHINE_TEMPO_PARAMETER`, scalar editor (`0x13`) | core 2.8: indices 8..23; AUDIO receives the tempo (BPM x 120, `0x402d7360` on OS 1.42) in its extended word instead of the Sound value; no modulation flags, not randomized. Leave it out of the UI layout. A core before 2.8 refuses the bank |

Any other alias value is not listed in the repository.

## 6. Audio: the scheduler, the voice, and the calls

### Scheduler tables (stock)

- The scheduler is at `0x40004324`.
- Type to backend: table at `0x40014950`. Update entries: `0x40014920`. Render
  entries: `0x400148f0`.
- A new backend keeps the stock entries.
- A track changes backend only when it is triggered. Each block, the scheduler
  copies the voice's `+0x34` (this block's trig) to `+0x38`. When `+0x38` is set
  and the Sound's type maps to another backend, it calls the voice reset
  `0x40003ee0` and installs the new backend in `+0x0` and `+0x4`. It then calls
  the update and render of whatever backend `+0x0` names. Until its first trig,
  a machine placed on a track is never called; the previous backend keeps
  running.

### Callbacks

- `update(pitch, voice, params)`. `pitch` is Q16, so `60 << 16` is C4. `params`
  is an array of the native Sound words.
- `render(out, voice)`. Writes 32 frames at 48 kHz.
- Both run on the second CPU, in the audio image. The voice is a native block
  of one track.

### The voice block

Each track has one native voice block. The stride is `0x708` (1800 bytes), so
track `t` is at `0x80000000 + t * 0x708`. The block cannot grow: every owner of
its bytes must be checked first.

| Offset | What it is | Notes |
|---|---|---|
| `+0x38` | trigger flag, set by the scheduler on a new note | the update reads it |
| `+0x56c` | a pointer that the stock voice reset reads | the reset zeroes 48 bytes at its target. Do not use this word |
| `+0x570` to `+0x708` | a window the stock voice reset rewrites | a machine can keep its own state here and reinstall it when its signature is missing |
| `+0x6b0` | the stock reader 1 state | |
| `+0x6d4` | the stock reader 2 base | a machine that does not use the stock reader can store its own PCM pointer and length here |
| `+0x6e8` | reader 2 active flag | zero means inactive. A machine that uses `+0x6d4` keeps it at zero |
| `+0x6f8` | a signature word, or the render filter's state | a machine that does not call `0x400068ea` can write its signature here to detect its own state. On the stock sample path, `+0x6f8` and `+0x6fc` are that filter's two coefficients and `+0x700`, `+0x704` its memory (next section) |

The meaning of the other bytes is not recorded in this repository.

### Routines the audio code calls

The repository does not name these routines. The addresses and the call order
are the reference.

- `0x400097dc`: the TwinShot update, the stock sample-playback update. It takes
  the note, the voice and the native words.
- `0x40009a8a`: the TwinShot render. It makes four calls in this order:
  `0x400068ea` (the buffer and the voice's `+0x6f8`), `0x40003d42` (the voice),
  `0x400045a0` (the buffer and the voice), and `0x400049f4` (two buffers, the
  output, the locals and the voice).
  The four calls:

  | Routine | Arguments | What it does | State |
  |---|---|---|---|
  | `0x400068ea` | input, output (may be the same), a 4-word block | Two one-pole stages per sample, saturating; the output is the first stage minus the second | The block: coefficients at `+0`, `+4`, memory at `+8`, `+12`. TwinShot passes the voice's `+0x6f8` |
  | `0x40003d42` | the voice | Once a block, no audio: a declick stage machine on the voice's `+0x3d0` to `+0x3f0` (level `+0x3d0`, stage `+0x3dc`), driven by the trig words `+0x34`, `+0x38`, `+0x3c` | Control only |
  | `0x400045a0` | buffer, voice | Multiplies the buffer, in place, by a gain ramped over the block from `+0x3d4` (last block's) to `+0x3d0`, negated; then stores `+0x3d0` in `+0x3d4` | Control only |
  | `0x400049f4` | buffer A, buffer B, output, `{a, b}` indices, voice | Output = gain(a) × A + gain(b) × B, each gain ramped from the voice's `+0x18 + 4i` to `+0x8 + 4i`; then copies the targets to the ramp starts | Control only. The samplers write `+0x8` = `0x3fffffff`, `+0xc` = 0 (A only, unity) |

- `0x40006764`: the TwinShot PCM reader.
- `0x40003ee0`: the stock voice reset (section above, `+0x56c`).

### After the render: the track chain on CPU2

The machine's `render` writes the track's dry signal. The filters run after it,
in the AUDIO IRQ (`0x40000934`), not in the render. The IRQ calls, in this order:
the scheduler (`0x40004324`), then `0x4000112c`, then `0x40002320`, then
`0x400019d6` once per track, then `0x4000168e`. It then sends the eight
tracks' buffers (`0x80003840`, 128 bytes per track) to MAIN by DMA. MAIN mixes
them; it does not filter them. The transfer is in "The shared window between the two CPUs" below.

- `0x40002320` is the base-width filter (BASE, WDTH). It reads the row words
  `0x33` (BASE) and `0x34` (WDTH) and takes two Q31 poles from the table at
  `0x40040060`: `T[BASE>>6]` for a one-pole high-pass and
  `T[(BASE+WDTH)>>6]` for a one-pole low-pass, which runs first. The poles
  change once per block, with no smoothing. The stock table is 508 poles and
  zeros up to index 1023. A zero pole leaves the low-pass open. The core
  bounds the low-pass index to 508 (`mods/core-st/audio-bw-filter.s`),
  because the AUDIO companion runs in that zero tail.

Each routine works in place on the eight 128-byte buffers at `0x80003840`
and reads the 142-byte parameter rows at `0x80003c40` (one per track). The
names below are this repository's; the stock has none. Addresses are AUDIO
SRAM. "Signal" state is the filter memory that depends on the audio; "control"
state is the smoothed coefficients, gains and envelope, which depend only on
the parameters and the trigs.

| Routine | Arguments | What it does | State per track `t` |
|---|---|---|---|
| `0x4000112c` drive | buffers, rows | Tracks in pairs. A gain from row word `0x19` (squared, doubled), ramped over the block, a memoryless polynomial clip, then a crossfade with the dry signal set by row word `0x28` through a table at `0x800081b0` | Control only: `0x800083b0` to `0x8000844f` (targets `0x800083f0`, current `0x80008430`, weights). Scratch `0x80008450` and `0x800084d0` |
| `0x40002320` base-width | buffers, rows, trig mask | Tracks in pairs. A one-pole low-pass then a one-pole high-pass (above) | Signal: `0x800088a0 + 8t` (two words). Cleared when the flag `0x80008550 + t` and row word `0x41` are set (below) |
| `0x400019d6` multimode filter | row `+0x52`, buffer `0x80003840 + 128t`, `*(0x80008188 + 4t)`, `t`, trig mask, row word `0x41` | One track per call. The type at `0x80008560 + 4t` (0 to 7) picks the response; coefficients are computed each block and ramped over its 32 frames | Signal: `0x80008920 + 8t` (two words), `0x80008580 + 4t` (one word). Control: coefficients `0x80008740 + 32t` (eight words), mix weights `0x80008840 + 12t` (three words), `0x800088e0 + 4t`, the type, flags `0x80008550 + t` and `0x80008558 + t`. Scratch `0x80008720`, `0x80008900`, `0x80008960`, `0x800089e0` |
| `0x4000168e` AMP | buffers, rows, trig mask, retrig mask, a flag byte | For each track, calls `0x40001476` with the buffer, the envelope state, row `+0x6a` (word `0x35`), its trig bits and `t`. That routine runs a stage machine (stages 0 to 6, time tables `0x40013c70`, `0x40014070`) and multiplies the buffer by the ramped level (`0x40001428`) | Control only: `0x800049e0 + 12t` (stage, counter, level). No signal memory |

The core's bank can replace two of them with the same words and less work:
`mods/chain-fast-st` writes its overdrive in the operand of `40000a46 jsr
4000112c`, and its multimode in the chain directory's word 3.

**The stock voices' operators.** `0x40003ee0` sets a voice up (its operators' words
`80h` apart): operator `k` leaves its samples in `0x8000945c + 124h k` and its wave
before the envelope in `0x80008c60 + 124h k`, buffers all tracks share. The update does
not write those pointers, so a test of a stock render must call it first, or it compares
silence. SY SWARM adds three sines at `0x80009c58 + 94h k` and a noise at `0x80009e14`.

**Where the rows come from, and control 6.** At the start of the IRQ
(`0x40000978` to `0x400009e8`) the stock code copies, for each track, 20 bytes
of MAIN's frame (`0x80008000 + 20t`) into row bytes `0x3e..0x51` (words `0x1f`
to `0x28`), and a few single words after them. The scheduler hands a machine's
`update` its `params` as `row + 0x1c` (`0x40004486`), so `params[k]` is row word
`k + 0x0e`, and the Sound's words `0x11..0x1a` are row words `0x1f..0x28`.
**Row word `0x41`** (`params[0x33]`) is the AMP page's **AENR** (AMP
envelope reset; its high byte, 1 by default, 0 when off: seen on the unit),
from MAIN's frame every block (`0x400009d0`, frame byte `236 + 14t`). When it
is not 0, a trig (it sets `0x80008550 + t`) clears the base-width's and the
multimode's memory, the multimode takes its coefficients without a ramp, and
the AMP envelope (`0x40001476`, its row byte `0x82`) restarts on a trig
(MAIN's frame byte `0x1a8`, bit `t`, restarts it too, with a short fade,
stage 6). A machine must leave it: writing it to 0 takes AENR away.
SY ACID 0.4.0 writes it to 0 on purpose for the block of a slide trig over a
sounding note (legato; `mods/acid-st/README.md`); the next block's copy puts
it back.

Its arguments: the row's `+0x52` holds TYPE (a byte) and `+0x56` RESO
(`0..0x7fff`); `*(0x80008188 + 4t)` is the cutoff, 31 bits, the filter envelope
and modulation included. A TYPE above 7 plays as OFF in the stock routine.

**The filter's TYPE on MAIN.** Three parameters are called filter type: ID 62 is
the digital tracks', 61 the analog tracks', 135 the FX block's. Their records
are 52 bytes from `0x4022d83c`. For ID 62, the largest value is at
`0x4022e4e0` (`0x0700` in stock) and its formatter pointer is `0x41ba1e9c`
(`0x40078248`). The FLTR page draws its curve through `jsr 0x4003a674` at
`0x400426fe` (the analog one: `0x400394ea` at `0x400426d4`). The line routine is
`0x400f78bc(bitmap, x0, y0, x1, y1, on)`, y upwards.
The digital FLTR page is layout 11, `0x41ba0580` (44 bytes a layout from
`0x41ba039c`, RAM built by the static constructors): two text pointers, eight
knobs `[63, 0, 69, 0, 70, 71, 0, 0]`, the page index 10. Knob G (`0x41ba05a0`),
right of WDTH, was the free one; `mods/filter-st` puts its RESO there. `0x4004291c`
draws the pages: `0x400424fe` layout 10 (FLTR 1), `0x40042264` layout 11 (FLTR 2).
FLTR 2 knows its IDs one by one:
- `0x400424d4` (`cmpi.l #137,d2`): an ID past 71 gets a dial (at `0x400424c2`) only
  if listed there; the rest go on without one.
- `0x40042364` (`jsr 0x400f8bd0`): the name shown while a trig without locks is
  held. It comes from the 505-entry table alone; an ID past it is 0 by then (d2,
  and the knob in d5), which reads `ERR`.
- `0x4004239e` (`jsr 0x4003a974`: view, bitmap, cell x, cell y, BASE, WDTH): the
  graph. Its band's top is at y `44 - 27 * cell y`, BASE's column
  `20 + 26 * cell x + BASE * 52 / 32768`, the upper one `WDTH * 52 / 32768` further.

**TYPE's icon and knob.** The record of parameter `id` that the static
constructors build is at `0x41ba0a24 + 84 * id`; its icon function is at `+44`
(for 62: `0x41ba1eac`, stock `0x40070b3a(self, raw, bitmap, x, y, state)`, which
clamps to its eight pictures, OFF the last). The pictures are 21 x 17, a word a
column, the bottom row in bit 31. An encoder's step is
`0x40012316(proxy, id, value, delta)`, which returns the new value; `lfo3-st` owns
its first 8 bytes and goes on at `0x4001231e`, `mods/filter-st` the next 8, and the
core `0x4001232e`.
`mods/filter-st` checks every one of these before it writes.

**The TYPE word's low byte.** MAIN sends TYPE to row `+0x52` as a whole word and
AUDIO reads the high byte only. The low byte (`+0x53`; in MAIN's working block
`+83 + 8e * track`) is not always 0, because MAIN smooths that word like the
others. `mods/filter-st` writes it on every `ST_NATIVE_PUBLISH` with BASE/WDTH's
Q. No other module may use it.

**The trig words of a voice.** The scheduler (`0x40004324`) writes this
block's trig bit to `+0x34` and the held bit to `+0x3c` before the update,
and copies `+0x34` to `+0x38` after the render, so an update reading `+0x38`
sees the last block's trig. The native gain ramp (`0x400045a0`, and
`mods/grain-st/tail.c`) sets the voice's gain target to 0 on a block with
`+0x34` set and jumps the gain back to its target on the next (`+0x38`): a
stock voice fades out over its trig's block and starts again at full on its
first sample. The SMZ machines keep this, as stock.

**The AMP on a trig with AENR** (`0x40001476`, stage 5, `0x400015c2` to
`0x400015e0`): over the trig's block the level goes linearly to 0, but the
loop reads the buffer once (its branch goes back past the load), so the
block is the trig block's **first sample held** and ramped to 0; at the
block's end the attack starts (from 0 when the attack index, row byte
`0x6c`, is 0, else from half of its rate, `0x40014070`). A stock voice starts
its new note in that block, which the hold keeps out. On a smooth, steady
sound (any machine, stock or SMZ) the bend into the held ramp and its end
are heard as a click on every trig; a harsh sound hides it. Recorded on the
unit for SY BITS, SP WAVETBL, SP ONE SHOT, FM DTONE and SP GRAIN alike: this
is the Syntakt's behaviour, left as it is.
Row word `0x28`, the drive's dry/wet mix, is therefore **Sound word `0x1a`, a
machine's control 6**: a control 6 above 0 sends the track through the drive's
clipper, with a gain from row word `0x19` (`params[0x0b]`), and makes a stereo
track's R take the native drive on all eight R buffers ("Stereo tracks"). SP
GRAIN keeps control 6 hidden at 0 and writes `params[0x1a] = 0` in its update
(the row is the one the chain reads after the render; mods/grain-st/README.md).
Every SMZ machine now keeps that word dry: each reads its control 6 in its
update and then writes `params[0x1a] = 0` (the stock interrupt copies it from
MAIN's frame again at the next block's start). SY FM DTONE always did (its
FDBK); the SP samplers from 1.6.3 (ONE SHOT's LOOP, WERP's and REPITCH's
BARS, SLICE's GRID), MD KIT from 0.4.1, SY MnM from 0.9.1 and SP WAVETBL from
0.1.1 (A.POS). A new machine whose control 6 is a sound control does the
same.

So the track's AMP is the last stage on AUDIO; level and pan are applied on
MAIN. The drive's clip and the saturating arithmetic of the filters are not
linear, so two signals through a stage do not sum like one. The multimode filter and the envelope run one track per call; the drive and the
base-width filter run on all eight tracks in pairs, from the buffer address
they are given.

### The shared window between the two CPUs

The two CPUs exchange each block through a memory on FlexBus chip select 0,
16 bits wide, with one wait state. MAIN sees it at `0x10000000` and AUDIO at
`0x00000000`. Both CPUs decode 128 KiB there; only `0x000` to `0xfff` is known
to hold memory. Whether anything above `0x1000` exists, or mirrors the first
4 KiB, has not been tested.

| Offset | Size | Use |
|---|---|---|
| `0x000` | 432 bytes | The native frame, MAIN to AUDIO: handshake words at `0x0`, `0x2`, `0x4`, `0x8` and `0xc`, then the parameters. MAIN writes it by DMA; AUDIO copies it to `0x80008000` with the CPU at the start of its IRQ. The core uses byte `0x1a9` |
| `0x1b0` | 1024 bytes | The eight digital tracks' audio, AUDIO to MAIN: 128 bytes (32 Q31 words) per track |
| `0x5b0` | 592 bytes | No access found in either stock image or in the core; AUDIO's boot clears only `0x000` to `0x5af`. On the unit (2026-11-10), `tools/probes/memory-probe-st` held a pattern in `0x5b0` to `0x7df` for several minutes of normal use with no word changed. Stereo tracks use `0x5b0` to `0x7ef` ("Stereo tracks" below) |
| `0x800` | 1024 bytes | Stock boot pages (2 KiB, `0x800` to `0xfff`). After boot the core uses it for the pool and System info mailbox |
| `0xc00` | 1024 bytes | After boot: the core's extended parameter banks (`0xc00`, `0xe00`) |

Both transfers use eDMA channel 47 (TCD at `0xfc0455e0`), started by software
(SSRT, `0xfc04401e`) each block. The TCD moves 16-byte bursts: source and
destination offsets 16, `NBYTES` 16, `SLAST` and `DLAST_SGA` zero. `CITER` and
`BITER` link the channel to itself (`0xde40`: 64 minor loops, so 1024 bytes;
`0xde1b`: 27 loops, 432 bytes). Software waits for `CSR.DONE` (bit 7 of
`0xfc0455fe`) before it reuses the channel.

- AUDIO, at the end of the IRQ (`0x40000ac6` to `0x40000afe`): `0x80003840` to
  window `0x1b0`, 1024 bytes. The flag at `0x4004f6e8` marks a transfer in
  flight; the next IRQ waits for DONE before the scheduler runs. The window
  base is the pointer at `0x4004f6e0`, which stays zero. AUDIO uses no other
  eDMA channel.
- MAIN, in its audio routine: window `0x1b0` to `0x80003d50`
  (`ST_TRACK_PCM`), 1024 bytes, at `0x400a4782` and `0x400a4a74`. Then
  `0x80002000` to window `0x000`, 432 bytes, at `0x400a4dc4`, after the wait at
  `0x400a2036`. While AUDIO is not ready (`0x43bdc824` zero), MAIN clears
  `0x80003d50` instead of reading. MAIN also uses eDMA channels 15, 29, 30, 34
  to 37, 42, 52, 54 and 59.
- What starts the AUDIO IRQ is DMA timer 0's event (`0xfc070003` is cleared at
  its entry). The source of that event, and the time between AUDIO's write and
  MAIN's read, are not recorded.

### AUDIO's SRAM

With `mods/sram-code-st` in the bank, `0x8000a080..0x8000c888`,
`0x800040b0..0x800049e0` and `0x8000d890..0x8000e898` hold bank code. The stock
pitch table that starts at `0x8000a888` (2,048 words, an octave) is then in DDR,
at the bank's `st_pitch_table`. Its stock readers are the `lea` at `400025fa`, `400026e4`,
`40006116`, `40006748`, `40007aae` and `4000915e`. A mod that reads the table
names `0x8000a888` in a `lea table,An` or a `move.l table,Dn`: the module finds
those two forms and changes them at boot. No other form is found.

Two voice tables move with it. `0x8000a080` (two of 257 words) is named by
`move.l #address,Dn` at `40008372` and `40008392`, in SD VINTAGE's update, and
`0x8000d890` (two of 513 words) at `40008e6c`, `40008e72` and `40008f7a`, in SY
BITS'. The updates store the addresses in the voice
(`+0x1b0`, `+0x1b4`, `+0x230`, `+0x234`; `+0xb0`, `+0xb4`, `+0x1b4`). A mod must
not name these two tables: nothing changes its copy of the address.

AUDIO's SRAM is `0x80000000` to `0x8000ffff`; its stack is in DDR (`SP`
`0x48000000`). The boot copies data to `0x80000000` to `0x80007f8f` and
`0x80008000` to `0x8000e89f` and zeroes the rest. FM TONE's scratch is
`0x8000e8a0` to `0x8000f397`, used only once a track has loaded FM TONE. The
tail `0x8000f398` to `0x8000ffff` (3176 bytes) has no known user: no stock
reference was found, and on the unit (2026-11-10) the memory probe found it
zero at its start and held a pattern there for several minutes of normal use
with no word changed. The stereo engine owns it now (next section):

| AUDIO SRAM | Use (samplers-st 1.6) |
|---|---|
| `0x8000f400` | `ST_STEREO_R(t)`, 8 × 128 bytes: R's buffers |
| `0x8000f800` | `ST_STEREO_SIGNAL`, 40 words: R's chain memory (the multimode's second-loop word, the base-width's two words, the multimode's first-loop words) |
| `0x8000f8a0` | 40 words: the drive state from before this block's L drive |
| `0x8000fb50` | the window block's staging (`ST_STEREO_BLOCK`, 560 bytes), read by eDMA channel 46 |
| `0x8000fe00` | `ST_STEREO_FILTER(t)`: R's render filter memory |
| `0x8000fe80` | `ST_STEREO_SCRATCH`: R's PCM during a render, then the fused multimode's first output |
| `0x8000ff00` | the fused multimode's copy of R's buffer |
| `0x8000ff80` | the fused multimode's second output |

The native multimode's first part indexes its tables with the frame word
`0x80008188 + 4t` (its `x` argument) shifted right by 21 and 22, and with
values derived from it: a negative `x` sends those reads outside the tables,
into this SRAM among other places (seen in analog-emu with random words; the
engine's checks keep `x` at or above zero).

### Stereo tracks

A track is mono up to MAIN's mixer, and MAIN mixes it with level × pan gains
(left gL, right gR). For a stereo track, L goes the native way and R is sent
as a difference:

1. The machine's render writes L into its output, as before, and R into
   `ST_STEREO_R(t)` (`st_stereo_claim(t)`, `<syntakt/stereo.h>`). It runs the
   render filter `0x400068ea` on R with L's coefficients and R's own memory,
   and the two gain ramps (`0x400045a0`, `0x400049f4`) from the start values
   L used. Since samplers-st 1.6.7 the filter and both ramps are one loop a
   channel, for mono tracks too, with the natives' own EMAC operations in their
   order (`mods/samplers-st/audio/voice-stereo.c` and `voice-tail.s`; the same
   words, checked in analog-emu). `<syntakt/voice-gain.h>` has the two ramps
   alone, for a machine that does not use the filter.
2. Inside the chain (core 2.5, samplers-st 1.6). The stock chain loads its
   per-track multimode routine with `movea.l 40040f3c,a4` (`40000a72`, the
   chain directory's word 3; the native `0x400019d6` until a bank writes its
   own entry there), so the engine's entry runs at every track's multimode
   call, after drive and base-width have run on the eight L buffers:
   - at track 0's call, R's drive and base-width for the claimed tracks. The
     drive runs from the drive state from before this block's L drive (the
     40 words at `0x800083b0`, kept by the previous chain end: only the
     chain writes them). When every claimed track has OVERDRIVE off (row
     word `0x28` <= 0) and a drive wet weight of 0, the native drive's output
     for those tracks is its dry MAC alone, and the engine runs that MAC
     itself; otherwise the native drive runs on the eight R buffers with that
     state exchanged in. The base-width has no control state, only two words
     of memory a track (`0x800088a0 + 8t`) and the row's poles, so the engine
     runs it on each claimed track with its own code and R's own memory, the
     same EMAC operations per accumulator;
   - at a claimed track's call, the multimode on L and R at once: a copy of
     the native routine's first part (`0x400019d6` to `0x40001ea3`, the
     block's targets; no PC-relative operand, no call, every exit at the
     join `0x40001ea4`), made on the unit from its own AUDIO image when the
     bytes have OS 1.42's fingerprint, ends in `st_mm_fused_tail`
     (`mods/samplers-st/stereo/multimode.s`): the native second part with R
     added, R's three loops on ACC2 and ACC3 with the same coefficients,
     weights and ramps on every frame. R works in the engine's AUDIO SRAM
     (`0x8000fe80` to `0x8000ffff`) at fixed distances from L's scratch.
     Without the fingerprint, R takes the native second part after L's call
     from the same starting words (the track's 14 control words put back,
     R's signal words swapped in);
   - then the AMP envelope (`0x40001476`) on R, from the envelope state the
     AMP stage will find for L (three words, put back after).
   Mono tracks and L are what the stock chain made, word for word, state
   included (`check_chain`, tests/test_st_stereo_natives_emu.py: the engine
   against the stock chain and a native R pass, block after block).
3. At the chain end (core 1.8, `40000ac6`, after AMP and before the track
   DMA) the engine keeps the drive state for the next block and sends
   D = R − L through the shared window, `0x5b0` to `0x7df`: 32 16-bit
   mantissas per track, one shift per track and block
   (D = mantissa << (shift + 1)), the track mask, a tag and the sequence at
   both ends. The block is built in AUDIO SRAM and sent by AUDIO eDMA
   channel 46 (samplers-st 1.6), ascending. A software start runs one minor
   loop: like the stock's channel 47, the TCD links the channel to itself
   (`CITER`/`BITER` `0xdc23`: ELINK, channel 46, 35 loops of 16 bytes). The
   first try, in 2026-11, had `CITER` 35 without the link: only the first 16
   bytes (sequence, mask, shifts) reached the window, never the tag.
4. MAIN adds gR × D to every bus the right gain feeds: the delay input
   (`ev_delay_in`), the reverb input (`ev_reverb_in`) and the two main buses
   (`ev_main_mix`). Left stays gL × L and right becomes gR × R; pan acts as a
   balance. Since samplers-st 1.4 with EMAC: D / 2 is expanded to Q31 once a
   block, and each bus takes four tracks a pass, `acc0 = bus`, two MSACs a
   track (fractional, MACSR `0xa0`: the scale factor works in integer modes
   only, RM 5.3.5), MOVCLR. The 48-bit accumulator holds the pass's sum and
   MOVCLR saturates it, so a clipping bus saturates after each four tracks
   (1.3: after each track). The interrupted code's MACSR, ACC0 and ACCext01
   are saved and put back raw.

Pairing D with its L. MAIN's audio interrupt reads L by DMA (`0x400a4a74`)
and mixes it later in the same interrupt (`0x400a4fce`), and AUDIO can finish
a block at any moment of it: on the unit, with D read at `ev_render_in` and
dropped whenever the sequence moved before the mix, about 20 blocks a second
were dropped, even in STOP. The right channel then switched between R and L
and sounded broken. So D carries a fingerprint of its block's L
(`st_stereo_print`, samples 0, 8, 16 and 24 of each track). At
`ev_render_in` MAIN starts eDMA channel 46 (free on MAIN; its controller
arbitrates round robin, `CR` 6 at boot) to copy the window block into the
STEREO module's state (samplers-st 1.6; MAIN SRAM when the placement moved
it there, DDR otherwise, its lines pushed first): descending, 16 bytes a minor
loop, the channel linked to itself, so it reads SEQ_END first and SEQ last,
the order that makes SEQ = SEQ_END mean one whole block against AUDIO's
ascending write. No transfer starts while the block MAIN has is still the
window's. At the first mix event it fingerprints the L it is mixing
(`ST_TRACK_PCM`) and takes the D that matches: the one copied, or, if AUDIO
wrote since or the copy overlapped a write, a newer one the CPU reads (and
retries when caught mid-write). When AUDIO has not finished a new block,
MAIN mixes the same L again, and the same D with it. The only block never
used is the one a restart left in the window, until the engine has sent one
of this boot. The track is not meant to fall back to mono: `DROP` on the
test probe counts the blocks where no D matched.

Which tracks are stereo (samplers-st 1.4, `sp_stereo_wanted`): a track with
a stereo sample (core 1.8, `st_machine_sample_channels`; SAMPLE-POOL.md) is
claimed in the block it is triggered in (voice + 0x38), while the previous
block still sounds on L or R after the chain, and in a block where its PCM
starts after a silent one. A track with a mono sample is claimed only while
a stereo tail still sounds on R. Not "while the sample plays": in STOP a
looping sample plays on under a closed AMP envelope, and in samplers-st 1.3
that kept the R pass running in silence. A mono sample
costs nothing, a track whose D stays under -96 dBFS leaves the mask, and in
STOP, once the output is silent, the R pass and MAIN's work cost nothing.
"Still sounds" is a sample at or above `ST_STEREO_QUIET` (2^16 in Q31,
-96 dBFS), not a nonzero one: after silence in, the native multimode of
types 0 and 1 settles on a residual of a few hundred (about -138 dBFS) and
never reaches 0 (types 2 to 6 take 220 to 930 blocks), so in samplers-st
1.3 a track that had played a stereo sample could stay stereo, its R pass
running every block, for good. With the threshold every
type's tail is quiet within 12 blocks of silence (analog-emu,
`tests/test_st_stereo_natives_emu.py`).

The gains are the stock kernels' own: each kernel ramps a track's gain over
the block from the value in its state array to the target and stores the end
value back. At the events the arrays hold the end values; MAIN keeps the
start. Right-channel state arrays (tracks 0 to 7 first): delay `0x80006308`,
reverb `0x800062c0`, main bus `0x8000e160` (bus `0x8000dad0`), direct bus
`0x8000e110` (bus `0x8000dfd0`).

| Address (AUDIO) | Size | Use |
|---|---|---|
| `0x8000f400` | 1024 bytes | R buffers, 8 × 32 Q31 |
| `0x8000f800` | 160 bytes | R's chain memory: multimode `0x80008580` (8 words) and `0x80008920` (16), base-width `0x800088a0` (16) |
| `0x8000f8a0` | 688 bytes | the chain's control state from before the L pass (after a chain end: the L pass's, for the next block): drive `0x800083b0` (40 words), flags and types `0x80008550` (12), multimode coefficients and mix weights `0x80008740` (88), `0x800088e0` (8), AMP `0x800049e0` (24) |
| `0x8000fb50` | 688 bytes | where the engine stages the block it copies to the window (samplers-st 1.3: the second copy of the control state) |
| `0x8000fe00` | 128 bytes | R's render-filter blocks, 4 words per track |
| `0x8000fe80` | 128 bytes | render scratch for R |

Window words: `0x5b0` sequence, `0x5b4` mask, `0x5b8` eight shifts, `0x5c0`
the fingerprint, `0x5c4` the tag `STR2`, `0x5c8` blocks with a stereo track,
`0x5cc` chain-end calls, `0x5d0` to `0x7cf` the mantissas, `0x7d0` the
sequence again; `0x7e0` to `0x7ef` a profile for test pages
(`<syntakt/stereo.h>`). AUDIO writes in ascending order, so MAIN reads
`0x7d0`, the block, then `0x5b0`: equal means one whole block. The window is
not cleared at boot: MAIN needs the tag. With no stereo track the engine
writes one block with an empty mask and then leaves the window alone until a
track is stereo again; MAIN takes that block, while it is current, as
nothing to mix.

Measured on the unit (2026-11-10, test build: R is the same sample 10 ms
behind, `mods/samplers-st/README.md`), CPU A: 8 sampler tracks 52 % mono, 99 %
stereo; 4 stereo samplers and 4 FM TONE 99 %, and the FM tracks start to
break up; 3 stereo samplers, 4 FM TONE and the probe 93 %; 7 stereo samplers
93 %. A stereo track costs about 6 points, as much again as the whole mono
track: the native chain, run a second time, is most of a track's cost.
With 7 stereo samplers the profile was, in permille of the block: state
copies 20, drive and base-width 66, multimode 110, AMP 17, sending D 60 (word
by word then), the samplers' whole renders 324. In STOP, CPU A 43 %: stereo
costs nothing there.

With the fingerprint pairing and CPU writes (2026-11-10, 7 stereo samplers and
the probe; the R channel audible as width): CPU A 93 %, CPU M 88 %; profile
state 20, drive and base-width 66, multimode 110, AMP 7, sending 80, renders
322; MAIN reading D 38 and mixing it 43 (permille of MAIN's block); DROP 0,
TORN 0, LATE and AGAIN 10 each over several minutes. 8 stereo samplers: CPU A
99 %.

Instruction counts (samplers-st 1.4, 2026-11-10; Unicorn for integer code,
analog-emu's core for EMAC code; instructions, not cycles), per 32-frame
block, against 1.3:

| Part | 1.3 | 1.4 |
|---|---|---|
| a sampler track's PCM, mono / stereo sample | 2479 / 3456 | 679 / 969 (824 / 1129 in C) |
| the chain end's own code, 8 stereo tracks | 13685 | 9478 |
| the R drive, 8 stereo tracks, OVERDRIVE off | 8111 | 2080 |
| a stereo track's voice tail (filter and ramps, L and R) | 3137 | 2581 |
| the R multimode, a track (by type) | 3092..3130 | 2940..2949 |
| MAIN, gR × D, one bus, 8 tracks (with D's expansion, once a block) | about 6400 | 3250 |

Most of what is left is native and at its floor: the multimode's three
per-frame EMAC loops (about 2700 a track), base-width (about 330 a track)
and the AMP envelope (about 380 a track). Not yet measured on the unit.

### PAN on MAIN: the working rows (OS 1.42)

Read from the stock MAIN code for POLY 1.11's SPREAD:

- Each block, `400a4a7e` calls `400979ca`, which rebuilds the whole working
  block at `0x80006348` (the parameter area, `0x754` bytes: a header and 13
  rows of 142 bytes from `+1Ch`) from the smoothed parameters at
  `0x800021b0`. Then come modulation (`40097b74`), the LFOs (`4011942a`) and
  the publication point the core observes as `ST_NATIVE_PUBLISH` (`400a4b56`).
  A value written into a row after modulation lasts one block only.
- PAN is row word `2Fh` (`working + 1Ch + 8Eh·t + 5Eh`), signed 16 bits:
  `100h` hard left, `4000h` centre, `7F00h` hard right (Q8, like the other
  parameters; modulation can leave it up to `7FFFh`). The mixer (`4008f242`, called at `400a5046`)
  walks the same block from `working + 8Eh·t`, so its record's `+122` is this
  word, and passes it to the pan law `400a1792`, which subtracts `100h` and
  clamps to `0..7E00h` before computing the left and right gains.

### Units and limits

- Pitch Q16, parameters Q8, playback cursor Q12. Write the unit in every function.
- A large Q12 limit sets the sign bit. Compare cursors as unsigned when the limit
  is high.
- The longest sample tested was 524287 frames.
- The MCF54415 has EMAC and no FPU. Use integer and fixed-point code.

## 7. Pool, extended controls, and the UI

- `st_machine_sample(slot)` returns a borrowed `{frames, pcm}` for a project pool
  slot, or null. Check it on every update, because the sample can be replaced.
- `<syntakt/kit.h>` (MAIN): `st_kit_track_machine(t)` and `st_kit_track_value(t, slot)`
  read track t's machine type and stored Sound values from the playing Kit (`*43bd843c`;
  Sound t at `+2a + t * 123`, values at `+14 + 2 * slot`, machine at `+a2`, as the native
  publish `400a2e1a`/`400a2d3c` copies them to `800021cc` and `80002f50`). Use it for
  another track's state in a UI: the SRAM copies change only when that track plays.
- `st_machine_cursor_publish(track, pcm, frames, position, active)` (AUDIO) gives
  MAIN's display a playhead; `api->cursor(track, slot)` lends it while the
  slot's PCM matches. It finds the core's record through the ABI directory;
  before samplers 1.6.2 it looked at a stale address (from core 2.2.0 to 2.6.x
  no playhead arrived). Core 2.8: tracks 8..15 are each track's second record.
- `st_machine_marks_publish(track, pcm, frames, marks)` (AUDIO, core 2.11) gives
  MAIN's display 16 marks of 16 bits for a digital track (0..7), their meaning
  the machine's; `api->marks(track, slot)` (UI API 10) lends them while the
  slot's PCM matches, as a cursor. MAIN reads them with the cursor records
  when its display asks (query 6), not every block. SP GRAIN's grains:
  `mods/grain-st/README.md`. On an older core the publish does nothing.
- `st_machine_sample_wavetable(slot)` (core 2.8) returns the waves (1 to 64) of a
  canonical wavetable in that slot, or 0. Its PCM is `st_machine_sample`'s, mono;
  `st_wt_offset(waves, level, wave)` (wavetable.h) finds a wave at a level.
- UI API 9 (core 2.8): `api->wavetable_level(slot, level, out, max)` reads one
  level of a wavetable from eMMC for a display; UI task only, once per slot.
  `api->sample_wavetable(slot)` gives a slot's waves (or 0), cheap, for lists.
  `api->sample_read(slot, first, count, out)` reads any slot's frames (a stereo
  sample's L) from eMMC for a display; count 0 gives the slot's frames.
- `st_machine_extended(params)` returns the extended words for controls 8 to 27,
  or null. Null means the value has not arrived yet for this machine type. Keep
  your own default. Never read the null case as zero.
- The UI descriptor (`st_machine_ui`) needs `machine-ui-v1`. If any machine in a
  bank has it, every machine in that bank needs one. The builder reports
  `machine-ui-v1 requires a UI descriptor for every machine`.
- Callbacks that read a field added after UI API version 1 check `api->version`
  first (`machines.h`).

## 8. Modules: events

The event IDs and signatures are in `elekloader/sdk/include/syntakt/modules.h`:
tick, draw, key, encoder, settings, render in and out, file routing and writes,
MAIN mix, the mixer FX events, and the native transaction collection (event 11,
`native.h`). A subscription can also name a view (`ST_EV_VIEW`) or request the
pre-native KEY phase (`ST_EV_PRE`).

### Native MainScreen stack (OS 1.41)

MainScreen show `40033b74` publishes persistent children through `400ffd62`
and manager push `40100bc2`; the parameter switch uses `401015b8`. Publication
order is `+228h`, current parameter `+c0h`, `+e8h`, `+218h`, `+f0h`, `+220h`.
The current parameter is therefore not normally the stack tail. Permanent
mute is the separate transient child at `+230h`.

Native list unlink `401bb31c(node)` and insert-before
`401bb2f6(node, position)` only change links, not shared ownership. The
manager's mutex is at `+4h`; its native guard constructor
`4016e76a(guard, mutex)` stores the pointer and a held byte in an 8-byte
guard, released by `4016e790(guard)`. Native manager removal
`40100d20(manager, shared_pair)` detaches/removes that view while retaining
other nodes. ARP 1.10.2's native-stack regression executes these routines
when creating below mute and then removing mute; no list primitives are
mocked. Highest opaque remains MainScreen because both overlays are
transparent.

The manager (UI controller `+40h`) has a list sentinel at `+14h`, tail link at
`+18h`, and highest opaque node at `+1ch`; a node holds its view at `+8h`.
Native draw traversal is `401007ce`. View manager pointer is `+2ch`, and its
closed flag at `+30h` is a byte. Provenance and executable checks:
[TRIG/ARP investigation](TRIG-ARP-MUTE-INVESTIGATION.md) and
`tests/test_st_arp_native_stack_emu.py`.

OS 1.42's native Bitmap constructor is `400f72be(object, width, height,
pixels, mask)`; `400f7fb6` fills a clipped rectangle and `400f8f70(dst, src,
x, y, flags)` blits it. An eight-word owned object can borrow retained pixel
and mask arrays without heap allocation. For 128x64, each array is 256
big-endian words: two words per column, with y=0 in bit 31 of the first and
y=63 in bit 0 of the second. A zero mask bit preserves the destination pixel.
This layout, clipping and masked blit execute against the supplied 1.42 MAIN
in `tests/test_st_playhead_emu.py`; Playhead 1.2 caches its selector this way.

The native three-pane list (`400fad82` constructor, `400faa2e` draw) uses the
base list painter `400f572c`. Per-list fields are viewport x/y at `198/19c`,
width/height at `1a0/1a4`, row height at `1a8`, visible row count at `1c`, and
header height at `84`. The base painter starts rows at viewport top minus six
pixels and, for a titled pane, subtracts another eight. Item constructor
`400fa84c`'s third callback receives `(capture, item, bitmap, x, y)` after the
label and before native selection XOR (`400f59ec..400f5a8c`). Sample Manager
uses this owned callback for the right size column. Small-font lookup is
`400f9478(view+94)`; ASCII font data has default width at +0, optional signed
widths at +8, and one-pixel inter-glyph spacing (`400f9482/400f9584`). These
facts execute against OS 1.42 in `tests/test_st_manager_draw_emu.py`.

On OS 1.42, `4016e044()` returns the root owner from singleton `444e2334`,
not the controller. Native composition at `4000a21a..4000a220` passes
`root+0x40` to `4010095c`, which reads the controller's dirty byte at +0x20.
Request function `40100966(controller)` sets that byte. Thus the effective
dirty address is `root+0x60`; `root+0x20` is unrelated. Playhead 1.2.1's
regression executes the real getter, request function and compose gate to
verify that key-driven redraws reach native composition.

Manager push `40100bc2` calls visibility recomputation `40100ade` before
the new view's attach callback. Visibility calls `4000a0e6`, which composes
the UI synchronously and reaches the patched `core_tick` call at `4000a220`.
State published before push must therefore be valid for a reentrant tick.
`tests/test_st_arp_reentrant_view_emu.py` executes this chain; LCD work after
the tick (`4000a22c` onward) is its explicit composition boundary.

Native close `400ffd02(view)` marks the closed byte and requests deferred
manager cleanup (`+22h`); it does not destroy the view. A native shared owner
can outlive removal, delaying the view destructor. The ARP retained-view
regression executes `4017cdee` shared-pair copy and `4016dde8` release to
exercise that lifetime. Screen redraw (`400ffc5e`) and LED invalidation
(`400ffc96`) are separate flags; the native LED frame is `400094f4`, with
manager gate `401007ae` and reverse LED walk `40100856`.

Deferred cleanup `40100ea4` removes closed nodes then calls visibility;
visibility can re-enter core tick and close a view already visited by the
walk. Stock `40100f2c..40100f3e` clears manager `+22h` after that callback,
losing the new request. Core 1.8.2 clears it before visibility, preserving
new closes without changing the 18-byte window's instruction count.
`tests/test_st_view_cleanup_emu.py` executes the full native cleanup and its
reentrant tick; direct shared-pair removal is not an equivalent test of this
deferred path. [Patch details](../mods/core-st/VIEW-CLEANUP.md).

## 9. The sequencer's step per track (MAIN, OS 1.42)

The native sequencer tick is a forced interrupt at `0x4008c99c`. It runs
every 900,000 units of the native clock. For the 13 tracks (FX is track 12)
the next steps, ticks within the step and last steps are the byte arrays at
`0x43bd83fc`, `0x43bd8409` and `0x43bd8416`, respectively. At tick zero the
sequencer prepares the step's trig and enqueues it a step ahead with its
microtiming. The step advance and wrap are at `0x4008d16c..0x4008d198`.
The track's length is the word at `pattern + 0x499 * t + 969` when the
pattern's byte at `+0x21379` is set. Otherwise it uses the pattern's
length at `+0x21374`.

For global straight-grid phase, `800046ec` is the current MAIN audio-frame
time and `800046e8` the next sequencer deadline. The interrupt advances the
deadline by 900,000 units at `4008c9d6..4008c9e6`. The master step at
`43bd83c0`, the tick within that step at `43bd83c2` and the master scale at
`43bd8468` describe that upcoming tick. The scale indexes the seven native
step lengths at `401dac58`; see `4008d2de..4008d302` and
`4008d530..4008d552` for the tick and step advances. A straight quarter has
24 native ticks. Use the deadline relative to the frame time to locate the
block between grid lines. Transport `43bd83bc == 1` is running.

The UI copies are the byte arrays at `0x444e3370` (last) and `0x444e337d`
(next), written in the tick's copy loop starting at `0x4008d1f8`.
Playhead's adaptations use the two trig sites at `0x4008cf78` and
`0x4008cf8c`, the mid-pattern trig site at `0x4008c27c`, the UI copy site
at `0x4008d230` and the LED accessor site at `0x4008b7be`.

The current pattern and its Kit are at `0x43bd8430` and `0x43bd843c`.
The next pair is at `0x43bd8438` and `0x43bd8444`. Live Kits are at
`0x41ad6134 + k × 0x1618`, k < 128. An encoded Kit slot (0x1600 bytes) uses
[0, 0x14d2) natively, LFO3 [0x14e0, 0x15d0), COMP [0x15d0, 0x15e0), and
Playhead [0x15e0, 0x15f8).
On OS 1.42 a native edit of a kit ends in `KitActive::kitChanged`
(`0x40172414`, vtable `0x401c3694` +0x5c; KitActive at application `+0x130`,
kits at its +0x10), which re-encodes the Kit into its mirror slots: what survives a
power cycle without a project save.

`KitActive +0x20/+0x24` is a vector of pointers to arrays of 128 encoded
Kits: `4001082e` adds `k*0x1600` to each before queuing `4000ea98`.
`+0x2c/+0x30` is a vector of individual encoded slots of the selected Kit:
`400109ba` passes each unchanged to `4000eac8`. Both jobs invoke the native
Kit encoder. These pointers are not full project-container addresses.
Core 2.8.1 reads the current registrations for query 34's appended capacity
(host API 19), so COMP does not depend on LFO3 to recognize either mirror.

Core 2.9 corrects the owning object: `4016e9c8` publishes the heap-allocated
UI project model through `444e23f4`; its constructor `4001bb10` sets vtable
`401c5708` and constructs KitActive at `+130h` (`4001bbc2..4001bbc8`).
The raw live project at `40a39b18` is not this model. `4001b336` registers
a full project's `container+2e0200h` Kit array through `401728b0`
(`4001b36e..4001b37c`), then its 128 pattern mirrors at `container+200h`
with stride `5c00h`. This native array registration authorizes the associated
full-container context; an individual slot registration alone does not.

FUNC + YES on the MainScreen (key 12 with FUNC, `400341a0`) calls the quick
save `4001a8d2(obj, temp 1, pattern, 1, 1)`: pattern k is encoded
(`400a8264`) into `40607754` and written (`40111c0c`, 5C00h bytes) to slot
128, the Temp Area, at `(k*5C00h+200h)>>9`; then Kit k (`41ad6134 +
k*1618h`) is encoded (`400a78f4`) into `40600554` and written at
`(k*1600h+2E0200h)>>9`. FUNC + NO (`4001b168`) reads the pattern into
`40601b54` and decodes it (`400a80c0`), then the Kit into `405fe354`, decodes
it (`400a78a0`) and calls `kitChanged`. Live patterns are `40a39b34 +
k*2138Ch`, directly before the Kits. No project container is involved.

OS 1.42 native Kit new/encode/decode are `400b3384`, `400a78f4`, `400a78a0`;
native memcpy is `4011613c`. Core 2.4 owns their task-side notifications.
The two FX VCA gains are D1/D3 at `400905b6`; native clamp/stores continue
through `400905da`, writing hardware context +70/+72 (decimal). The fixed FX
ADC pair is `80003c50/80003cd0`, 32 signed Q31 frames each, between the IN
pair (`80003b50/80003bd0`) and the digital tracks (`80003d50`); the Recorder's
FX TRK source (1.4.3) records it. `ST_EV_FX_CV`
modifies only the two gains. Native MOVCLR leaves ACC0/1 empty at this site;
callbacks may use them and must preserve ACC2/3. This is not the MAIN mix.

Key IDs used here beyond `mods/core-st/README.md`'s: TRK = 2 (MainScreen's key
switch at `0x40033f0a`, case 2, pushes the TrackSelectionView), UP = 14,
DOWN = 15, LEFT = 16, RIGHT = 17. SONG MODE = 5, SETTINGS = 6, FX = 7, YES = 12, NO = 13
(the full list, 1 FUNC to 24..39 TRIG 1..16, follows the key/LED table at
`0x401d7400`). That table starts with 48 names in panel order (`1`..`16`, BANK,
PTN, TRK, FUNC, PATTERN MENU, GLOBAL, FX, TEMPO, RECORD, PLAY, STOP, TRIG,
SYN, FLTR, AMP, LFO, YES, NO, LEFT, UP, DOWN, RIGHT, PAGE, then the
encoders A..H and LEVEL/DATA), then their key codes from BANK on, then a
39-entry list (`0x401d765c`) of each key's LED id for the LED setter
`40008220(manager, led, mode, palette)` (ids 1..44, checked by
`40113d6c`): trigs 1..16, BANK 17, PTN 18, TRIG 19, SYN 20, FLTR 21,
AMP 22, LFO 23, PAGE 24, STOP 25, TEMPO 26, YES 27, NO 28, UP 29, LEFT 30,
DOWN 31, RIGHT 32, FUNC 33, PATTERN MENU 34, GLOBAL (SETTINGS) 35, FX 36,
RECORD 37, PLAY 38, TRK 39. Seen on a unit: 35..38 light SETTINGS, FX,
REC and PLAY; Perf FX 0.8 lights the arrows, 29..32. The main loop builds each KeyEvent (`0x400f970c`, vtable
`0x401c23f4`; code at +12, flags at +16) at `0x4000b416` from the queued
message's words, then calls `ev_key` at `0x4000b420`; nothing before the
views rewrites +16. Flags (tested by `0x400f97b4..0x400f9800`): bit 0
pressed (clear: released), bit 3 auto-repeat, bit 5 long press; bits 4
and 6 are tested too (meaning not recorded). MainScreen's switch
(`0x40033f0a`, case 6) takes one path with bit 4 set; otherwise it tests
bit 5 with `0x400f97c4` and builds the LED INTENSITY quick view
(QuickLedIntensityView, constructor `0x400c6b20`) at `0x400348e2`. A global
`ev_key` subscriber therefore sees the long press of SETTINGS and can
consume it; this is a static reading, not yet observed on a unit. The MainScreen's header (`0x40032b0e..0x40032b72`) draws the tempo
(`0x402d7010`, BPM × 120; `0x4013273e(tempo, 120, 1, 1)` splits it) as `%d.%d`
right-aligned to x 125 in the font `0x443da1f0`, and the metronome at x 117 −
the tempo's width, rows 55..62 (`0x400f8dac`, y 55 or 56). The active track is `0x4001ff74(app + 0x30)`, app = `0x4016e804()`.

MainScreen's periodic closure at `0x400316d2` independently polls TRK at
`0x4003170a` and invalidates the whole OLED at `0x4003171c` whenever the
key is down. Core 2.15 branches from `0x4003170a` to `0x40031724`.
Native invalidations for actual view and parameter changes still reach
the draw gate. The TrackSelectionView's key and LED routines are separate.

### MAIN output taps (OS 1.42, core 2.15)

The pinned OS 1.42 mixer at `4008f242` runs from the render IRQ call at
`400a5046`. It combines and scales USB MAIN PCM at `8000ded0` before
`4008fbec`. The scatter at `4008fc00` writes the left and right
words to USB slots 0/1 at `80004760`, with an 80-byte frame stride.
After the mixer returns, the mode query at `400a504c` still has the codec
TX pointer as the first stack argument. The physical L/R words are 5/3
in each eight-word frame. The cache flush starts at `400a5306`
and the analog-control send at `400a538a`. The native runtime byte
`8000313d` gates physical output, including the VCA-control branch at
`400908c2`. The Beat Repeat tests check the stock scatter, mode query,
VCA gate and exact PCM conversion using the pinned firmware.

Core 2.15 replaces MAIN after the late gain rows at `4008fb20`, `4008fb70`,
`4008fb8c` and `4008fba4`. The rows still commit 32 gain increments each.
The FX sends run earlier and feed persistent delay, reverb and analog FX
state. The analog FX codec loop at `4008fcca` continues. The USB packer
contains input lanes read from the previous block by `4008ee86`, and the
mode-5 USB output can select individual lanes at `400a5088`. Keep their PCM
current during replacement. The stem scaler selected at `4008fe08` can
specialize its constant-gain path with identical PCM and EMAC state.
The parameter smoother call at `400a4a7e` runs all 938 filters in their
original order, with four pairs per loop branch during replacement.


### MAIN mixer preview ABI (OS 1.41, core 1.9)

Verified against the supplied OS 1.41 and analog-emu's ColdFire interpreter:
the mixer call at `400a4fce` calls `4008f1ca` with three C stack words. The
third (`A6+16` after LINK) is the mixer record retained in A2. Native mixer
frame size is 556 bytes; D2-D7/A2-A5 occupy its bottom 40 bytes. Continuation
`4008fb38` initializes the remaining output locals, combines ADC `8000ded0`
with preview `8000dfd0`, and runs native USB/codec output before restoring
MACSR 20h, callee saves, A6 and SP at `4008fea4..4008feb8`. The codec TX ring
base is `80000000 + (4553f6dc << 10)` in this path. The reduced recorder mixer
clears six 256-byte buses starting at `8000dad0`, invokes its clock/preview
callback, initializes MACSR A0h and ACC0..3, then enters that continuation.
The cfbench test compares the codec frame against the complete original
mixer and checks USB MAIN against an independent numeric oracle. These are
controlled interpreter fixtures, not physical audio or DMA timing tests.

### MAIN DDR: the native heap and the retired sample blob (OS 1.42)

The native heap (`fw_malloc` `401036d0`, `fw_free` `401038d6`, the core's
`host->storage->alloc`) is a binary buddy allocator. Its control block at
`402d5324` holds {1, arena `444e48c0`, end-bit map, free-list heads
`454e48c0`, 20, `100000h` units}: 16 MiB in 16-byte units, orders 0 to 20,
one free list per order, an end bit per unit for `free`. A request is rounded up to the
next power of two of units, with no header: `400000h` bytes take an order-18
block, `400001h` an order-19 one (8 MiB). Free blocks hold {checksum, previous,
next} and their size in units in their last word. This was measured by running
the stock 1.42 `malloc`/`free` on a synthetic arena in Unicorn (with `FF1`
emulated, which Unicorn lacks). There, one 64-byte block in each 8 MiB half
leaves 16.00 MiB free with 4 MiB as the largest block, and a 5,760,000-byte
request fails.

Stock OS 1.42 built all 64 stock samples into one aggregate at `4584f2c5`
(uncached `4d84f2c5`, getter `40082a48`, builder `40082334`, called only from
`4008287a`) and sent it to AUDIO from `40082f90`, reading `4d84f2c1` and
`4d84f2c5` (`40082fb6`, `40082fe0`). Core 2.0.1 replaces that call and those
reads (`core_pool_blob`, `core_pool_count`, `core_pool_map`), so no stock MAIN
code writes `4584f2c0..4784f2c0` any more. A 16-word ring at `4d84f280`
(`40003c90`, index & 15) ends just below it. `tools/study_st_main_high_ram.py`
checks these facts and lists every value in the area that the reached code
names. All of them are explained (coefficients, ASCII, a float), with none
left over. `<syntakt/high-ram.h>` gives the area's windows to their owners.
The resident core keeps `46000000..46020000` from version 2.13.0. Earlier
versions ended at `46010000`. In an emulated 2.13.0 boot with a Microtune
bank, MAIN CPU accesses to the added 64 KiB stayed within the 216 bytes of
linked BSS there, and the DMA trace reported no access in that window. A
64-slot sample transfer also left the added window intact. Validation on the
physical unit is pending. Performance FX 0.7.0 and later use the following two
10 MiB windows for stereo history and a frozen take (page 4, MASHUP, reads
the history and adds none), from `46020000` to
`46a20000` and from `46a20000` to `47420000` (exclusive ends).

## 10. Not recorded in this repository

- The names of the menu categories 1 to 14, other than 5, 10 and 11.
- The names of the stock routines the audio code calls. Only addresses and the
  call order are recorded.
- The meaning of the voice bytes not listed in section 6.
- A test that runs AUDIO callbacks from public inputs only. Running them needs
  the stock state set up first. Section 6 says what such a test has to check.
