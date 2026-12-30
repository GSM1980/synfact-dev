# Third LFO

Desktop OS 1.42 version **2.2.0** (core 2.2 or later). A third LFO on every
track and the FX track, on its own LFO page after LFO1 and LFO2. The design
notes are in [DESIGN.md](DESIGN.md).

## Waves after RND (2.1.0)

WAVE goes on past RND to eight more waves. LFO1 and LFO2 are unchanged.

| WAVE | What it is |
|---|---|
| TRI, SIN, SQR, SAW, EXP, RMP, RND | the stock waves, as before |
| DK1 | sidechain duck, tight: back to rest in a quarter of the cycle, easing in |
| DK2 | sidechain duck, classic: a short hold at the bottom, back to rest by half the cycle |
| DK3 | sidechain duck, long pump: slow at first, back to rest at 85% of the cycle |
| DK4 | sidechain duck, linear: rises for the whole cycle |
| US1 to US4 | your own shapes, 32 points a cycle (below) |

**Ducking with DK1 to DK4.** Their rest is 0: the destination keeps its own
value, so set AMP volume where you want it and give LFO3 a positive DEP
towards it; DEP sets how deep the duck goes. Each cycle starts fully ducked
and rises back to rest. Set the speed so a cycle is a beat (or the kick's
interval), and MODE TRG with trigs on the kick's steps if the duck must
follow them.

**No click at the restart.** A DK cycle never ends at rest: its last part
always fades back down to the full duck, so the next cycle starts where the
last one ended. The SPH knob reads **SLEW** on DK waves, as it does on RND,
and sets that fade: SLEW 0 is 4 ms, SLEW 127 is 20 ms. The fade is counted in
the LFO's own blocks (1500 a second), so it lasts the same time at any tempo;
on a very fast LFO it takes at most half the cycle. DK waves always start
at phase 0 on a trig.

LFO3 moves its destination once per block (0.67 ms), so a 4 ms fade is six
steps. Whether that is smooth enough for a given sound is to be heard on the
unit.

**Your own shapes, US1 to US4.** Open
[tools/lfo-shapes.html](tools/lfo-shapes.html) in a browser: draw each shape,
listen to it pumping a chord, then copy the file it shows. Save it as
`mods/lfo3-st/user-shapes.json`, run

```bash
"$PY" mods/lfo3-st/tools/user_shapes.py
```

and rebuild the bank. LFO3 plays the line between the 32 points and from the
last point back to the first, so a shape never jumps; draw the end near the
start for a smooth duck. On a duck, 0 is rest and -127 the full duck, as on
DK. These are the shapes a bank starts with; the editor below changes them
on the unit.

The defaults: US1 two ducks a cycle, US2 an eighth-note gate, US3 a sine,
US4 a stepped pattern.

## The shape editor on the unit (2.2.0)

On LFO3's page, set WAVE to US1, US2, US3 or US4 and press **YES**. The
editor opens over the page and shows the shape's 32 points, with the point
you edit marked. LFO3 plays every change at once, so edit while it runs.

| Control | What it does |
|---|---|
| A (POS) | chooses the point, 1 to 32 |
| B (VAL) | sets that point's level, -31 to 31 (63 levels; 0 is the middle) |
| C (DRAW) | moves the point and gives every point it passes B's level: turn B, then sweep C |
| D (SHFT) | turns the whole cycle, a point a step |
| E (PRST) | replaces the shape with a preset: BANK (the bank's own), FLAT, SINE, TRI, SAW DN, SAW UP, SQUARE, DUCK, GATE 8 |
| F, G, H | nothing while the editor is open |
| YES | keeps the shape (below) and closes |
| NO | puts the shape back as it was when you opened the editor |

Leaving any other way (another key, another page, FUNC) also puts it back.
FUNC + YES and FUNC + NO stay the Syntakt's own save and reload.

**Where the shapes are kept.** YES writes all four shapes to the unit's
settings (the same store Live Mute and the Recorder use, keys 6 to 8), and
the screen says `US1 KEPT`. They are the unit's, not a project's: every
project plays the same US1 to US4, they survive power-off, and saving or
loading a project does not touch them. If the write fails the screen says
`NOT SAVED`; the shape still plays until power-off. At start LFO3 takes the
kept shapes; with none kept (or a damaged record) it plays the bank's. A
new bank keeps the shapes you kept on the unit; choose BANK on E and press
YES to go back to a bank's shape.

**Going back to an older bank.** An older LFO3 does not know WAVE 7 to 14.
It plays them as RND, and how its page shows them was not checked. Set those
LFO3 waves back to a stock wave before installing an older bank.

An older LFO3 does not read the kept shapes; they stay in the settings.

Tests: `tests/test_st_lfo3_shapes.py` (host),
`tests/test_st_lfo3_shapes_emu.py --stock <OS 1.42 .syx>` and
`tests/test_st_lfo3_editor_emu.py --stock <OS 1.42 .syx>` (the unit's build
in Unicorn); see [TESTS.md](../../docs/TESTS.md).
