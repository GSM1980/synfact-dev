| SPDX-License-Identifier: GPL-2.0-or-later
| Chain fast's loops: the native's EMAC operations, in the same order on each
| accumulator (drive.c, multimode.c). OS 1.42 addresses.
        .text
        .even
        .globl chain_join,chain_drive_pair
        .globl chain_mm_filter,chain_mm_second,chain_mm_mix,chain_mm_mix_lp
        .globl chain_mm_still,chain_mm_still_lp
        .set A1,0x80008960                      | the filter's first output, 128 bytes
        .set B1,0x800089e0                      | its second one, then the second stage's
| The end of the copied first part: the native's frame off the stack.
chain_join:
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 100(%sp),%sp
        rts
| void chain_drive_pair(s32 *a, s32 *b, const u32 *p)
| 40001222..400013bc on two tracks. p: a's {gain, step, dry, step, wet,
| step}, then b's. a is the native's first track (ACC3, ACC0), b the second.
chain_drive_pair:
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 48(%sp),%a0
        movea.l 52(%sp),%a6
        movea.l 56(%sp),%a1
        movea.l (%a1),%a5
        movea.l 24(%a1),%a4
        move.l 4(%a1),%d7                       | a's gain step; b's stays in memory
        lea 0x800084d0,%a2                      | b clipped
        lea 0x80008450,%a1                      | a clipped
        move.l (%a6)+,%d5
        mac.l %a4,%d5,(%a0)+,%d1,%acc2
        movea.l #0x80000000,%a3
        moveq #31,%d2
        moveq #32,%d6
        move.l %d6,48(%sp)
        movea.l 56(%sp),%a6
        move.l 28(%a6),%d6                      | b's gain step
        movea.l 52(%sp),%a6
        addq.l #4,%a6
1:      mac.l %a5,%d1,%acc3
        adda.l %d6,%a4
        adda.l %d7,%a5
        move.l %acc2,%d0
        move.l %acc3,%d4
        move.l %d0,%d3
        asr.l %d2,%d3
        move.l %d4,%d5
        asr.l %d2,%d5
        move.l %d0,%d1
        eor.l %d3,%d1
        msac.l %a3,%d0,%acc2
        msac.l %d0,%d1,%acc2
        move.l %d4,%d1
        eor.l %d5,%d1
        msac.l %a3,%d4,%acc3
        msac.l %d4,%d1,%acc3
        move.l %acc2,%d0
        move.l %d0,%d1
        eor.l %d3,%d1
        msac.l %a3,%d0,%acc2
        msac.l %d0,%d1,%acc2
        move.l %acc3,%d4
        move.l %d4,%d1
        eor.l %d5,%d1
        msac.l %a3,%d4,%acc3
        msac.l %d4,%d1,%acc3
        move.l %acc2,%d0
        move.l %d0,%d1
        eor.l %d3,%d1
        msac.l %a3,%d0,%acc2
        msac.l %d0,%d1,%acc2
        move.l %acc3,%d4
        move.l %d4,%d1
        eor.l %d5,%d1
        msac.l %a3,%d4,%acc3
        msac.l %d4,%d1,(%a6)+,%d5,%acc3
        movclr.l %acc2,%d0
        move.l %d0,(%a2)+
        mac.l %a4,%d5,(%a0)+,%d1,%acc2
        movclr.l %acc3,%d4
        move.l %d4,(%a1)+
        subq.l #1,48(%sp)
        bne.w 1b
        movclr.l %acc2,%d0
| 40001378: out = dry x + wet y
        movea.l 56(%sp),%a6
        lea -132(%a0),%a0                       | back to a's first frame
        movea.l 52(%sp),%a1
        lea 0x80008450,%a2
        lea 0x800084d0,%a3
        movea.l 8(%a6),%a4
        move.l 16(%a6),%d5
        move.l 32(%a6),%d4
        move.l 40(%a6),%d6
        movea.l 12(%a6),%a5
        move.l 20(%a6),%d7
        move.l (%a0),%d1
        move.l (%a1),%d2
        moveq #32,%d0
