# 128 steps (seq128-st)

OS 1.42, core 2.17 (host API 29). Needs the internal services `state-st`
1.1 and `seqstep-st`, which the bank builder adds before it.

Tracks up to 128 steps, with no setting: with the module in the bank a
track (or a pattern, in pattern scale mode) goes on past 64 in the scale
menu, and its steps 65..128 are edited on pages 5..8 with the stock editor.
Without the module, or before a track goes past 64, everything is the
stock's. Every track of all 128 patterns, the FX track too (13 tracks), may
be 128 steps long.

Version **1.0.1** permits track lengths 65..128 in per-track scale mode
with any **M.LEN**, including 64, 96 and 129. Changing M.LEN keeps the
chosen track lengths and edits on pages 5..8. M.LEN retains the stock
master reset/change behavior; a finite value can restart a long track
before it reaches its end. No core update is required.

- **Pages 5..8** with the stock editor: PAGE, PAGE + TRIG 1..8, the page
  LEDs (page 5 lights like page 1; the PAGE key's LED white while steps
  65..128 play, red in grid recording on pages 5..8).
- **Page loop over 8 pages** (PAGE + TRIG 9..16), kept with the pattern.
- **Live recording**, **copy, paste and clear of whole patterns** (undo
  too), **LFO3 and ARP lanes** in steps 65..128, POLY's recorded chords
  (POLY 1.11.3), Playhead's orders over the whole length.
- **158 parameter lanes per 64 steps** (the stock keeps 79 per pattern).
- **Kept**: in RAM across pattern changes, in a working copy on the eMMC
  written at power-off (a power-off without saving keeps them as the stock
  keeps steps 1..64), and in a file per project, saved and loaded with the
  project, copied or dropped with the project manager's paste, clear and
  delete, found again when the web Transfer moves, copies or swaps a
  project, and carried by the web Transfer in the project's `.stprj`.
- **MAIN CPU**: no measurable change (device-confirmed).

The stock keeps and saves steps 1..64 as always: a project opened on the
stock OS, or without the module, plays its tracks at 64 steps. The design
and its measurements are in
[docs/SEQ-128-STEPS-FEASIBILITY.md](../../docs/SEQ-128-STEPS-FEASIBILITY.md);
version numbers 0.x below are the prototype's, before 1.0.0.

**158 lanes per 64 steps (0.12, state-st 1.1).** A lane is one parameter of
one track locked over 64 steps; the stock keeps 79 per pattern (its saved
block holds 80, LFO3/ARP lanes included). Here steps 1..64 and steps 65..128
each hold 158:

