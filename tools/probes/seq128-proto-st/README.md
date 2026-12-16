# 128-step editing prototype (seq128-proto-st)

Test only: never in a release bank. OS 1.42, core 2.16.

Steps 3 and 4a of the work order in
[docs/SEQ-128-STEPS-FEASIBILITY.md](../../../docs/SEQ-128-STEPS-FEASIBILITY.md).
There is no setting: with the module in the bank, a track of the playing
pattern can be 65..128 steps long, and its steps 65..128 are edited on pages
5..8 with the stock editor. Every pattern keeps its own steps 65..128 in RAM
across pattern changes, and in a working copy on the eMMC that the
power-off writes after the stock's own state (step 4b), so a power-off
without saving keeps them as the stock keeps steps 1..64, and in a file
per project slot, saved and loaded with the project (step 4c, core 2.17).
The stock keeps and saves steps 1..64 as always.

## The working copy (step 4b)

In the eMMC gap from `03500000`: two table records (32 KiB each), then two
copies of each of the 425 slots (32 KiB each), up to `04fa0000`.

- **Power-off.** The stock's power-off handler writes its state image, then
  the hook at `400bd3fa` runs with interrupts masked. The playing pattern's
  steps 65..128 go to their slots, from wherever they are now (not while a
  swap or a pattern change is on its way). Each slot whose CRC differs from
  its copy on the eMMC is written to its other copy, 31 at most (1 MiB with
  the table; the rest go at the next power-off and keep their last copy).
  Then the table (lengths, slots, each slot's copy and CRC, a sequence
  number) goes to the record the last one is not in. The writer is the
  stock's own (`400bce58`). A cut on the way leaves the last table and the
  copies it names whole.
- **Boot.** At the first tick the newer valid table is read (magic, size,
  CRC, sane entries), then each slot it names; a slot whose copy does not
  have its CRC is dropped (that track plays steps 1..64).
- **The first time.** Nothing is written in the zone until it holds a table
  of ours, or one pass of the UI task has read all of it (32 KiB a tick)
  and found it blank. Anything else in it: the working copy stays off.

## Use

- **Scale menu, per track:** the active track's length goes on past 64, up
  to 128, when the pattern is in per-track scale mode and its master length
  is INF or a multiple of 128 (otherwise it stops at 64, as the stock). FUNC
  rounds to 16 as in the stock; PAGE steps 16, 32 .. 128 and round. LENGTH
  reads `n/128`, in the small font so that it fits.
- **The first time** a track goes past 64, its steps 65..128 start as a copy
  of steps 1..64, with their locks. Back to 64 or less, the track plays as a
  stock track; past 64 again, its steps 65..128 are as they were.
- **Another pattern** keeps its own: steps 65..128 follow the pattern that
  plays. Leaving per-track mode, or a master length that does not fit,
  makes the tracks play 64 steps; they go back to their lengths when it
  fits again.
- **Playhead** uses the same sequencer sites: while it has a track out of
  FORWARD, a length past 64 stops at 64.
- **PAGE** steps through the pages the active track has, 1..8.
- **PAGE + TRIG 1..8** jumps to that page. PAGE + TRIG 9..12 is still the
  stock Page Loop of pages 1..4.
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

S belongs to the playing pattern. A table in the third shadow's room
(right after T) gives each of the 128 patterns the length each track asks
for and the slot that keeps its steps 65..128: 425 slots of 2848h bytes in
`ST_HIGH_RAM_SEQ128_SLOTS` (about 35 patterns with every track past 64).
When another pattern plays, S goes back to its slots and the new one's come
in; a counter past 64 goes on from the same step of the first half. The
table is cleared at boot.

## What it changes

`sites.s` lists the 24 code sites:

- **sequencer:** the step advance's compares, both trig preparations, the
  mid-pattern trig, the UI copy of the step, the step the trig LEDs show;
- **UI:** PAGE, PAGE+TRIG, both page LED loops, the scale menu's length
  getter and setter, its PAGE steps and its LENGTH text;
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
- a compress or a pattern encode (a save) runs with every track swapped back,
  then swapped again;
- a pattern decode (a reload) swaps every track back first, so steps 65..128
  stay in S.

## Limitations

- **Needs core 2.17** (host API 28) for the project file; on an older core
  only the working copy works, and it belongs to the unit, not the project.
- **Project copy/paste** in the project manager does not take the file: a
  pasted project opens with 64 steps (its patterns' steps 1..64 are not the
  ones the file at that slot was saved with, or there is none). Transfer's
  `.stprj` carries steps 1..64 only.
- **Space.** A copy holds 640 KiB: the tracks are packed (PackBits), a
  normal track takes 1-3 KB; a save that does not fit keeps the tracks that
  do and opens the others with 64 steps. Project slot 119's area holds a
  leftover of the October study firmwares (`0e400000`): it is not written
  until that is erased.
- **Pattern mode** (one length for the pattern) stops at 64; per-track mode
  only.
- **LFO3 and ARP locks** (state-st's own lanes) are not split: on pages 5..8
  they read and write the same steps as on pages 1..4.
- **Live recording** is not handled: the UI gets step & 63 so nothing writes
  out of the 64-step arrays, but a recorded trig can land in the half shown.
- **Copy, clear and Page Loop of a whole pattern** act on the half in the
  live pattern only; a copied pattern does not take the other's steps
  65..128.
- The lane limit (79) counts the half shown, not both.
- The page LEDs show 4 pages on pages 5..8 even when the track has fewer.

## The project file (step 4c)

Core 2.17 (host API 28) notifies providers after a project save
`{slot, result}` (40) and after a project load `{slot, 1}` (41); NEW PROJECT
is 27. From `05000000` each of the 128 project slots has two copies of
640 KiB (`05000000 + 140000h × slot + A0000h × copy`, up to `0f000000`).

- **Save.** The playing pattern's halves go to their slots; the payload is
  the pattern table, a CRC of each pattern's encoded steps 1..64 in the
  working project (`40653514 + 200h + 5C00h × k`), and each track's steps
  65..128, packed. It goes to the copy the newer valid one is not in, payload
  first, header (sequence, slot, size, CRC) last. A copy is written only if
  it holds our header or reads blank.
- **Load.** The steps 65..128 of the project before go (no swap: the live
  patterns are the new project's). The newer valid copy is read; a pattern
  whose steps 1..64 do not have the CRC it was saved with opens with 64
  steps; the others get their slots and lengths back.
- **NEW PROJECT.** Everything goes, as on a load without a file.

## Test

```
python tools/probes/seq128-proto-st/test_proto_emu.py --stock <Syntakt OS 1.42 .syx>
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
  65..128, and back.
