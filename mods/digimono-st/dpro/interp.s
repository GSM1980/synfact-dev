| SPDX-License-Identifier: AGPL-3.0-or-later
| DigiPRO 0.9.0 (SY MnM): dpro.c's interp(), the kernel's 5-tap, 32-phase
| interpolator with the slope term, word for word, on the EMAC.
|
| void dm_dp_interp(const int32_t *buf, uint32_t fr, uint32_t il, int32_t g8,
|                   int32_t *out, unsigned n, int add, const int32_t *kernel);
|
| For each of the n outputs: r = (P + 2^23) mod 2^24 (dpro.c's r); c =
| kernel + 10 (r >> 19) (B and A of each tap); x = buf + (P >> 24). R = P +
| 2^23 runs beside P (both + il an output): r >> 19 is (R << 8) >> 27 and
| (r & 0x7ffff) << 12 is (R << 13) >> 1, as unsigned words.
| sum = sum x B, slope = sum x A (ACC0, ACC1); v = sat(sum + mul31(slope,
| (r & 0x7ffff) << 12)); out = mul31(v, g8) (m23), or out += it; P += il.
| MACSR 0x20, ACC0 and ACC1 clear on entry and on return (dm_dp_render).
.set ONE,0x4000000
.set TOP,0x3fffff8
.text
.balignw 4,0x4e71
.globl dm_dp_interp
.type dm_dp_interp,@function
dm_dp_interp:
 lea -48(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)  | 0..43; 44 end
 movea.l 52(%sp),%a2          | buf
 move.l 56(%sp),%d0           | P
 movea.l 60(%sp),%a6          | il
 move.l 64(%sp),%d7           | g8
 movea.l 68(%sp),%a0          | out
 move.l 72(%sp),%d1
 lsl.l #2,%d1
 lea (%a0,%d1.l),%a1
 move.l %a1,44(%sp)           | end
 movea.l 80(%sp),%a3          | kernel
 movea.l %d0,%a1
 adda.l #0x800000,%a1         | R
 moveq #27,%d1
 tst.l 76(%sp)
 bne.w 20f
1: move.l %a1,%d4
 lsl.l #8,%d4
 lsr.l %d1,%d4                | r >> 19
 mulu.w #40,%d4
 lea (%a3,%d4.l),%a4
 move.l %d0,%d5
 moveq #24,%d6
 lsr.l %d6,%d5
 lea (%a2,%d5.l*4),%a5
 move.l (%a4)+,%d3
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,%acc1
 move.l %a1,%d4
 lsl.l #8,%d4
 lsl.l #5,%d4
 lsr.l #1,%d4                 | (r & 0x7ffff) << 12
 movclr.l %acc0,%d5           | sum
 movclr.l %acc1,%d6           | slope
 mac.l %d6,%d4,%acc0
 movclr.l %acc0,%d6
 add.l %d6,%d5
 move.l %d5,%d6
 add.l #ONE,%d6
 cmp.l #TOP+ONE,%d6
 bhi.s 5f
2: mac.l %d5,%d7,%acc0
 movclr.l %acc0,%d5
 move.l %d5,(%a0)+
 add.l %a6,%d0
 adda.l %a6,%a1
 cmpa.l 44(%sp),%a0
 bne.w 1b
 bra.w 30f
5: tst.l %d5
 blt.s 6f
 move.l #TOP,%d5
 bra.s 2b
6: move.l #-ONE,%d5
 bra.s 2b

| add: out += it
20: move.l %a1,%d4
 lsl.l #8,%d4
 lsr.l %d1,%d4                | r >> 19
 mulu.w #40,%d4
 lea (%a3,%d4.l),%a4
 move.l %d0,%d5
 moveq #24,%d6
 lsr.l %d6,%d5
 lea (%a2,%d5.l*4),%a5
 move.l (%a4)+,%d3
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,(%a4)+,%d3,%acc1
 move.l (%a5)+,%d2
 mac.l %d2,%d3,(%a4)+,%d3,%acc0
 mac.l %d2,%d3,%acc1
 move.l %a1,%d4
 lsl.l #8,%d4
 lsl.l #5,%d4
 lsr.l #1,%d4                 | (r & 0x7ffff) << 12
 movclr.l %acc0,%d5           | sum
 movclr.l %acc1,%d6           | slope
 mac.l %d6,%d4,%acc0
 movclr.l %acc0,%d6
 add.l %d6,%d5
 move.l %d5,%d6
 add.l #ONE,%d6
 cmp.l #TOP+ONE,%d6
 bhi.s 25f
22: mac.l %d5,%d7,%acc0
 movclr.l %acc0,%d5
 add.l (%a0),%d5
 move.l %d5,(%a0)+
 add.l %a6,%d0
 adda.l %a6,%a1
 cmpa.l 44(%sp),%a0
 bne.w 20b
 bra.w 30f
25: tst.l %d5
 blt.s 26f
 move.l #TOP,%d5
 bra.s 22b
26: move.l #-ONE,%d5
 bra.s 22b

30: movem.l (%sp),%d2-%d7/%a2-%a6
 lea 48(%sp),%sp
 rts
.size dm_dp_interp,.-dm_dp_interp