- steps 1..64: the live pattern holds every lane; the stock block keeps its
  79 (fewer with LFO3/ARP lanes: `lfo3_native_keep`, set by state-st, read
  at the stock compress's lane cap, 400a81f4), and the pattern's record the
  rest, so they are kept at power-off and with the project as steps 65..128
  are. A lock edit the stock would refuse ("Lock mem full!") is accepted
  while the lanes stay at 158 or fewer (`seq128_update_done`);
- steps 65..128: the record keeps every column; a new lane past 158 is
  refused with the stock's message;
- the module raises state-st's `lfo3_lane_limit` to 158, so its guards
  (LFO3/ARP lanes and native lanes together) count to 158.

## The store on the eMMC (steps 4b and 4c)

In the eMMC gap (`03400200..0f400000`, measured blank but for one leftover
of the October study firmwares at `0e400000`):

| from | what |
|---|---|
| `03500000` | the working table, two records of 32 KiB |
| `03510000` | the working copy: two copies of 64 KiB of each pattern's record (16 MiB) |
| `04510000` | the catalog, two records of 32 KiB |
| `04520000` | the project files, in blocks of 32 KiB, up to `0f000000` (5468 blocks, 171 MiB) |

A record of two is always written where the newer valid one is not, so a
cut leaves the one before whole.

- **The first time.** At the first tick with no catalog, the UI task reads
  all of the store, 64 KiB a tick (about a minute). The tables, copies and
  catalog must read blank (or be 0.9's zone, `03500000..04fa0000`, where
  0.9's table is); a block of the files' area that does not read blank is
  marked in the catalog and never used. A project save during the scan is
  written when it ends.
- **The working table** names a project file (the one last saved or
  loaded) and says, for each pattern, where its record is: nowhere, in that
  file, or in one of its two working copies, with its CRC.
- **Power-off.** The stock's power-off handler writes its state image, then
  the hook at `400bd3fa` runs with interrupts masked. The playing pattern's
  record is made from wherever its halves are (not while a swap or a pattern
  change is on its way); each record that differs from where the table says
  goes to its other working copy, 1 MiB at most, with the stock's own writer
  (`400bce58`); then the table.
- **While running,** more than 12 records waiting (other patterns than the
  playing one) are written one a tick, so a power-off has at most that many.
- **Boot.** At the first tick the newer valid table is read, then each
  record from the file or the copy it names; one whose CRC disagrees is
  dropped (that pattern plays 64 steps).
- **Project save** (core 2.17, host API 29: notification 40 `{slot,
  result}`). A file for that slot goes to free blocks, wherever they are:
  the catalog chains them (for each block, the next of its file), so free
  space never splits up and nothing needs defragmenting. It holds a
  header block (for each pattern, a CRC of its encoded steps 1..64 as saved
  in the working project at `40653514 + 200h + 5C00h × k`, and its record's
  place, packed size and CRC), then the records, packed (PackBits). Then the
  catalog names it (the file before stays until then), then the working
  table. With not enough free blocks the save writes nothing (the stock's
  save is done; the working copy keeps steps 65..128).
- **Project load** (41 `{slot, 1}`). The steps 65..128 of the project before
  go (no swap: the live patterns are the new project's); the file the
  catalog names for the slot is read; a pattern whose steps 1..64 are not
  the ones it was saved with (the slot saved without the module, cleared,
  pasted over) opens with 64 steps.
- **NEW PROJECT** (27): every record is cleared.

**Space.** A record holds a pattern's tracks past 64: each takes 1104 B and
128 B per lock column with a lock, then its lanes of steps 1..64 past the
stock block, 130 B each. A normal 128-step pattern takes a few KB; 13 tracks
with 158 lanes in each half, 44 KB (records of B000h). Packed, a project's file is its records;
the 171 MiB hold every project in normal use, and about 40 with all 128
patterns at 128 steps and 158 lanes per half.

## Transfer (step 6, core 2.17)

A project's file travels with its `.stprj`: the web's Transfer reads it with
the project and writes it after the project (host API 29, `syntakt/data.h`).
The paths, N = 1..128 as `/projects/N`:

| path | what |
|---|---|
| `/seq128/N` | read: `struct xinfo` (32 bytes, big-endian: magic `S12X`, version 1, size, slot, seq, header bytes, records bytes, parts) of the slot's file; parts 0 when there is none |
| `/seq128/N/i` | read: part i, the store's own block: 0 the header (2560 bytes), 1.. the packed records, 32 KiB each |
| `/seq128-in/N` | read: starts an import into slot N (its `xinfo` now) |
| `/seq128-in/N/i` | write, then read back: part i of the file to import; the header (0) last |

An import writes its parts into free blocks; the catalog names them only when
the header comes and checks (magic, CRC, the slot it names, which the web sets
to N), every record part is there at its length, and every record unpacks to
a valid record with its CRC. Then the parts read back as they are and none can
be written. Into the slot the working table names, that table's records go to
the working copy first. A refused header fails the transfer ("Mod object
refused") and leaves the catalog as it was; its blocks are free again at the
next import.

The transfer's task and the UI's take the store in turn (`held`): a route
while the UI holds it is refused (the web retries), and a save, a load or NEW
PROJECT while the transfer holds it waits for the next UI tick.

## Use

- **Scale menu, per track:** the active track's length goes on past 64, up
  to 128, when the pattern is in per-track scale mode and its master length
  is INF or a multiple of 128 (otherwise it stops at 64, as the stock). FUNC
  rounds to 16 as in the stock; PAGE steps 16, 32 .. 128 and round. LENGTH
  reads `n/128` whole in the firmware's 5 x 9 font, on the large font's
  bottom line, centred where the stock's value is, from the left edge when
  it is wider (0.20; 0.4 to 0.18 in the small font, 0.19 the length large
  and `/128` small).
- **Scale menu, pattern mode (0.18):** the pattern's length goes on past 64,
  up to 128, from a stock length of 64 (from another, the stock gets 64
  first); every track takes it, as the stock sets them all. The stock keeps
  64; the module plays the length: each track wraps at it, and the master
  counter (`4008d564`) and a pattern change at the end of the pattern
  (`4008d2c6`, the cycle when no song row sets a length) wait for it, so
  pattern changes and song mode come after 128 steps. Switching to
  per-track mode keeps each track at the pattern's length (as the stock
  does); back in pattern mode, tracks of different lengths play the stock's
  64 and keep theirs until the menu sets the pattern's length again.
- **The first time** a track goes past 64, its steps 65..128 start as a copy
  of steps 1..64, with their locks. Back to 64 or less, the track plays as a
  stock track; past 64 again, its steps 65..128 are as they were.
- **Another pattern** keeps its own: steps 65..128 follow the pattern that
  plays. Leaving per-track mode, or a master length that does not fit,
  makes the tracks play 64 steps; they go back to their lengths when it
  fits again.
- **Playhead** works with them: its order runs over the track's length,
  through the step service (`mods/seqstep-st`), then the half.
- **PAGE** steps through the pages the active track has, 1..8.
- **PAGE + TRIG 1..8** jumps to that page.
- **Page Loop over 8 pages (0.14):** while the pattern being edited has a
  track past 64, PAGE + TRIG 9..16 toggle pages 1..8 of the loop, and
  holding PAGE shows them on trigs 9..16 (trigs 1..8 show the edited
  track's pages, white; the one you edit, palette 3; the one playing
  blinks). A track past 64 plays the loop over its own 128 steps, in the
  stock's way: the step in its order, then the loop's table, then its half;
  a track of 64 or less plays the stock loop, pages 1..4 of the same mask.
  The loop is kept in the pattern's record (the working copy and the project
  file), so it survives a power-off; the stock forgets its mask at boot and
  keeps only its tables. PAGE + TRIG 9..12 on a pattern with no track past
  64 is the stock's.
- **Live recording (0.15):** trigs, notes and knob locks recorded live
  land in the half that plays. While the stock records live (playing, live
  recording on), each 128 track holds in the live pattern the half that
  plays, so every stock path writes into it; a trig's record message carries
  its real step (0..127) and the recorder loads that half first, so a trig
  quantized across steps 64/65 lands right too. When live recording stops,
  the tracks go back to the half of the pages you view. Each crossing
  copies the halves of the tracks past 64 in the UI task (about 10 KB a
  track, three times).
- **Page LEDs** show the page within the four: page 5 lights like page 1.
- **Playing (no grid recording):** the LEDs follow the playing page as in
  the stock, whatever its half: the trig LEDs run, the page LEDs show the
  page within the four, and the PAGE key's LED is lit white while steps
  65..128 play.
- **Grid recording (REC):** the PAGE key's LED is lit red while the UI
  shows pages 5..8 and blinks while the other half plays. The page LEDs and the
  trig LEDs show the playhead only in the half you see.

## How it works

Steps 1..64 of a track are half 0; steps 65..128 are half 1. A half is the
track's step arrays (track block `000..3BF` and `3D8..417`) and its lock area
(2447h bytes from pattern `+3BC5`). Each half lives in one of two whole
pattern images: the live pattern or the shadow S (`ST_HIGH_RAM_SEQ128`). The
live pattern holds the half the UI shows, so the stock editor edits it:
trigs, conditions, locks, copy and paste of a page.

On pages 5..8 every 128 track is swapped. A swap goes through a third image T
(right after S), so the sequencer, which runs in an interrupt, always finds a
whole half: half a is copied to T and the sequencer sent there, the live
pattern takes half b, S takes half a. `seq128_route[2t+h]` says where half h
of track t is; the sequencer gets that image and step & 63.

Every UI tick S takes the live pattern's track settings, the pattern header
and the bytes between the track blocks and the locks, which the sequencer
reads beside a half.

S belongs to the playing pattern. Each of the 128 patterns has a record of
8400h bytes in `ST_HIGH_RAM_SEQ128_SLOTS`: the length each track asks for,
which tracks have steps 65..128, and each such track: its block bytes, its
71 lane flags, a map of the lock columns kept and those columns (64 steps
each). A column with no lock on any step is not kept and reads FFFFh, so
the record is exact; the 13 tracks with 158 lanes fit (records of 8800h:
the first 124 at `ST_HIGH_RAM_SEQ128_SLOTS`, the last four in the store's
buffer area at `ST_HIGH_RAM_SEQ128_FILE` + 40000h). When another pattern
plays, S goes back to its record and the new one's comes in; a counter past
64 goes on from the same step of the first half. The records are cleared at
boot, then read from the eMMC.

## What it changes

`sites.s` lists the 36 code sites:

- **sequencer:** the step advance's compares, both trig preparations and the
  Page Loop remap inside each, the mid-pattern trig, the UI copy of the
  step, the step the trig LEDs show;
- **UI:** PAGE, PAGE+TRIG and its loop keys' bound, both page LED loops,
  the PAGE-held trig view (pages and loop), the loop mask's three reads, a
  track's Page Loop setter (the mask is kept) and "has a Page Loop", the
  scale menu's length getter and setter, its PAGE steps and its LENGTH text,
  the record message's step (now and next), the live recorder's step, the
  UI's step of a track and the live recording test;
- **stock image:** the track mirror, the lock lane update, the compress, the
  five pattern encode calls and both pattern decode calls.

They go in only over their stock bytes, with the code around them checked
by CRC. The UI's and the stock image's go in at the first UI tick and stay;
the sequencer's (the ones Playhead uses too) go in while the playing pattern
has a track past 64 and come out when it has none. The stock
image guards are on call sites, not on the codec entries state-st owns, so
state-st is not changed.

The stock image only ever holds steps 1..64:

- the track mirror of a swapped track is given S's block, which holds steps
  1..64;
- a lock lane update of a swapped track is skipped: its locks live only in
  RAM;
- a compress or a pattern encode runs with every track swapped back, then
  swapped again;
- so does a whole project's encode into its image (`400ae3b0`, from
  `400085c8`, `40018292`, `4001a794`, `4006ef60` and `4006efb2`): every save,
  of a slot or the working one, encodes the 128 patterns there through a
  pc-relative call of its own (0.21; before, a save with a track on pages
  5..8 wrote its steps 65..128 as steps 1..64, and the file no longer
  matched: that pattern opened with 64 steps);
- a pattern decode (a reload) swaps every track back first, so steps 65..128
  stay in S;
- the guards run in whatever task makes the stock call: a save's or a
  load's worker, not only the UI. While one is inside (every track at steps
  1..64), the UI changes no half: the PAGE keys, the tick and the scale menu
  wait (0.23; before, the PAGE view could swap a track back to steps
  65..128 in the middle of a save's encode, which then wrote steps 1..64
  with the LFO3/ARP lanes of steps 65..128, and the file no longer matched).
  Every change of the halves holds state-st's writer mutex, the lock
  state-st's own calls into the stock already hold, so both are taken in
  one order;
