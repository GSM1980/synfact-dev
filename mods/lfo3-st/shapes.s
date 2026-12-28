| SPDX-License-Identifier: GPL-2.0-or-later
| LFO3 2.1: entries 7..14 of lfo3_wave_table (shapes.c). The renderer calls
| them as a native wave: phase at 4(SP), the engine's frame after the return
| address and the phase, so its word 5 (44 of the frame) is at 52(SP). The
| wave is in D3 and the per-block increment in D5. Q31 result in D0; D1,
| A0, A1 are scratch, as for the native waves.
        .text
        .globl lfo3_wave_entry
lfo3_wave_entry:
        move.l 52(%sp),-(%sp)
        move.l %d5,-(%sp)
        move.l %d3,-(%sp)
        move.l 16(%sp),-(%sp)
        jsr lfo3_shape
        lea 16(%sp),%sp
        rts
