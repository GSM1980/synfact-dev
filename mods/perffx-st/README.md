# Performance FX 0.8.1

Performance FX combines trig-key pitch and mute effects with Beat Repeat in
one `perffx-st` module. It requires Synfact core 2.15.0 or later.

Double-tap TRK to open Performance FX and press PAGE to switch between its
two pages. Page 1 holds pitch jumps, pitch ramps and mutes. Page 2 is a port
of Robbie's MASHUP for the Digitakt, played from Beat Repeat's history ring:
see [MASHUP](mashup/README.md). NO closes the pages.

Beat Repeat's own pads (pages 2 and 3 before 0.8.0) are no longer on the
pages; its engine stays, as the history ring and the MAIN routing MASHUP
plays through ([Beat Repeat](beat-repeat/README.md)).

## Trig layout

**Open and close.** Double-tap TRK (two taps within 400 ms). The first tap
keeps its native action; the second is taken. While it is open a bar over the
header reads PERF FX and the page (1 or 2), then the name of the effect on,
an L and the count if any are latched, and under them the ready bar. NO
closes it and turns every effect off. PLAY and STOP stay native.

**Recording and the ready bar.** The audio MASHUP plays from (the history
ring) is recorded only while Performance FX is open: opening it starts the
ring over, and closing it stops recording, so a closed Performance FX costs
almost nothing. The bar under PERF FX fills as the ring records, up to one
bar at the current tempo, the furthest back MASHUP reaches (SCRAMBLE takes
its slices from the last bar; the longest repeat is half a bar). Full means
every MASHUP key has all it can use: at 120 BPM it fills in 2 s.

**Hold or latch.** An effect is on while its trig key is down. Press FUNC
while effects are held to latch them. Press a latched effect's key once and
it turns off. NO turns every effect off. Held and latched effects add up,
and the bar names the one you are holding over a latched one. FUNC with no
effect held stays native. (FUNC held makes the OS put its quick-mute screen
on top, so FUNC + a trig key is the OS's, not ours.)

**Pages.** A key held across a page switch keeps the effect it started.

| Trig | Page 1 | Page 2 (MASHUP) |
|---|---|---|
| 1 | OCT UP (+12 semitones) | SCRAMBLE |
| 2 | OCT DOWN (-12) | SCRAMBLE 8 |
| 3 | FIFTH UP (+7) | SCRAMBLE REV |
| 4 | FIFTH DOWN (-7) | SCRAMBLE MIX |
| 5 | 2 OCT UP (+24) | PITCH DOWN |
| 6 | 2 OCT DOWN (-24) | PITCH UP |
| 7 | SEMI UP (+1) | ROLL |
| 8 | SEMI DOWN (-1) | BACKSPIN |
| 9 | HALF SPEED (-12 in 0.3 s) | REV |
| 10 | DIVE (-36 in about 4 s) | 1/2 bar |
| 11 | RISE (+24 in about 4 s) | 1/4 |
| 12 | LONG STOP (about 12 s) | 1/8 |
| 13 | SLOW RISE (+24 in about 10 s) | 1/8 triplet |
| 14 | MUTE ALL | 1/16 |
| 15 | MUTE ODD (tracks 1, 3, 5 ...) | 1/32 |
| 16 | MUTE EVEN (tracks 2, 4, 6 ...) | HALF |

Page 2's keys combine as on MASHUP (a length repeats, REV, HALF and the
effects change how): see [MASHUP](mashup/README.md). While one is on, on
either page, the screen shows MASHUP's knob page and encoders A to F are its
knobs; the page goes when the last MASHUP key goes off, and the knobs go
back to neutral for the next effect.