- a slot's save encodes the project into a container of the manager's
  (`400c1a40`), not the working one, which is encoded again only after the
  save (`4001a82e`) and until then may be older. The file's prints of steps
  1..64, and the stock block a record's lanes are checked against, are read
  from the container the save wrote (0.24; before, from the working one: a
  length or a lane the save wrote was not there, and at the next load the
  file did not match, so the pattern opened with 64 steps). A load
  (`4001d6fe`) checks the file against the container its own save of the
  decoded project to the working slot 128 wrote (`4001a6e6`, the last
  encode before event 41; the mirror's encodes into the working container
  do not count), not the working container, which is the stock mirror's of
  the project before (0.25).
- a load takes the patterns' prints from the container the slot was read
  into, before the project is decoded from it (`400c1e28`, a call of
  `400ae070`), and checks the file against them (0.27). 0.25 took the
  load's own encode of the decoded project to the working slot, in the same
  buffer: an encode is not always the bytes it came from, and the log showed
  it differ after loading the project a file was saved from;
- a diagnostic log (0.26): the project events and what the save, the load
  and the project manager did with each slot's file, the last 128 entries,
  read only at `/seq128-log` (a RAM Data object in high RAM, BUF+3E000h).
  `tools/seq128_log.py` reads and prints it from the unit (Data protocol,
  read only; the user runs it).

