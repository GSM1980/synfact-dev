# 128-step playback prototype (seq128-proto-st)

Test only: never in a release bank. OS 1.42, core 2.16.

Step 2 of the work order in
[docs/SEQ-128-STEPS-FEASIBILITY.md](../../../docs/SEQ-128-STEPS-FEASIBILITY.md).
Tracks of the playing pattern play 128 steps. Steps 65..128 come from a
shadow copy of the pattern. Nothing can be edited on them and nothing is
saved. It exists to hear the second half play and to measure what it costs
MAIN.

## Use

**SETTINGS > SEQ 128** opens a list that fills the screen:

- **UP / DOWN** or **ENC A** move the cursor.
- **ENC B** changes a value.
- **YES** acts on the row.
- **NO** closes the list.

| row | what it does |
|---|---|
| `TRACKS` | which tracks play 128 steps: `1`..`12` or `ALL`. Only tracks whose own length is 64 and that have no Page Loop are taken. Changed only while off. |
| `FILL` | what steps 65..128 hold. `COPY` is a copy of steps 1..64, with their locks, taken when 128 is turned on. `EMPTY` holds no trigs. Changed only while off. |
| `128` | YES turns it on or off. On, it shows `ON n TRK`. See below for the refusals. |
| `STEP` | the step the first chosen track plays, 1..128. |
| `B STEPS` | steps 65..128 handed to the trig preparation since the last YES, which sets it to 0. The stock prepares every step of every track, with a trig or not: one count per step of the second half, also with `EMPTY`. |
| last row | the playing pattern's scale mode (`PER TRACK` or `PATTERN`) and master length (`M INF` or `M n`). |

Turning 128 on refuses with one of these:

| message | cause |
|---|---|
| `NO PATTERN` | no playing pattern was found |
| `NOT PER TRACK` | the pattern is not in per-track scale mode |
| `MASTER LEN` | the master length is not INF and not a multiple of 128 |
| `NO 64-STEP TRK` | none of the chosen tracks has length 64 and no Page Loop |
| `SITES NOT STOCK` | a code site is not stock, for example while Playhead has a track out of FORWARD |

Turn it off before you change pattern or project.

## What it changes

`sites.s` lists the six code sites and what each one replaces:

- the step advance's two compares;
- both trig preparations;
- the mid-pattern trig;
- the UI copy of the step;
- the step the LEDs show.

They go in when 128 is turned on, and only over their stock bytes, with the
code around them checked by CRC. They come out when it is turned off.

While on, a chosen track of that one pattern works like this:

- It counts 0..127 instead of 0..63.
- A step from 64 on goes to the trig preparation as step − 64, together with
  the shadow pattern.
- The UI, the trig LEDs and live recording are given step − 64 too. They show
  the playhead on pages 1–4 while the second half plays.
- The A:B condition counter advances once every 128 steps.

Every other track and pattern runs the stock code, through the stub. The
Unicorn test compares each site with the stock for those cases.

Turning it off moves a track that is past step 64 to the same step of the
first half.

The shadow is one whole pattern, 2138Ch bytes, at `ST_HIGH_RAM_SEQ128`
(`45dd0000`, in `syntakt/high-ram.h`).

Things not to do with it on:

- **Live recording** while the second half plays writes into the first half.
- Changing the chosen track's length or scale is not followed.

## Test

```
python tools/probes/seq128-proto-st/test_proto_emu.py --stock <Syntakt OS 1.42 .syx>
```

`$SGDK_BIN` must point to SGDK 2.11's m68k toolchain. The test runs the sites
over the stock MAIN in Unicorn. It checks:

- the refusals;
- the shadow copy and FILL EMPTY;
- stock behaviour for everything that is not chosen;
- the second half;
- turning it off.
