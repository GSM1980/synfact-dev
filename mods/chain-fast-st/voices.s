| SPDX-License-Identifier: GPL-2.0-or-later
| The loops of voices.c: SY SWARM's and SY CHORD's operators. Two frames a pass,
| 32 a call. Every EMAC product is one of the native's, in the mode the machines
| run in (fractional, saturating on store); ACC0..2 are clear before and after.
        .text

| A sample of a wave of 32-bit words: d7 the phase (16 bits of fraction), the
| index already in d2 and the fraction << 15 in d6; a5 the wave. Leaves
| T[i] - f T[i] + f T[i+1] in acc0.
        .macro wave
        lea (%a5,%d2.l*4),%a4
        move.l (%a4)+,%d3
        move.l %d3,%acc0
        msac.l %d6,%d3,(%a4),%d3,%acc0
        mac.l %d6,%d3,%acc0
        .endm

| u32 cv_swarm_op(s32 *out, const s32 *wave, u32 phase, u32 inc, s32 env, s32 step, const s32 *mod)
| out += -(env x the wave at phase + mod), wrapping. The phase is not masked
| here: only its low 25 bits count. mod 0: none.
        .macro swarm_frame M
        .if \M
        move.l (%a1)+,%d6
        add.l %d7,%d6
        move.l %d6,%d2
        mvz.w %d6,%d6
        .else
        move.l %d7,%d2
        mvz.w %d7,%d6
        .endif
        swap %d2
        and.l %d4,%d2
        lsl.l %d5,%d6
        wave
        add.l %a2,%d7
        movclr.l %acc0,%d6
        msac.l %d1,%d6,%acc0
        add.l %a3,%d1
        movclr.l %acc0,%d6
        add.l (%a0),%d6
        move.l %d6,(%a0)+
        .endm
        .balignw 16,0x4e71
        .globl cv_swarm_op
        .type cv_swarm_op,@function
cv_swarm_op:
        lea -40(%sp),%sp
        movem.l %d2-%d7/%a2-%a5,(%sp)
        movem.l 44(%sp),%a0/%a5
        move.l 52(%sp),%d7
        movea.l 56(%sp),%a2
        move.l 60(%sp),%d1
        movea.l 64(%sp),%a3
        move.l 68(%sp),%d0
        move.l #511,%d4
        moveq #15,%d5
        movea.l %d0,%a1
        tst.l %d0
        jbeq 2f
        moveq #16,%d0
        .balignw 16,0x4e71
1:      swarm_frame 1
        swarm_frame 1
        subq.l #1,%d0
        jbne 1b
        jbra 4f
        .balignw 16,0x4e71
2:      moveq #16,%d0
3:      swarm_frame 0
        swarm_frame 0
        subq.l #1,%d0
        jbne 3b
4:      move.l %d7,%d0
        movem.l (%sp),%d2-%d7/%a2-%a5
        lea 40(%sp),%sp
        rts
        .size cv_swarm_op,.-cv_swarm_op

| void cv_swarm_mod(s32 *sine, const s32 *noise, s32 *up, s32 *down, const s32 *g)
| One of the voice's three sines, a frame at a time from its two last values
| (y = 2 c y1 - y2, saturating), and what it adds to two operators' phases:
|   up = gu y + gn noise    down = gd y + gn noise    (g: gu gd gn, their steps)
| sine: y, y1, y2, c. An operator's native loop adds the same two products to
| its phase in ACC1. The phase is a whole number, so the sum can be cut before.
        .macro swarm_mod N,R,A,B
        mac.l %a3,\A,%acc2
        mac.l %a3,\A,%acc2
        .if \N
        move.l (%a0)+,%d3
        mac.l %a4,%d3,%acc0
        mac.l %a4,%d3,%acc1
        .endif
        movclr.l %acc2,%d6
        sub.l \B,%d6
        sats.l %d6
        mac.l %d4,%d6,%acc0
        mac.l %d5,%d6,%acc1
        move.l %d6,\B
        .if \R
        add.l %a5,%d4
        add.l %a6,%d5
        adda.l (%sp),%a4
        .endif
        movclr.l %acc0,%d6
        move.l %d6,(%a1)+
        movclr.l %acc1,%d6
        move.l %d6,(%a2)+
        .endm
        .macro swarm_mods N,R
        .balignw 16,0x4e71
1:      swarm_mod \N,\R,%d1,%d2
        swarm_mod \N,\R,%d2,%d1
        subq.l #1,%d7
        jbne 1b
        jbra 9f
        .endm
        .balignw 16,0x4e71
        .globl cv_swarm_mod
        .type cv_swarm_mod,@function