2:      mac.l %a4,%d1,(%a2)+,%d1,%acc0
        mac.l %d5,%d1,4(%a0),%d1,%acc0
        mac.l %d4,%d2,(%a3)+,%d2,%acc1
        mac.l %d6,%d2,4(%a1),%d2,%acc1
        adda.l %a5,%a4
        add.l %d7,%d5
        add.l 36(%a6),%d4
        add.l 44(%a6),%d6
        movclr.l %acc0,%d3
        move.l %d3,(%a0)+
        movclr.l %acc1,%d3
        move.l %d3,(%a1)+
        subq.l #1,%d0
        bne.s 2b
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 44(%sp),%sp
        rts
| void chain_mm_filter(s32 *buffer, const s32 *c, s32 *m, u32 moving)
| 40001f74..4000202e: the filter, its two outputs to A1 and B1.
        .section .hot.30.chain_mm_filter,"ax",@progbits
        .even
chain_mm_filter:
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 52(%sp),%a0
        movem.l (%a0),%d2-%d7
        movea.l %d2,%a2
        movea.l %d3,%a3
        movea.l %d4,%a4
        movea.l %d5,%a5
        move.l %d6,%d4
        move.l %d7,%d5
        movea.l 56(%sp),%a0
        move.l (%a0),%d2
        move.l 4(%a0),%d3
        movea.l 48(%sp),%a0
        lea A1,%a1
        move.l (%a0)+,%d1
        moveq #32,%d0
        tst.l 60(%sp)
        beq.s 2f
        lea 0x80008720,%a6
1:      mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        adda.l (%a6),%a2
        mac.l %a3,%d2,%acc0
        adda.l 4(%a6),%a3
        msac.l %a4,%d3,%acc0
        adda.l 8(%a6),%a4
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        adda.l 12(%a6),%a5
        mac.l %d4,%d2,%acc1
        add.l 16(%a6),%d4
        mac.l %d5,%d3,(%a0)+,%d1,%acc1
        movclr.l %acc0,%d2
        move.l %d2,%d6
        asr.l #1,%d6
        add.l 20(%a6),%d5
        move.l %d6,(%a1)+
        movclr.l %acc1,%d3
        move.l %d3,B1-A1-4(%a1)
        subq.l #1,%d0
        bne.s 1b
        bra.s 3f
2:      mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a3,%d2,%acc0
        msac.l %a4,%d3,%acc0
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        mac.l %d4,%d2,%acc1
        mac.l %d5,%d3,(%a0)+,%d1,%acc1
        movclr.l %acc0,%d2
        move.l %d2,%d6
        asr.l #1,%d6
        move.l %d6,(%a1)+
        movclr.l %acc1,%d3
        move.l %d3,B1-A1-4(%a1)
        subq.l #1,%d0
        bne.s 2b
3:      movea.l 56(%sp),%a0
        move.l %d2,(%a0)
        move.l %d3,4(%a0)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 44(%sp),%sp
        rts
        .text
| void chain_mm_second(const s32 *buffer, const s32 *c, s32 last, s32 weight, s32 step)
| 400020c4..400020fc: the second stage, B1 to B1 (c: coefficients 6 and 7).
chain_mm_second:
        lea -32(%sp),%sp
        movem.l %d2-%d7/%a2-%a3,(%sp)
        movea.l 40(%sp),%a0
        movea.l (%a0),%a2
        movea.l 4(%a0),%a3
        movea.l 36(%sp),%a0
        move.l 44(%sp),%d4
        move.l 48(%sp),%d5
        move.l 52(%sp),%d7
        lea B1,%a1
        moveq #32,%d6
1:      mac.l %a3,%d4,(%a0)+,%d0,%acc0
        mac.l %a2,%d0,(%a1),%d4,%acc0
        adda.l 0x80008738,%a2
        adda.l 0x8000873c,%a3
        asr.l #8,%d0
        movclr.l %acc0,%d1
        move.l %d0,%d2
        sub.l %d1,%d2
        mac.l %d5,%d2,%acc0
        add.l %d7,%d5
        sats.l %d5
        add.l %d0,%d1
        asr.l #2,%d1
        movclr.l %acc0,%d2
        add.l %d1,%d2
        asl.l #6,%d2
        add.l %d2,%d2
        sats.l %d2
        move.l %d2,(%a1)+
        subq.l #1,%d6
        bne.s 1b
        movem.l (%sp),%d2-%d7/%a2-%a3
        lea 32(%sp),%sp
        rts
