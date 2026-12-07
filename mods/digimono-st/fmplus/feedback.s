| SPDX-License-Identifier: AGPL-3.0-or-later
| FM+ 0.9.0 (SY MnM): the self-FM operator of fmplus.c (all 32 samples a
| block), word for word, for the AUDIO CPU's fractional EMAC.
|
| void dm_fm_feedback(struct dm_fm_op *o, int32_t inc, int32_t c8,
|                     int32_t amount, int32_t *out, const int32_t *sine);
|
| Each sample: phase += inc; s = sin_step(phase + delayed), the 513-word
| table read at the start of the original's 8192 steps; delayed = the offset
| s x amount / 2^13 truncated toward zero (feedback_offset: the top word from
| the EMAC, the low bits from the integer product); d = clip(s - previous);
| out = lp; lp += mul31(d - lp, c8). MACSR 0x20, ACC0 clear on entry and on
| return (dm_fm_render).
.text
.balignw 4,0x4e71
.globl dm_fm_feedback
.type dm_fm_feedback,@function
dm_fm_feedback:
 lea -44(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 movea.l 48(%sp),%a5          | o
 movea.l 52(%sp),%a6          | inc
 movea.l 56(%sp),%a3          | c8
 move.l 60(%sp),%d1           | amount
 move.l %d1,%d0
 swap %d0
 clr.w %d0
 movea.l %d0,%a4              | amount << 16
 movea.l 64(%sp),%a0          | out
 lea 128(%a0),%a1             | end: 32 words
 movea.l 68(%sp),%a2          | sine
 move.l (%a5),%d0             | phase
 move.l 8(%a5),%d2            | previous
 move.l 12(%a5),%d3           | lp
 move.l 16(%a5),%d4           | delayed
1: add.l %a6,%d0               | phase += inc
 move.l %d0,%d5
 add.l %d4,%d5
 and.l #0xfff80000,%d5        | the original's step
 move.l %d5,%d6
 swap %d6
 mvz.w %d6,%d6
 lsr.l #7,%d6
 move.l (%a2,%d6.l*4),%d7
 move.l 4(%a2,%d6.l*4),%d6
 sub.l %d7,%d6
 lsl.l #8,%d6
 and.l #0x7fffff,%d5
 mac.l %d6,%d5,%acc0
 movclr.l %acc0,%d5
 add.l %d7,%d5                | s
 mac.l %d5,%a4,%acc0          | s x amount / 2^15
 move.l %d5,%d6
 mulu.l %d1,%d6               | its low word
 movclr.l %acc0,%d4
 lsl.l #2,%d4
 move.l %d6,%d7
 lsr.l #8,%d7
 lsr.l #5,%d7
 and.l #3,%d7
 add.l %d7,%d4                | floor(s x amount / 2^13)
 tst.l %d5
 bge.s 2f
 and.l #8191,%d6
 beq.s 2f
 addq.l #1,%d4                | toward zero
2: move.l %d5,%d6
 sub.l %d2,%d6
 move.l %d5,%d2               | previous = s
 cmp.l #0x1fffffc0,%d6
 ble.s 3f
 move.l #0x1fffffc0,%d6
 bra.s 4f
3: cmp.l #-0x20000000,%d6
 bge.s 4f
 move.l #-0x20000000,%d6
4: move.l %d3,(%a0)+
 sub.l %d3,%d6
 mac.l %d6,%a3,%acc0
 movclr.l %acc0,%d6
 add.l %d6,%d3
 cmpa.l %a1,%a0
 bne.w 1b
 move.l %d0,(%a5)
 move.l %d2,8(%a5)
 moveq #-64,%d0
 and.l %d3,%d0
 move.l %d0,12(%a5)           | lp = floor23(lp)
 move.l %d4,16(%a5)
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 44(%sp),%sp
 rts
.size dm_fm_feedback,.-dm_fm_feedback