## Copy, paste and clear of whole patterns (0.16)

The stock's calls to its pattern copy (`4001e2a8`, from `4003180c` and
`400c5f5a`), paste (`4001fa0e`, from `400335dc` and `400c5f2a`), clear
(`4001f7c0`, from `4003368c`, `400c5e8c`, `4018292e` and `40182a16`; its
third argument clears the sequence, the fourth the kit, the fifth keeps an
undo) and undo check (`4001ad70`, op 2 paste or 1 clear, from `400335a6`,
`40033650` and `400c5e6c`) come to the module:

- **copy** keeps the copied pattern's record (steps 65..128, lengths past 64,
  8-page loop) in a clipboard of ours, the third shadow pattern's room. A
  copy of the playing pattern shows the stock steps 1..64 for the time of
  the copy and leaves it playing (with live recording holding a second half
  there, it leaves the pattern first);
- **paste** gives every target that record; **clear** of the sequence
  empties their records (a clear of the kit only leaves them);
- **undo**, when the stock undoes over the same selection, brings back the
  records each target had, kept before the paste or clear;
- a paste, clear or undo over the playing pattern leaves it first (every
  track back to steps 1..64, its record written); the UI tick enters it
  again with the new record;
- the lanes past 79 of steps 1..64 are state-st's, which copies them with
  the pattern: each target's record takes them again after.