**Knob sets on the arrows.** On page 2 the four arrows (UP, DOWN, LEFT,
RIGHT) light white and each keeps a set of the six knobs. Hold an arrow
alone to see its set on the knob page and turn A to F to change it. Hold an
arrow with a MASHUP effect (pressed before or during it, with or without its
modifiers) and the effect plays with that arrow's set until it ends, the
arrow lit red; another arrow during the effect switches to its set, blended
(red moves to it), and the red arrow pressed again lets the set go (white,
knobs back to neutral). Knobs turned while a
set plays are kept in that set, and the sets are not reset when the effect
ends (only the free knobs are). Each pattern has its own four sets, saved
with its Kit in the project (see [MASHUP](mashup/README.md#knob-sets-on-the-arrows)).
On page 1 the arrows stay the OS's.

**Which tracks.** All 12 by default. Hold TRK and tap a trig key 1 to 12 to
include or exclude that track for the pitch effects and the mutes. While TRK
is held the ready bar gives way to a row of 12 marks: a block for each track
the effects touch, a dot for each one left out. Closing the
mode (NO) puts all 12 back in. While the mode is open TRK is ours; FUNC + PAGE
and FUNC + trig keys stay the OS's.

**Hide the bar.** Hold TRK and tap trig 16 to hide the PERF FX bar (trig 16
lights cyan while TRK is held); tap again to show it. The effects keep
working. It is there so SYSTEM INFO's CPU readout, which shares the bar's
place in the header, can be read while effects play. Closing the mode shows
the bar again next time.

**How.** The module uses the `pitch` service introduced in host API 25.
The callback adds a Q16 offset to the
selected physical tracks once per audio block (1500 blocks a second). Ramps
advance once per block. The effect saturates at the nominal MIDI limits and
preserves pitch excursions already beyond them. The mutes skip note-ons of
the gated tracks at `ST_NATIVE_NOTE_ACCEPT`, as LIVE MUTE does, for the
sequencer's notes and live ones. Notes already sounding ring out, and
note-offs pass. Pitch and mute interest are enabled independently while an
effect of that kind is on.

**LEDs.** While it is open the 16 trig keys are lit by what they do:

| colour | meaning |
|---|---|
| blue | a pitch jump (octave, fifth, semitone) |
| orange | a pitch ramp (half speed, dive, rise, stop) |
| red | a mute |
| magenta | a MASHUP effect (page 2) |
| orange, blue on page 2 | a MASHUP length; REV and HALF |
| white | a held effect |
| yellow | the effect is latched |
| white arrows (page 2) | each arrow holds a knob set |

With TRK held, keys 1 to 12 show the tracks instead: green is affected, dim
red is left out. NO resets them. Trig 16 is cyan while the bar is hidden.

The LEDs come from an invisible view the module pushes on the UI stack when it
opens, made as arp-st makes its own: a View followed by a LedHandler, not
opaque, drawing nothing, so the MainScreen stays visible and keys it does not
take pass through. It opens only over the MainScreen (not over a menu or a
dialog). If another view is on top (a menu, the TRK track selection) the module
stands aside: its keys and LEDs are the other view's, and held effects end as
their keys are released. NO, or the OS letting go of the view, ends it and
turns every effect off.

MASHUP's keys act on the stereo MAIN mix. The pitch ramps are linear in
semitones. With the pages closed, nothing is recorded and no key is taken:
the TRK + trig 16 Spinback page of earlier versions is gone.

`tests/test_st_perffx_module.py` runs the compiled module in Unicorn, with the
OS's view routines stubbed. `tests/test_st_perffx_mashup.py` runs page 2's
engine on the host (mashup/README.md).

## CPU load

**Estimated in the emulator** (0.5.2 code; instructions counted per call,
converted with the project's model of 0.85 cycles an instruction plus 40 per
cold 16-byte line, at 250 MHz, 166,667 cycles a block; see
[STOCK-MAIN-CPU-PROFILE](../../docs/STOCK-MAIN-CPU-PROFILE.md)). "Cold" counts
every code and data line the call touches as a miss.

| active | called | instructions | warm | cold |
|---|---|---:|---:|---:|
| nothing (mode open or closed) | never | 0 | 0 % | 0 % |
| one jump (OCT UP), 12 tracks | each audio block | 412 | 0.21 % | 0.81 % |
| one ramp (TAPE STOP) | each audio block | 448 | 0.23 % | 0.92 % |
| one mute (MUTE ALL) | each note-on | 370 | 0.19 % | 0.67 % |
| 12 effects at once (original bank 1) | each block + each note | 678 + 484 | 0.35 % | 1.40 % |

The core only calls the module while an effect is on (checked: interest
goes to zero on release). Not counted: the core's own dispatch. Being first
among the native subscribers, Perf FX makes every native dispatch to a later
subscriber skip it: 6 instructions (about 5 cycles) each, for example per
LFO3 dispatch (124 -> 130 instructions in the emulator, core 2.15.0), and an
interest change walks one more subscriber. That is the order that lets it
take A–D and NO first; it is accepted (docs/TESTS.md).

**On the unit.** Build the bank with SYSTEM INFO (`system-info-smz-st`), turn
SETTINGS > SYSTEM INFO on, open Perf FX, hide the bar (TRK + trig 16), and
compare `CPU M` with no effect held and with effects held or latched (FUNC
latches them, so the hands are free). Its value updates about once a second.

Measured by the owner on the unit (0.5.3, 27 Nov 2026), SYSTEM INFO's
readout, 1 % steps:

| state | CPU M | CPU A |
|---|---:|---:|
| sequencer stopped, no effect | 74 % | 59 % |
| sequencer playing, no effect | 81 % | 82 % |
| playing, OCT UP | 82 % | 82 % |
| playing, TAPE STOP | 82 % | 81 % |
| playing, OCT UP + TAPE STOP | 82 % | 81 % |
| playing, every effect but the mutes | 82 % | 80 % |

Perf FX adds about one point of MAIN, within the estimate; stacking more
effects shows no further change at this resolution. AUDIO does not change
(Perf FX does not run there); its 1–2 point dips are noise or the voices'
work moving with the pitch. The pattern played is the owner's; a heavier one
leaves less headroom.

## Hand-off to an audio engine

`perffx.h` declares `pf_state`, which the key side keeps current: whether the
mode is open, which of page 1's effects are on (`active`, split into `held`
and `latched`), the track include mask, the effect the bar names (`shown`)
and page 2's keys (`mashup`: bits 0–15 on, 16–31 latched; version 4). It is
written by the UI task only and read by anything, including a MAIN IRQ
engine: `pf_state_read()` gives a consistent copy or 0 (a write was under
way; keep the last copy). An effect's id is its key on page 1 (0–15). The
sequencer is never touched, so it keeps running underneath.
