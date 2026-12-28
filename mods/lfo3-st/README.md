# Third LFO

Desktop OS 1.42 version **2.1.0** (core 2.2 or later). A third LFO on every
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
start for a smooth duck. The shapes are built into the bank, not saved on the
unit: changing them means a new bank. On a duck, 0 is rest and -127 the full
duck, as on DK.

The defaults: US1 two ducks a cycle, US2 an eighth-note gate, US3 a sine,
US4 a stepped pattern.

**Going back to an older bank.** An older LFO3 does not know WAVE 7 to 14.
It plays them as RND, and how its page shows them was not checked. Set those
LFO3 waves back to a stock wave before installing an older bank.

Tests: `tests/test_st_lfo3_shapes.py` (host) and
`tests/test_st_lfo3_shapes_emu.py --stock <OS 1.42 .syx>` (the unit's build in
Unicorn); see [TESTS.md](../../docs/TESTS.md).