## LFO3 and ARP lanes of steps 65..128 (0.17)

state-st keeps the LFO3/ARP lanes of a pattern in a store it finds by the
pattern's address. The module registers S with it (`lfo3_owned_register`)
as a pattern of its own, so S's store holds the lanes of the second halves:

- **playing:** the stock's lock capture (`4008bc6e`) and conversion
  (`4008b8a8`), which state-st hooks, read the store of the pattern a trig
  comes from, S for steps 65..128, with no other site;
- **editing:** a swap moves the track's lanes with its half through
  state-st 1.1's `lfo3_owned_lanes_get` and `lfo3_owned_lanes_put` (a
  track's 16 lanes, read and replaced in one publication);
  `seq128_lanes_moved[t]` says where they are;
- **the census:** while tracks are swapped the live store mixes the halves;
  `lfo3_lane_census` gives state-st the native count of the half an
  LFO3/ARP edit goes to, so each half keeps 158 lanes, native and LFO3/ARP
  together;
- **records:** the record's header byte after the loop (`spare`) counts the
  lanes of steps 65..128 it carries, after the tracks and before the lanes
  past the block: track, parameter (0..15) and 64 values each (130 bytes).
  Entering a pattern loads them into S's store; a record without them (0.16
  and before) has none. They go with the record everywhere it goes (the
  working copy, the project file, Transfer, a pattern's copy and paste);
- **the first time** a track goes past 64, its LFO3/ARP lanes of steps
  1..64 start those of 65..128, as its steps do.

## Limitations

- **Needs core 2.17** (host API 29) for the project file; on an older core
  only the working copy works, and it belongs to the unit, not the project.
- **The project manager** (core 2.17, host API 29, 0.22): a paste copies
  the last copied slot's file to the target (new blocks, the header's slot
  and sequence rewritten), or drops the target's when the source has none;
  a clear or a delete drops the slot's file, freeing its blocks. A slot the
  working table names as its base hands its records to the working copy
  first. On an older core nothing happens: a pasted project opens with
  64 steps and a cleared or deleted slot's file stays until the slot is
  saved again. The clipboard holds the copied project as it was; the file
  copied at the paste is the slot's then (a save over the source between
  the copy and the paste gives the newer file, which then does not match:
  that pattern opens with 64 steps).
- **A project moved where nothing tells** (0.29): Transfer's own move, copy
  and swap work on the unit's storage, past the project manager's workers,
  so no event comes. At a load, a slot with no file of its own whose every
  pattern is the loaded project's takes the newest file that is: another
  slot's is copied (that slot may still hold the project: a copy), an
  orphan's becomes the slot's. The slot's own file, when it is another
  project's (a swap, a project moved over it), is kept as an orphan first.
  Each file's signature in the catalog (its first pattern and that
  pattern's print) keeps the search in RAM: a header is read only for a
  file whose signature is the loaded project's. Up to 64 orphans; the
  oldest goes when they are all taken or when a save is short of room. A
  slot a project left keeps its file until it is saved, cleared or deleted
  on the unit: it never applies to another project (the prints).
  Catalog version 3 (0.29) adds the orphans and the signatures to version
  2; a version 2 catalog is read once and written as version 3.
- **The web's own project operations** (Elektron Transfer's or Synfact's
  delete, move, copy, swap, and an upload of a `.stprj` without the
  module's part) go through the stock's Data handlers, which the core does
  not follow: the slot's file stays as it was. A file whose patterns do not
  match the slot's opens with 64 steps; it frees its blocks when the slot
  is saved, pasted over, cleared or deleted on the unit. Elektron
  Transfer's `.stprj` carries steps 1..64 only; Synfact's web Transfer
  carries the file too (step 6).
- **First boot after 0.9:** 0.9's working copy is not read; pages 5..8 of
  the working project start again.
- **Pattern mode:** the master counter's start values at a pattern's start
  (`4008ab08`) and a resync (`4008b352`) still wrap at the stock's 64: a
  direct jump into a 128-step pattern past step 64 of another restarts the
  count at 0. The resume from a counter position (`4008cb90`, as a MIDI
  continue) places each track at the counter modulo 64, in pattern mode as
  in per-track mode.
