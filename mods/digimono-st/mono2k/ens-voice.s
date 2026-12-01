| SPDX-License-Identifier: GPL-3.0-only
| SY MnM 0.9.0: one ENS voice over a 16-sample block (mono2k.c ens_mono_half's
| inner loop), word for word.
|
| uint32_t dm_ens_voice(int32_t *s, uint32_t ph, uint32_t inc, uint32_t inv,
|                       uint32_t off, int32_t wa, int32_t wb);
|
| For each sample: x = blep_saw(ph), y = blep_saw(ph + off); s[i] +=
| (x wa + y wb) >> 15; ph += inc. Returns ph. blep_saw is the plain ramp
| (ph >> 16) - 32768 except within one increment of a wrap (ph < inc or
| ~ph < inc, that is ph + inc < 2 inc as unsigned words, inc < 2^31), where
| the subroutine below applies mono2k.c's corrections with the same 32-bit
| unsigned products. No EMAC use.
.text
.balignw 4,0x4e71
.globl dm_ens_voice
.type dm_ens_voice,@function
dm_ens_voice:
 lea -36(%sp),%sp
 movem.l %d2-%d7/%a2-%a4,(%sp)
 movea.l 40(%sp),%a0          | s
 move.l 44(%sp),%d0           | ph
 move.l 48(%sp),%d1           | inc
 movea.l 52(%sp),%a3          | inv
 movea.l 56(%sp),%a2          | off
 move.l 60(%sp),%d4           | wa
 move.l 64(%sp),%d5           | wb
 lea 64(%a0),%a1              | end
 move.l %d1,%d6
 add.l %d6,%d6                | 2 inc
 move.l #0x80000000,%d7       | the sign flip of the ramp's top word
1: move.l %d0,%d2
 add.l %d1,%d2
 cmp.l %d6,%d2
 bcs.s 10f                    | ph within an increment of a wrap
 move.l %d0,%d2
 add.l %a2,%d2                | p2
 move.l %d2,%d3
 add.l %d1,%d3
 cmp.l %d6,%d3
 bcs.s 10f
 move.l %d0,%d3
 eor.l %d7,%d3
 swap %d3
 ext.l %d3                    | x = (ph >> 16) - 32768
 muls.l %d4,%d3
 eor.l %d7,%d2
 swap %d2
 ext.l %d2                    | y
 muls.l %d5,%d2
2: add.l %d2,%d3
 asr.l #8,%d3
 asr.l #7,%d3
 add.l %d3,(%a0)+
 add.l %d1,%d0
 cmpa.l %a1,%a0
 bne.s 1b
 movem.l (%sp),%d2-%d7/%a2-%a4
 lea 36(%sp),%sp
 rts
10: move.l %d0,%d2             | either phase near a wrap: both through blep_saw
 bsr.s 20f
 move.l %d2,-(%sp)
 move.l %d0,%d2
 add.l %a2,%d2
 bsr.s 20f
 muls.l %d5,%d2               | y wb
 move.l (%sp)+,%d3
 muls.l %d4,%d3               | x wa
 move.l #0x80000000,%d7
 bra.s 2b

| blep_saw(d2) -> d2; uses d3 and d7
20: move.l %d2,%d7
 eori.l #0x80000000,%d7
 swap %d7
 ext.l %d7                    | s
 cmp.l %d1,%d2
 bcc.s 21f
 move.l %a3,%d3
 mulu.l %d2,%d3
 clr.w %d3
 swap %d3                     | t = (ph inv) >> 16
 move.l %d3,%d2
 mulu.l %d3,%d2
 clr.w %d2
 swap %d2                     | (t t) >> 16
 add.l %d3,%d3
 sub.l %d2,%d3
 sub.l #65536,%d3             | v
 asr.l #1,%d3
 sub.l %d3,%d7
 move.l %d7,%d2
 rts
21: move.l %d2,%d3
 not.l %d3
 cmp.l %d1,%d3
 bcc.s 22f
 move.l %a3,%d2
 mulu.l %d3,%d2
 clr.w %d2
 swap %d2                     | u = (~ph inv) >> 16
 move.l #65536,%d3
 sub.l %d2,%d3                | w
 move.l %d3,%d2
 mulu.l %d3,%d2
 clr.w %d2
 swap %d2                     | (w w) >> 16
 asr.l #1,%d2
 sub.l %d2,%d7
22: move.l %d7,%d2
 rts
.size dm_ens_voice,.-dm_ens_voice
