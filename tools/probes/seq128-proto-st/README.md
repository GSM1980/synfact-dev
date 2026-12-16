# 128-step editing prototype (seq128-proto-st)

Test only: never in a release bank. OS 1.42, core 2.16.

Step 3 of the work order in
[docs/SEQ-128-STEPS-FEASIBILITY.md](../../../docs/SEQ-128-STEPS-FEASIBILITY.md).
A track of the playing pattern can be 65..128 steps long. Steps 65..128 are
edited on pages 5..8 with the stock editor. Nothing is saved: steps 65..128
stay in RAM until 128 is turned off or the unit is switched off. The stock
keeps and saves steps 1..64 as always.

## Use

**SETTINGS > SEQ 128** opens a list that fills the screen:

- **UP / DOWN** or **ENC A** move the cursor.
- **ENC B** changes a value.
- **YES** acts on the row.
- **NO** closes the list.

| row | what it does |
|---|---|
| `128` | YES turns it on or off. On, it shows `ON n TRK`: the tracks past 64 steps. See below for the refusals. |
| `FILL` | what steps 65..128 hold when 128 is turned on. `COPY` is a copy of steps 1..64, with their locks. `EMPTY` holds no trigs. Changed only while off. |
| `STEP` | the active track, its length when past 64 (`L n`) and the step it plays, 1..128. |
| `BANK` | the pages the UI shows, `1-4` or `5-8`, and how many half swaps were made. |
| last row | the playing pattern's scale mode (`PER TRACK` or `PATTERN`) and master length (`M INF` or `M n`). |

With 128 on:

- **Scale menu, per track:** the active track's length goes on past 64, up
  to 128. FUNC rounds to 16 as in the stock; PAGE steps 16, 32 .. 128 and
  round. LENGTH reads `n/128`, in the small font so that it fits. A length of
  64 or less makes it a stock track again; its steps 65..128 are kept in RAM
  while 128 is on.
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

Turning 128 on refuses with one of these:

| message | cause |
|---|---|
| `NO PATTERN` | no playing pattern was found |
| `NOT PER TRACK` | the pattern is not in per-track scale mode |
| `MASTER LEN` | the master length is not INF and not a multiple of 128 |
| `SITES NOT STOCK` | a code site is not stock, for example while Playhead has a track out of FORWARD |

Changing pattern, or leaving per-track mode, turns 128 off: the row then says
`PATTERN LEFT`.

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

## What it changes

`sites.s` lists the 24 code sites:

- **sequencer:** the step advance's compares, both trig preparations, the
  mid-pattern trig, the UI copy of the step, the step the trig LEDs show;
- **UI:** PAGE, PAGE+TRIG, both page LED loops, the scale menu's length
  getter and setter, its PAGE steps and its LENGTH text;
- **stock image:** the track mirror, the lock lane update, the compress, the
  five pattern encode calls and both pattern decode calls.

They go in when 128 is turned on, only over their stock bytes, with the code
around them checked by CRC. They come out when it is turned off. The stock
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

- **Nothing is saved.** Steps 65..128 are lost when 128 is turned off or the
  unit is switched off (step 4 of the work order).
- **LFO3 and ARP locks** (state-st's own lanes) are not split: on pages 5..8
  they read and write the same steps as on pages 1..4.
- **Live recording** is not handled: the UI gets step & 63 so nothing writes
  out of the 64-step arrays, but a recorded trig can land in the half shown.
- **Copy, clear and Page Loop of a whole pattern** act on the half in the
  live pattern only.
- The lane limit (79) counts the half shown, not both.
- The page LEDs show 4 pages on pages 5..8 even when the track has fewer.

## Test

```
python tools/probes/seq128-proto-st/test_proto_emu.py --stock <Syntakt OS 1.42 .syx>
```

`$SGDK_BIN` must point to SGDK 2.11's m68k toolchain. The test runs the sites
over the stock MAIN in Unicorn, with the firmware's UI accessors (the view,
its track and page, the edited pattern, the LED setter) and the guarded
callees answered by Python. It checks:

- the refusals, and the stock words untouched when one refuses;
- every site gives what the stock gives while no track is past 64, and after
  turning it off;
- the scale menu's length past 64 and back;
- the advance, the trig preparations, the UI copy and the trig LED step;
- PAGE and PAGE+TRIG through their sites, and the swaps, exact both ways;
- the page LED loops and the PAGE key LED;
- the stock image guards: the mirror writes steps 1..64, a swapped lane
  update is skipped, a compress and an encode see steps 1..64, a decode
  leaves steps 65..128 in S;
- leaving the pattern turns it off.