- **LFO3/ARP lanes** of steps 65..128 count with the native ones towards
  158 for a native lane (the stock's "Lock mem full!") and for an LFO3/ARP
  lane (state-st's census). A store holds 79 LFO3/ARP lanes at most (state-st):
  a track's move between the halves that would pass it is refused, counted
  (`seq128_lanes_refused`) and tried again at the track's next swap; until
  then the track's pages 5..8 show its LFO3/ARP lanes of steps 1..64.
- **Undo of a pattern paste or clear** brings back the targets' steps
  65..128 while they fit in about 91 KB; a target past that opens with 64
  steps after the undo (its steps 1..64 come back). A second undo (the
  stock's redo, if it allows one) leaves steps 65..128 as they are.
- **Needs state-st 1.1** in the bank (`lfo3_lane_limit`, `lfo3_native_keep`):
  the full test bank has it (LFO3, ARP, Playhead).
- **Pattern reload** (a decode from the image) brings steps 1..64 back with
  the block's 79 lanes; the lanes past them go, as the stock's do.
- A lane past 158 in steps 1..64 shows "Lock mem full!" as the stock does
  past 79: it plays until the power-off but is not kept.
- The page LEDs show 4 pages on pages 5..8 even when the track has fewer.

## Test

```
python tests/test_st_seq128_emu.py --stock <Syntakt OS 1.42 .syx>
```

`$SGDK_BIN` must point to SGDK 2.11's m68k toolchain. The test runs the sites
over the stock MAIN in Unicorn, with the firmware's UI accessors (the view,
its track and page, the edited pattern, the LED setter) and the guarded
callees answered by Python. It checks:

- the UI's sites in at the first tick, none when one is not stock; the
  sequencer's only while a track is past 64;
- every sequencer site gives what the stock gives while no track is past 64;
- the scale menu's length past 64 only where it fits, and back; the first
  steps 65..128 a copy of 1..64, kept when the length goes back to 64;
- the advance, the trig preparations, the UI copy and the trig LED step;
- PAGE and PAGE+TRIG through their sites, and the swaps, exact both ways;
- the page LED loops and the PAGE key LED;
- the stock image guards: the mirror writes steps 1..64, a swapped lane
  update is skipped, a compress and an encode see steps 1..64, a decode
  leaves steps 65..128 in S;
- leaving per-track mode and back; another pattern with its own steps
  65..128, and back;
- the records: exact columns, a room that holds 158 lanes, checks;
- the store: the scan, foreign data, 0.9's zone, a save during the scan;
- the working copy: power-off (A/B, the budget, interrupted UI work),
  draining while running, boot (cuts, CRCs);
- Transfer (core 2.17's Data objects compiled in): export of a saved slot
  (info and parts, read only), import into another slot (parts first, the
  header last, read back), refused: a header naming another slot, a damaged
  part, a missing part, a body past its room, a header with another id;
  into the working table's slot (its records to the working copy, then a
  boot); the store held (routes refused, save/load/NEW deferred); the core's
  zones;
- the project files: catalog (its chains checked), chained free blocks
  (free space in pieces; the file before kept until the catalog names the
  new one), save, load, NEW PROJECT, changed patterns, a
  torn header, no room; a project moved, swapped or copied with no event
  (the newest file with its prints, orphans, the oldest orphan going for
  room) and catalog version 2 read once as version 3.
- 158 lanes: the stock compress keeps `lfo3_native_keep` lanes (79, 77),
  the record the 41 past them, exactly, and puts them back; past 158 it
  stops; a full block's lane update is kept while 158 or fewer, refused
  past them; marked patterns packed once edits pause; the working copy
  round trip; steps 65..128 past 158 refused.
- copy, paste, clear and undo of whole patterns (the stock functions
  answered by Python): the clipboard, every target, the undo room, the
  playing pattern;
- LFO3/ARP lanes of steps 65..128 (state-st's stores answered by a C fake
  that keeps its 79-lane limit): records with them checked, S's store at
  pattern entry, a swap's move both ways, the census of each half, the
  record from wherever the lanes are, 158 with native lanes, a refused
  move tried again, leaving with a half swapped.
- pattern mode past 64: from the stock's 64 only, every track and its
  first copy, the tracks' wrap, the master counter and the change's cycle
  (and another pattern's left stock), PAGE, the loop keys, per-track mode
  and back (lengths kept, different ones play 64), another pattern length,
  down to 64.