cv_swarm_mod:
        lea -48(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,4(%sp)
        movea.l 52(%sp),%a0
        movem.l 4(%a0),%d1-%d2/%a3
        movea.l 68(%sp),%a0
        movem.l (%a0),%d4-%d5/%a4-%a6
        move.l 20(%a0),%d6
        move.l %d6,(%sp)
        movem.l 56(%sp),%a0-%a2
        moveq #16,%d7
        move.l %a5,%d3
        or.l %d3,%d6
        move.l %a6,%d3
        or.l %d3,%d6
        jbne 3f
        tst.l %a4
        jbeq 2f
        swarm_mods 1,0
2:      swarm_mods 0,0
3:      swarm_mods 1,1
9:      movea.l 52(%sp),%a0
        move.l %d1,(%a0)+
        move.l %d1,(%a0)+
        move.l %d2,(%a0)
        movem.l 4(%sp),%d2-%d7/%a2-%a6
        lea 48(%sp),%sp
        rts
        .size cv_swarm_mod,.-cv_swarm_mod

| void cv_swarm_sine(s32 *sine): the sine's 32 frames alone.
        .balignw 16,0x4e71
        .globl cv_swarm_sine
        .type cv_swarm_sine,@function
cv_swarm_sine:
        movea.l 4(%sp),%a0
        move.l %d2,-(%sp)
        move.l %d3,-(%sp)
        movem.l 4(%a0),%d1-%d2/%a1
        moveq #16,%d0
1:      mac.l %a1,%d1,%acc0
        mac.l %a1,%d1,%acc0
        movclr.l %acc0,%d3
        sub.l %d2,%d3
        sats.l %d3
        mac.l %a1,%d3,%acc0
        mac.l %a1,%d3,%acc0
        move.l %d3,%d2
        movclr.l %acc0,%d3
        sub.l %d1,%d3
        sats.l %d3
        move.l %d3,%d1
        subq.l #1,%d0
        jbne 1b
        move.l %d1,(%a0)+
        move.l %d1,(%a0)+
        move.l %d2,(%a0)
        move.l (%sp)+,%d3
        move.l (%sp)+,%d2
        rts
        .size cv_swarm_sine,.-cv_swarm_sine

| u32 cv_chord_op(s32 *out, u32 phase, u32 inc, s32 env, s32 step, const struct {const s32 *wave[2]; s32 w[2],step[2];} *p)
| out = -(env x (w0 x wave 0 + w1 x wave 1)), the weights and env ramping. The
| phase counts in its low 24 bits. A second wave that stays at 0 is left out.
        .macro chord_index
        move.l %d7,%d2
        swap %d2
        mvz.b %d2,%d2
        mvz.w %d7,%d6
        lsl.l %d5,%d6
        .endm
        .macro chord_out
        movclr.l %acc0,%d6
        msac.l %d1,%d6,%acc0
        add.l %a3,%d1
        movclr.l %acc0,%d6
        move.l %d6,(%a0)+
        .endm
        .macro chord_two R
        chord_index
        lea (%a5,%d2.l*4),%a4
        add.l %a2,%d7
        move.l (%a4)+,%d3
        move.l %d3,%acc0
        msac.l %d6,%d3,(%a4),%d3,%acc0
        adda.l %a6,%a4
        mac.l %d6,%d3,(%a4)+,%d3,%acc0
        move.l %d3,%acc2
        msac.l %d6,%d3,(%a4),%d3,%acc2
        mac.l %d6,%d3,%acc2
        movclr.l %acc0,%d2
        movclr.l %acc2,%d3
        mac.l %d4,%d2,%acc0
        mac.l %d0,%d3,%acc0
        .if \R
        add.l (%sp),%d4
        add.l 4(%sp),%d0
        .endif
        chord_out
        .endm
        .macro chord_one
        chord_index
        wave
        add.l %a2,%d7
        movclr.l %acc0,%d2
        mac.l %d4,%d2,%acc0
        chord_out
        .endm
        .balignw 16,0x4e71
        .globl cv_chord_op
        .type cv_chord_op,@function
cv_chord_op:
        lea -52(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,8(%sp)
        movea.l 76(%sp),%a4
        movem.l 56(%sp),%a0/%a1/%a2/%a3
        move.l %a1,%d7
        move.l %a3,%d1
        movea.l 72(%sp),%a3
        movem.l (%a4),%a5/%a6
        movem.l 8(%a4),%d0/%d2-%d4
        move.l %d3,(%sp)
        move.l %d4,4(%sp)
        or.l %d4,%d3
        move.l %d0,%d4
        move.l %d2,%d0
        suba.l %a5,%a6
        subq.l #4,%a6
        lea 128(%a0),%a1
        moveq #15,%d5
        tst.l %d3
        jbne 3f
        tst.l %d0
        jbeq 1f
        .balignw 16,0x4e71
2:      chord_two 0
        chord_two 0
        cmpa.l %a0,%a1
        jbne 2b
        jbra 9f
        .balignw 16,0x4e71
1:      chord_one
        chord_one
        cmpa.l %a0,%a1
        jbne 1b
        jbra 9f
        .balignw 16,0x4e71
3:      chord_two 1
        chord_two 1
        cmpa.l %a0,%a1
        jbne 3b
9:      move.l %d7,%d0
        movem.l 8(%sp),%d2-%d7/%a2-%a6
        lea 52(%sp),%sp
        rts
        .size cv_chord_op,.-cv_chord_op

| void cv_chord_render(s32 *out, u32 *voice): the native's frame, the operators
| of voices.c, and on into the native after its own (40007b6e: a2 the voice, d2
| the output).
        .balignw 16,0x4e71
        .globl cv_chord_render
        .type cv_chord_render,@function
cv_chord_render:
        link.w %fp,#-32
        movem.l %d2-%d3/%a2-%a3,(%sp)
        movea.l 12(%fp),%a2
        move.l 8(%fp),%d2
        move.l %a2,-(%sp)
        jsr cv_chord_operators
        addq.l #4,%sp
        jmp 0x40007b6e
        .size cv_chord_render,.-cv_chord_render