| void chain_mm_mix(s32 *buffer, const s32 *w, const s32 *step)
| 400022b2..400022f0: dry, first and second stage with three ramping weights.
chain_mm_mix:
        lea -32(%sp),%sp
        movem.l %d2-%d6/%a2-%a4,(%sp)
        movea.l 40(%sp),%a0
        movea.l (%a0)+,%a3
        movea.l (%a0)+,%a4
        move.l (%a0),%d2
        movea.l 44(%sp),%a0
        move.l (%a0)+,%d3
        move.l (%a0)+,%d4
        move.l (%a0),%d5
        movea.l 36(%sp),%a0
        lea A1,%a1
        lea B1,%a2
        move.l (%a0),%d0
        moveq #32,%d6
1:      mac.l %a3,%d0,(%a1)+,%d1,%acc0
        mac.l %a4,%d1,(%a2)+,%d1,%acc0
        mac.l %d2,%d1,4(%a0),%d0,%acc0
        adda.l %d3,%a3
        adda.l %d4,%a4
        add.l %d5,%d2
        movclr.l %acc0,%d1
        move.l %d1,(%a0)+
        subq.l #1,%d6
        bne.s 1b
        movem.l (%sp),%d2-%d6/%a2-%a4
        lea 32(%sp),%sp
        rts
| void chain_mm_mix_lp(s32 *buffer, s32 w, s32 step)
| The same when the dry weight and the second stage's are 0 and stay 0.
        .section .hot.10.chain_mm_mix_lp,"ax",@progbits
        .even
chain_mm_mix_lp:
        lea -16(%sp),%sp
        movem.l %d2-%d5,(%sp)
        movea.l 20(%sp),%a0
        move.l 24(%sp),%d2
        move.l 28(%sp),%d3
        lea A1,%a1
        move.l (%a1)+,%d0
        move.l (%a1)+,%d1
        moveq #16,%d4
1:      mac.l %d2,%d0,(%a1)+,%d0,%acc0
        add.l %d3,%d2
        mac.l %d2,%d1,(%a1)+,%d1,%acc1
        add.l %d3,%d2
        movclr.l %acc0,%d5
        move.l %d5,(%a0)+
        movclr.l %acc1,%d5
        move.l %d5,(%a0)+
        subq.l #1,%d4
        bne.s 1b
        movem.l (%sp),%d2-%d5
        lea 16(%sp),%sp
        rts
        .text
| void chain_mm_still_lp(s32 *buffer, const s32 *c, s32 *m, s32 first)
| void chain_mm_still(s32 *buffer, const s32 *c, s32 *m, s32 first, s32 dry)
| Filter and mix in one loop, in place, when no coefficient and no weight
| moves and the second stage's weight is 0: the two loops' own products, the
| mix's in ACC2. LP has no dry product.
        .macro still_frame dry
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a2,%d1,%acc0
        mac.l %a3,%d2,%acc0
        msac.l %a4,%d3,%acc0
        .if \dry
        mac.l %d7,%d1,%acc2
        .endif
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        msac.l %a5,%d1,%acc1
        mac.l %d4,%d2,%acc1
        mac.l %d5,%d3,(%a0)+,%d1,%acc1
        movclr.l %acc0,%d2
        move.l %d2,%d6
        asr.l #1,%d6
        mac.l %a6,%d6,%acc2
        movclr.l %acc1,%d3
        movclr.l %acc2,%d6
        move.l %d6,(%a1)+
        .endm
        .macro still_loop dry
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 52(%sp),%a0
        movem.l (%a0),%d2-%d7
        movea.l %d2,%a2
        movea.l %d3,%a3
        movea.l %d4,%a4
        movea.l %d5,%a5
        move.l %d6,%d4
        move.l %d7,%d5
        movea.l 56(%sp),%a0
        move.l (%a0),%d2
        move.l 4(%a0),%d3
        movea.l 60(%sp),%a6
        .if \dry
        move.l 64(%sp),%d7
        .endif
        movea.l 48(%sp),%a0
        movea.l %a0,%a1
        movclr.l %acc2,%d6
        move.l (%a0)+,%d1
        moveq #16,%d0
1:      still_frame \dry
        still_frame \dry
        subq.l #1,%d0
        bne.w 1b
        movea.l 56(%sp),%a0
        move.l %d2,(%a0)
        move.l %d3,4(%a0)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 44(%sp),%sp
        rts
        .endm
chain_mm_still_lp:
        still_loop 0
chain_mm_still:
        still_loop 1
