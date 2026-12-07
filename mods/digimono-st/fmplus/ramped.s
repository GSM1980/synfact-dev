| SPDX-License-Identifier: AGPL-3.0-or-later
| FM+ 0.9.0 (SY MnM): the ramped operator of fmplus.c (balanced backend,
| 16 steps a block), word for word, for the AUDIO CPU's fractional EMAC.
|
| void dm_fm_ramped(struct dm_fm_op *o, int32_t inc, int32_t c8, int32_t fb,
|                   int32_t *out, const int32_t *sine);
|
| o: {phase, ramp, prior, lp, fb}; c8 = TONE << 8 (q23 as mul31); sine: the
| 513-word Q29 table (sin_at: s[i] + mul31((s[i+1]-s[i]) << 8, frac), i = phase >> 23).
| Each step: s = sin_at(phase); phase += 2a + 3 step; a += 2 step (the two
| substeps), kept as phase += b, b += 4 step; d = (s - previous) >> 1 limited
| above at SIGNAL_TOP (it cannot fall below -SIGNAL); two one-pole substeps
| lp += mul31(d - lp, c8); out = amp_mix(lp before, the previous step's first
| substep, fb), or lp before when fb is 0. The caller (dm_fm_render) runs in
| MACSR 0x20 with ACC0 clear and restores ACC0 and ACCEXT01; ACC1, used for
| the feedback product, is saved and restored here.
.text
.balignw 4,0x4e71
.globl dm_fm_ramped
.type dm_fm_ramped,@function
dm_fm_ramped:
 lea -48(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 move.l %acc1,%d0
 move.l %d0,44(%sp)
 movclr.l %acc1,%d0
 movea.l 52(%sp),%a6          | o
 move.l 56(%sp),%d0           | inc
 movea.l 60(%sp),%a3          | c8
 move.l 64(%sp),%d4           | fb
 movea.l 68(%sp),%a0          | out
 movea.l 72(%sp),%a2          | sine
 lea 64(%a0),%a1              | end: 16 words
 move.l 4(%a6),%d1            | a
 move.l %d0,4(%a6)            | o->ramp = inc
 sub.l %d1,%d0
 asr.l #5,%d0                 | step
 move.l %d0,%d5
 lsl.l #2,%d5
 movea.l %d5,%a4              | s4 = 4 step
 add.l %d1,%d1                | 2a
 add.l %d0,%d1
 add.l %d0,%d1
 add.l %d0,%d1                | b = 2a + 3 step
 move.l (%a6),%d0             | phase
 movea.l 8(%a6),%a5           | previous
 move.l 12(%a6),%d2           | lp
 move.l 16(%a6),%d3           | delayed
 tst.l %d4
 beq.w 20f

| amp_mix loop
1: move.l %d0,%d5
 swap %d5
 mvz.w %d5,%d5
 lsr.l #7,%d5                 | i = phase >> 23
 move.l (%a2,%d5.l*4),%d7     | s[i]
 move.l 4(%a2,%d5.l*4),%d6
 sub.l %d7,%d6
 lsl.l #8,%d6                 | (s[i+1] - s[i]) << 8
 move.l %d0,%d5
 and.l #0x7fffff,%d5          | frac (Q23)
 mac.l %d6,%d5,%acc0
 add.l %d1,%d0                | phase += b
 add.l %a4,%d1                | b += 4 step
 movclr.l %acc0,%d5
 add.l %d7,%d5                | s
 move.l %d5,%d6
 sub.l %a5,%d6
 asr.l #1,%d6                 | d
 movea.l %d5,%a5              | previous = s
 cmp.l #0x1fffffc0,%d6
 ble.s 2f
 move.l #0x1fffffc0,%d6
2: move.l %d6,%d5
 sub.l %d2,%d5
 mac.l %d5,%a3,%acc0          | (d - lp) c8
 mac.l %d3,%d4,%acc1          | delayed x fb
 move.l %d3,%d5
 mulu.l %d4,%d5               | its low word
 movclr.l %acc0,%d3
 add.l %d2,%d3                | lp1: the next delayed; d2 is still the prior lp
 sub.l %d3,%d6
 mac.l %d6,%a3,%acc0          | (d - lp1) c8
 movclr.l %acc1,%d7           | top = mul31(delayed, fb)
 cmp.l #0x04000000,%d7
 bge.s 5f
 cmp.l #-0x04000000,%d7
 blt.s 6f
 lsl.l #4,%d7
 add.l %d2,%d7                | prior + top x 16
 moveq #27,%d6
 lsr.l %d6,%d5
 and.l #15,%d5
 add.l %d5,%d7                | + ((low >> 27) & 15)
 cmp.l #0x1fffffc0,%d7
 ble.s 3f
 move.l #0x1fffffc0,%d7
 bra.s 4f
3: cmp.l #-0x20000000,%d7
 bge.s 4f
 move.l #-0x20000000,%d7
4: move.l %d7,(%a0)+
 movclr.l %acc0,%d2
 add.l %d3,%d2                | lp2
 cmpa.l %a1,%a0
 bne.w 1b
 bra.s 30f
5: move.l #0x1fffffc0,%d7
 bra.s 4b
6: move.l #-0x20000000,%d7
 bra.s 4b

| fb 0: out = lp before
20: move.l %d0,%d5
 swap %d5
 mvz.w %d5,%d5
 lsr.l #7,%d5
 move.l (%a2,%d5.l*4),%d7
 move.l 4(%a2,%d5.l*4),%d6
 sub.l %d7,%d6
 lsl.l #8,%d6
 move.l %d0,%d5
 and.l #0x7fffff,%d5
 mac.l %d6,%d5,%acc0
 add.l %d1,%d0
 add.l %a4,%d1
 movclr.l %acc0,%d5
 add.l %d7,%d5
 move.l %d5,%d6
 sub.l %a5,%d6
 asr.l #1,%d6
 movea.l %d5,%a5
 cmp.l #0x1fffffc0,%d6
 ble.s 21f
 move.l #0x1fffffc0,%d6
21: move.l %d6,%d5
 sub.l %d2,%d5
 mac.l %d5,%a3,%acc0
 move.l %d2,(%a0)+
 movclr.l %acc0,%d3
 add.l %d2,%d3                | lp1
 sub.l %d3,%d6
 mac.l %d6,%a3,%acc0
 movclr.l %acc0,%d2
 add.l %d3,%d2                | lp2
 cmpa.l %a1,%a0
 bne.w 20b

30: move.l %d0,(%a6)           | phase
 move.l %a5,8(%a6)            | prior = previous
 moveq #-64,%d0
 and.l %d2,%d0
 move.l %d0,12(%a6)           | lp = floor23(lp)
 move.l %d3,16(%a6)           | fb = delayed
 move.l 44(%sp),%d0
 move.l %d0,%acc1
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 48(%sp),%sp
 rts
.size dm_fm_ramped,.-dm_fm_ramped
