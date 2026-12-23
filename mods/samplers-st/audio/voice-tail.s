| SPDX-License-Identifier: GPL-2.0-or-later
| The sample voice's render tail in one loop (samplers-st 1.6.7), one channel:
| the native render filter 400068ea (two one-pole stages, saturating), then
| the gain and output ramps (<syntakt/voice-gain.h>), with the natives' own EMAC
| operations. The gain products use ACC1, so that they overlap the filter's
| additions. Nothing is written but the output and the filter's memory.
|
| Per frame, with the filter's memory (s1, s2): a = c1 (x - s1), y1 = s1 + a,
| b = c2 (y1 - s2), y2 = s2 + b, x = y1 - y2, s1 = y1 + a, s2 = y2 + b.
        .text
        .even
        .globl sp_tail_still,sp_tail_ramps
        .macro filter_frame             | the filter's output in d4; a, b still to add
        move.l (%a0)+,%d2
        sub.l %d0,%d2
        sats.l %d2
        mac.l %a2,%d2,%acc0
        movclr.l %acc0,%d3
        add.l %d3,%d0
        sats.l %d0
        move.l %d0,%d2
        sub.l %d1,%d2
        sats.l %d2
        mac.l %a3,%d2,%acc0
        movclr.l %acc0,%d5
        add.l %d5,%d1
        sats.l %d1
        move.l %d0,%d4
        sub.l %d1,%d4
        sats.l %d4
        .endm
        .macro tail_begin
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 48(%sp),%a0
        movea.l 52(%sp),%a1
        movea.l 56(%sp),%a6
        movea.l (%a6),%a2
        movea.l 4(%a6),%a3
        move.l 8(%a6),%d0
        move.l 12(%a6),%d1
        movea.l 60(%sp),%a6
        .endm
        .macro tail_end
        movea.l 56(%sp),%a6
        move.l %d0,8(%a6)
        move.l %d1,12(%a6)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 44(%sp),%sp
        rts
        .endm
| void sp_tail_still(const s32 *in, s32 *out, u32 *filter, const struct st_voice_ramps *r)
| The gain at -1.0 and no ramp: one product.
        .section .hot.10.sp_tail_still,"ax",@progbits
        .even
sp_tail_still:
        tail_begin
        movea.l 8(%a6),%a4
        moveq #16,%d7
        movclr.l %acc1,%d2
1:      .rept 2
        filter_frame
        mac.l %a4,%d4,%acc1
        add.l %d3,%d0
        sats.l %d0
        add.l %d5,%d1
        sats.l %d1
        movclr.l %acc1,%d4
        move.l %d4,(%a1)+
        .endr
        subq.l #1,%d7
        bne.s 1b
        tail_end
        .text
| The same arguments, both ramps moving.
sp_tail_ramps:
        tail_begin
        move.l (%a6),%d6
        move.l 4(%a6),%d7
        movea.l 8(%a6),%a4
        movea.l 12(%a6),%a5
        lea 128(%a0),%a6
        movclr.l %acc1,%d2
2:      filter_frame
        msac.l %d6,%d4,%acc1
        add.l %d3,%d0
        sats.l %d0
        add.l %d7,%d6
        sats.l %d6
        movclr.l %acc1,%d4
        mac.l %a4,%d4,%acc1
        add.l %d5,%d1
        sats.l %d1
        adda.l %a5,%a4
        movclr.l %acc1,%d4
        move.l %d4,(%a1)+
        cmpa.l %a6,%a0
        bne.s 2b
        tail_end
