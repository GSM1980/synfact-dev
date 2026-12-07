| SPDX-License-Identifier: AGPL-3.0-or-later
| FM+ 0.9.0 (SY MnM): the carrier of fmplus.c (balanced backend, 16 steps a
| block), word for word, for the AUDIO CPU's fractional EMAC.
|
| void dm_fm_carrier(struct dm_fm_voice *v, int32_t inc, int32_t c8,
|                    const int32_t *ops, const int32_t *g16, unsigned n,
|                    int32_t *out, const int32_t *sine);
|
| ops: the operators' 3 x 32 words; g16: the three gains x 16 (q27 as
| mul31); n 2 (STAT, DYN: the second operator has 32 words, a pair a step)
| or 3 (PAR). Each step: out = sin_at(phase) >> 3 (the raw >> 2 and the
| block's DC halving), then two substeps: mix = clip(q27 sums), prior = lp,
| lp += mul31(mix - lp, c8), a += step, phase += a + 2 prior. v: phase at
| +0, ramp at +4, lp at +8 (offsets of struct dm_fm_voice after op[3]).
| MACSR 0x20, ACC0 clear on entry and on return (dm_fm_render).
.set PHASE,60
.set RAMP,64
.set LP,68
.text
.balignw 4,0x4e71
.globl dm_fm_carrier
.type dm_fm_carrier,@function
dm_fm_carrier:
 lea -56(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)    | 0..43; 44 g2, 48 end, 52 step
 movea.l 60(%sp),%a6          | v
 move.l 64(%sp),%d0           | inc
 movea.l 68(%sp),%a5          | c8
 movea.l 76(%sp),%a0          | g16
 move.l (%a0),%d3             | g0
 move.l 4(%a0),%d4            | g1
 move.l 8(%a0),44(%sp)        | g2
 movea.l 84(%sp),%a0          | out
 lea 64(%a0),%a3
 move.l %a3,48(%sp)           | end
 movea.l 88(%sp),%a4          | sine
 movea.l 72(%sp),%a3          | ops[0]
 lea 128(%a3),%a2             | ops[1]
 move.l RAMP(%a6),%d1         | a
 move.l %d0,RAMP(%a6)         | v->ramp = inc
 sub.l %d1,%d0
 asr.l #5,%d0
 movea.l %d0,%a1              | step
 move.l %d0,52(%sp)
 move.l PHASE(%a6),%d0
 move.l LP(%a6),%d2
 moveq #3,%d5
 cmp.l 80(%sp),%d5
 beq.w 20f

| n = 2: the second operator's even then odd word
1: move.l %d0,%d5
 swap %d5
 mvz.w %d5,%d5
 lsr.l #7,%d5
 move.l (%a4,%d5.l*4),%d7
 move.l 4(%a4,%d5.l*4),%d5
 sub.l %d7,%d5
 lsl.l #8,%d5
 move.l %d0,%d6
 and.l #0x7fffff,%d6
 mac.l %d5,%d6,%acc0
 move.l (%a3)+,%d5
 movclr.l %acc0,%d6
 add.l %d7,%d6
 asr.l #3,%d6
 move.l %d6,(%a0)+            | out
 mac.l %d5,%d3,%acc0
 movclr.l %acc0,%d6           | first
 move.l (%a2)+,%d5
 mac.l %d5,%d4,%acc0
 movclr.l %acc0,%d5
 add.l %d6,%d5
 cmp.l #0x1fffffc0,%d5
 ble.s 2f
 move.l #0x1fffffc0,%d5
 bra.s 3f
2: cmp.l #-0x20000000,%d5
 bge.s 3f
 move.l #-0x20000000,%d5
3: sub.l %d2,%d5
 mac.l %d5,%a5,%acc0
 add.l %a1,%d1                | a += step
 add.l %d1,%d0
 add.l %d2,%d0
 add.l %d2,%d0                | phase += a + 2 prior
 movclr.l %acc0,%d7
 add.l %d7,%d2                | lp
 move.l (%a2)+,%d5
 mac.l %d5,%d4,%acc0
 movclr.l %acc0,%d5
 add.l %d6,%d5
 cmp.l #0x1fffffc0,%d5
 ble.s 4f
 move.l #0x1fffffc0,%d5
 bra.s 5f
4: cmp.l #-0x20000000,%d5
 bge.s 5f
 move.l #-0x20000000,%d5
5: sub.l %d2,%d5
 mac.l %d5,%a5,%acc0
 add.l %a1,%d1
 add.l %d1,%d0
 add.l %d2,%d0
 add.l %d2,%d0
 movclr.l %acc0,%d7
 add.l %d7,%d2
 cmpa.l 48(%sp),%a0
 bne.w 1b
 bra.w 30f

| n = 3: one mix for both substeps
20: movea.l 44(%sp),%a6        | g2 (v is reloaded at the end)
 movea.l %a3,%a1              | ops[0]
 lea 256(%a3),%a3             | ops[2]
21: move.l %d0,%d5
 swap %d5
 mvz.w %d5,%d5
 lsr.l #7,%d5
 move.l (%a4,%d5.l*4),%d7
 move.l 4(%a4,%d5.l*4),%d5
 sub.l %d7,%d5
 lsl.l #8,%d5
 move.l %d0,%d6
 and.l #0x7fffff,%d6
 mac.l %d5,%d6,%acc0
 move.l (%a1)+,%d5
 movclr.l %acc0,%d6
 add.l %d7,%d6
 asr.l #3,%d6
 move.l %d6,(%a0)+            | out
 mac.l %d5,%d3,%acc0
 movclr.l %acc0,%d6           | first
 move.l (%a2)+,%d5
 mac.l %d5,%d4,%acc0
 movclr.l %acc0,%d5
 add.l %d6,%d5
 cmp.l #0x1fffffc0,%d5
 ble.s 22f
 move.l #0x1fffffc0,%d5
 bra.s 23f
22: cmp.l #-0x20000000,%d5
 bge.s 23f
 move.l #-0x20000000,%d5
23: move.l (%a3)+,%d6
 mac.l %d6,%a6,%acc0
 movclr.l %acc0,%d6
 add.l %d6,%d5
 cmp.l #0x1fffffc0,%d5
 ble.s 24f
 move.l #0x1fffffc0,%d5
 bra.s 25f
24: cmp.l #-0x20000000,%d5
 bge.s 25f
 move.l #-0x20000000,%d5
25: move.l %d5,%d6              | mix
 sub.l %d2,%d5
 mac.l %d5,%a5,%acc0
 move.l 52(%sp),%d5           | step
 add.l %d5,%d1
 add.l %d1,%d0
 add.l %d2,%d0
 add.l %d2,%d0
 movclr.l %acc0,%d7
 add.l %d7,%d2
 sub.l %d2,%d6
 mac.l %d6,%a5,%acc0
 add.l %d5,%d1
 add.l %d1,%d0
 add.l %d2,%d0
 add.l %d2,%d0
 movclr.l %acc0,%d7
 add.l %d7,%d2
 cmpa.l 48(%sp),%a0
 bne.w 21b
 movea.l 60(%sp),%a6

30: move.l %d0,PHASE(%a6)
 moveq #-64,%d0
 and.l %d2,%d0
 move.l %d0,LP(%a6)           | lp = floor23(lp)
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 56(%sp),%sp
 rts
.size dm_fm_carrier,.-dm_fm_carrier
