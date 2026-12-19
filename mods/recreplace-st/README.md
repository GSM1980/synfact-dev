# Rec replace (recreplace-st)

**0.3.0**, for OS 1.42. Tried on a unit with core 2.17.1 and a bank of nine
machines and 24 modules, tracks past 64 steps included; with ARP and POLY on
0.1.0. What ran where is under [Tests](#tests).

The stock LIVE RECORDING adds the notes of each pass to the ones already on
the track. With **SETTINGS > REC REPLACE: ON**, the first note a track records
in each pass of its loop first clears that track, so each pass replaces the
last take. Keep playing until it is right, then stop playing: the last take
keeps looping. It is meant for live sets, where a take that went wrong would
otherwise need a clear before the next try.

| pass | you play | stock overdub | REC REPLACE |
|---|---|---|---|
| 1 | steps 1, 5, 9 | 1, 5, 9 | 1, 5, 9 |
| 2 | steps 3, 7 | 1, 3, 5, 7, 9 | 3, 7 |
| 3 | nothing | 1, 3, 5, 7, 9 | 3, 7 |

To use it: SETTINGS > REC REPLACE: ON, start LIVE RECORDING, play. To keep a
take and add to it, set the row OFF.

- **Per track.** Only the track you play is cleared, the FX track included.
- **A pass with no notes clears nothing.**
- **What is cleared**: the track's note trigs, lock trigs and their parameter
  locks, as the OS's live erase (NO + TRIG) leaves them. The sound, the track's
  length and its settings stay.
- **Page Loop**: only the looped pages are cleared.
- **Tracks past 64 steps** (seq128-st): both halves, steps 1..64 and 65..128,
  are cleared, whichever half the new take starts in.
- **M.LEN**: a track the pattern's master length sends back to its start in the
  middle of its loop starts a new take there.
- **A new recording, or a new playing pattern, starts a new take**: its first
  note clears the track too.
- YES toggles the row, LEFT/RIGHT set OFF/ON. It defaults to OFF, the stock
  overdub. With core 2.9 or later the choice is kept across power-off, key
  `ST_PREF_REC_REPLACE` (6).

## Limits

- There is no undo of its own. The old take goes at the first note of the new
  one, not step by step: stopping halfway through a pass leaves half a take,
  and one accidental hit replaces the loop.
- Knob locks recorded in a pass before its first note go with the old take.
- With Playhead's play orders, or a Page Loop that does not divide the track's
  length, the take's boundary follows the sequencer's own pass counter and may
  differ from the loop you hear.
- `REC REPLACE: N/A`: the OS code at the hook is not the stock's, so the module
  left it alone.

Needs host API 10 (core 0.12.22 or later); before core 2.9 the choice lasts
until power-off. Bank order: after Live mute; see
[SYNTAKT-BUILD](../../docs/SYNTAKT-BUILD.md).

## How it is built

The live recorder `4001ecb6(app, track, note, velocity, flag, step, ...)` has
one caller, the UI loop at `400088c6`. The first time the mode is on, the
module checks the bytes around that call and points it at `rr_recorder`
(`hook.s`), which runs `rr_before` and then jumps to the stock recorder. The
clear is done before the note is written, so that note is never lost.

A pass is the sequencer's counter `444db318[track]`. It goes up as the loop's
last step starts (`43bd853c[track]`, the next position, is 0), so on that step
the pass is the count less one, unless the note was quantized forward to step
0. Where M.LEN cuts a loop short the OS counts nothing (`4008d8f2`), so every UI
tick `rr_look` watches the next position: one that falls while the count stays
is a restart, and counts as a pass. Steps are cleared with `40029db4(track, step, 1, 0)`.

A track past 64 steps has one of its halves in the live pattern. `rr_clear_long`
loads each half with seq128-st's `seq128_rec_step`, the note's last, and clears it
with the same call, holding the lock the halves change under. Those symbols are
weak: without seq128-st nothing of it runs. The take's position is then looked up
in the track's own loop table (`seq128_loop_tab`).

Core first: a "note about to be recorded" event in the core would replace this
hook if another module needs the same call.

## Tests

`python tests/test_st_recreplace_emu.py --stock-main <MAIN 1.42>`, and
`python tests/test_st_recreplace_seq128_emu.py --stock-main <MAIN 1.42>`, see
[TESTS](../../docs/TESTS.md). They do not run the whole OS, POLY, the screen or
sound.

On a unit: 0.1.0 with the bank's machines, ARP and POLY; 0.3.0 with tracks past
64 steps.

## Versions

- **0.3.0**: M.LEN. 0.2.0 kept the old notes of a track longer than M.LEN.
- **0.2.0**: tracks past 64 steps (seq128-st); 0.1.0 left them to the overdub.
- **0.1.0**: first version.
