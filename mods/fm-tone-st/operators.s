| SPDX-License-Identifier: GPL-2.0-or-later
| FM TONE's operators at the track rate (x1, the profile the port ships): the
| words of the imported engine's four operator kernels, with less work (1.1.3).
| dsp.s and bindings.s send the engine's calls here; with FM_ECO's x2 byte set
| (tests only) they go on to the imported kernels.
|
| void op(u32 track, const struct {u32 op; s32 g1,g2; s32 *in1,*in2,*out,*raw;} *p)
|   fm_op_mod_one, fm_op_mod_two   phase modulated by in1 x g1 + in2 x g2
|   fm_op_fb_one, fm_op_fb_two     phase modulated by the operator's last output x FDBK
|   _one: one wave; _two: two waves, w1 x the first + w2 x the second (HARM)
| Per frame, everything fractional and saturating (MACSR a0h, the scheduler's):
|   x = phase + the modulation;  i = bits 16..23 of x, f = bits 0..15 of x << 15
|   y = T[i] - f T[i] + f T[i+1]  (each wave);  raw = y;  out = -(env x y)
|   phase = (phase + 2 inc) mod 2^24;  env, g1, g2 ramp over the block.
|
| What is left out when it does nothing: the products by a gain that stays at 0
| (most operators have no modulator, or one), the ramps with step 0, the waves and
| the weights read from memory again on every frame. The interpolation adds -f T[i] before
| f T[i+1]: the sums stay under 2.0 and the accumulator's extension holds them
| exactly, so the order does not show.
        .text
| The imported kernels, and what bindings.s calls FM_ECO and FM_CONTEXT0
        .set FAST_40001298,fm_kernels+0x4d4
        .set FAST_40001410,fm_kernels+0x874
        .set FAST_400017FE,fm_kernels+0xbd0
        .set FAST_40001950,fm_kernels+0x1e4
        .set ECO_X2,fm_state+0x31ec+16
        .set CONTEXTS,0x80000570
| An operator's state, at CONTEXTS + 708h x track + 58h x operator
        .set PHASE,0x1c
        .set INC,0x20
        .set ENV_TO,0x28
        .set ENV,0x2c
        .set G1,0x38
        .set G2,0x3c
        .set MORPH,0x40
        .set MORPH_FROM,0x44
        .set WAVE1,0x48
        .set WAVE2,0x4c
        .set WAVE1_FROM,0x50
        .set WAVE2_FROM,0x54
| the track's, from its first operator
        .set LAST,0x168
        .set FDBK_TO,0x16c
        .set FDBK,0x170
| the stack frame
        .set sENV,0
        .set COUNT,4
        .set sG1,8
        .set sG2,12
        .set W1,16
        .set WAVES,20
        .set STATE,24
        .set LAST_AT,28
        .set LOOSE,32
        .set SAVED,36
        .set FRAME,80
        .set TRACK,FRAME+4
        .set PARAMS,FRAME+8

| One frame. T: waves 1, 2. M: 0 no modulation, 1 one input, 2 two, 3 feedback.
| R: 1 with the ramps of the gains.
| d1 env, d7 phase, a5 wave 1, a0 out, a3 raw
| M 0: d0 2 inc, d4 ffffffh;  T 1, M 1 or 3: a6 2 inc, d0 ffffffh;  else d0 2 inc
| << 8 and d7 phase << 8
| d4 g1, a1 in1, a2 in2, a6 g2, d5 15 (T 2, M 1 or 2: w2)
| T 2: a6 the way from wave 1 to wave 2, a1 w1, a2 w2 (M 1: a2 w1; M 2: all on the stack)
        .macro frame T,M,R
        .if \M
        movclr.l %acc1,%d6
        move.l %d6,%d2
        swap %d2
        mvz.b %d2,%d2
        mvz.w %d6,%d6
        .else
        move.l %d7,%d2
        swap %d2
        mvz.w %d2,%d2
        mvz.w %d7,%d6
        .endif
        .if (\T == 2) & ((\M == 1) + (\M == 2))
        lsl.l #8,%d6
        lsl.l #7,%d6
        .else
        lsl.l %d5,%d6
        .endif
        lea (%a5,%d2.l*4),%a4
        .if \M == 0
        add.l %d0,%d7
        and.l %d4,%d7
        .elseif (\T == 1) & (\M != 2)
        add.l %a6,%d7
        and.l %d0,%d7
        .else
        add.l %d0,%d7
        move.l %d7,%d2
        .endif
        move.l (%a4)+,%d3
        .if (\M == 2) + ((\T == 2) & (\M != 0))
        lsr.l #8,%d2
        .endif
        move.l %d3,%acc0
        msac.l %d6,%d3,(%a4),%d3,%acc0
        .if (\T == 1) & ((\M == 1) + (\M == 3))
        move.l %d7,%acc1
        .elseif \M
        move.l %d2,%acc1
        .endif
        .if \T == 1
        mac.l %d6,%d3,%acc0
        .else
        .if \M == 2
        adda.l WAVES(%sp),%a4
        .else
        adda.l %a6,%a4
        .endif
        mac.l %d6,%d3,(%a4)+,%d3,%acc0
        move.l %d3,%acc2
        msac.l %d6,%d3,(%a4),%d3,%acc2
        .if \M == 2
        mac.l %d6,%d3,W1(%sp),%a4,%acc2
        .else
        mac.l %d6,%d3,%acc2
        .endif
        movclr.l %acc0,%d2
        movclr.l %acc2,%d3
        .if (\M == 0) + (\M == 3)
        mac.l %a1,%d2,%acc0
        mac.l %a2,%d3,%acc0
        .elseif \M == 1
        mac.l %a2,%d2,%acc0
        mac.l %d5,%d3,%acc0
        .else
        mac.l %a4,%d2,%acc0
        mac.l %d5,%d3,%acc0
        .endif
        .endif
        .if \R & (\M != 0)
        add.l sG1(%sp),%d4
        .endif
        movclr.l %acc0,%d6
        .if (\M == 1) + (\M == 2)
        msac.l %d1,%d6,(%a1)+,%d3,%acc0
        .else
        msac.l %d1,%d6,%acc0
        .endif
        move.l %d6,(%a3)+
        add.l (%sp),%d1
        .if \M == 1
        mac.l %d4,%d3,%acc1
        .elseif \M == 2
        .if \R
        adda.l sG2(%sp),%a6
        .endif
        mac.l %d4,%d3,(%a2)+,%d3,%acc1
        mac.l %a6,%d3,%acc1
        .endif
        movclr.l %acc0,%d6
        move.l %d6,(%a0)+
        .if \M == 3
        mac.l %d4,%d6,%acc1
        .endif
        .endm

| A block's loop: the first frame's modulation, then 16 times two frames.
        .macro loop T,M,R
        .if \M == 0
        move.l #0xffffff,%d4
        .elseif (\T == 1) & (\M != 2)
        movea.l %d0,%a6
        move.l #0xffffff,%d0
        .else
        lsl.l #8,%d7
        lsl.l #8,%d0
        .endif
        .if \M == 1
        move.l (%a1)+,%d3
        mac.l %d4,%d3,%acc1
        .elseif \M == 2
        move.l (%a1)+,%d3
        mac.l %d4,%d3,(%a2)+,%d3,%acc1
        mac.l %a6,%d3,%acc1
        .elseif \M == 3
        movea.l LAST_AT(%sp),%a4
        move.l (%a4),%d6
        mac.l %d4,%d6,%acc1
        .endif
        .balignw 16,0x4e71
9:      frame \T,\M,\R
        frame \T,\M,\R
        subq.l #1,COUNT(%sp)
        jbne 9b
        .if (\M == 2) + ((\T == 2) & (\M != 0))
        jbra shifted_done
        .else
        jbra operator_done
        .endif
        .endm

| The start all four share. Leaves a4 the operator's state, a6 the track's.
        .macro operator_begin original
        tst.b ECO_X2
        jbne \original
        lea -FRAME(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,SAVED(%sp)
        move.l TRACK(%sp),%d0
        movea.l PARAMS(%sp),%a2
        move.l #0x708,%d1
        muls.l %d1,%d0
        moveq #0x58,%d1
        muls.l (%a2),%d1
        lea CONTEXTS,%a6
        adda.l %d0,%a6
        lea (%a6,%d1.l),%a4
        move.l %a4,STATE(%sp)
        move.l ENV(%a4),%d1
        move.l ENV_TO(%a4),%d2
        move.l %d2,ENV(%a4)
        sub.l %d1,%d2
        asr.l #5,%d2
        move.l %d2,(%sp)
        moveq #16,%d2
        move.l %d2,COUNT(%sp)
        move.l PHASE(%a4),%d7
        move.l %d7,%acc1
        move.l INC(%a4),%d0
        add.l %d0,%d0
        movea.l WAVE1(%a4),%a5
        movea.l 20(%a2),%a0
        movea.l 24(%a2),%a3
        moveq #15,%d5
        .endm
| The feedback: d4 its gain, d2 its step (Z when both are 0)
        .macro feedback_begin
        lea LAST(%a6),%a1
        move.l %a1,LAST_AT(%sp)
        move.l #0xa2f980,%d3
        move.l FDBK_TO(%a6),%d2
        mac.l %d3,%d2,%acc0
        movclr.l %acc0,%d2
        move.l FDBK(%a6),%d4
        move.l %d2,FDBK(%a6)
        sub.l %d4,%d2
        asr.l #5,%d2
        move.l %d2,sG1(%sp)
        .endm
| The two inputs: d4 g1, d2 its step, a6 g2, d3 its step, a1 in1, a2 in2. An
| input whose gain stays at 0 goes second.
        .macro inputs_begin
        lea LOOSE(%sp),%a1              | no feedback: the last output goes nowhere
        move.l %a1,LAST_AT(%sp)
        move.l G1(%a4),%d4
        move.l 4(%a2),%d2
        move.l %d2,G1(%a4)
        sub.l %d4,%d2
        asr.l #5,%d2
        movea.l G2(%a4),%a6
        move.l 8(%a2),%d3
        move.l %d3,G2(%a4)
        sub.l %a6,%d3
        asr.l #5,%d3
        movea.l 12(%a2),%a1
        movea.l 16(%a2),%a2
        move.l %d4,%d6
        or.l %d2,%d6
        jbne 8f
        move.l %a6,%d4
        movea.l %d6,%a6
        move.l %d3,%d2
        moveq #0,%d3
        move.l %a1,%d6
        movea.l %a2,%a1
        movea.l %d6,%a2
8:      move.l %d2,sG1(%sp)
        move.l %d3,sG2(%sp)
        .endm
| The two waves: d3 w1, d6 w2, and the way between them on the stack. The weights
| do not ramp: the imported kernels mean to when the waves are the last block's,
| but test a store in place of a compare, so they take the new ones at once.
| a4 the state; keeps d0..d2, d4, d5, d7, a0..a3, a5, a6
        .macro waves_begin
        move.l MORPH(%a4),%d6
        move.l WAVE2(%a4),%d3
        move.l %a5,WAVE1_FROM(%a4)
        move.l %d3,WAVE2_FROM(%a4)
        move.l %d6,MORPH_FROM(%a4)
        sub.l %a5,%d3
        subq.l #4,%d3
        move.l %d3,WAVES(%sp)
        move.l #0x7f000000,%d3
        sub.l %d6,%d3
        move.l %d3,W1(%sp)
        .endm

        .balignw 16,0x4e71
        .globl fm_op_fb_one
        .type fm_op_fb_one,@function
fm_op_fb_one:
        operator_begin FAST_400017FE
        feedback_begin
        tst.l %d2
        jbne fb_one_ramp
        tst.l %d4
        jbeq one_plain
        loop 1,3,0
        .balignw 16,0x4e71
fb_one_ramp:
        loop 1,3,1
        .balignw 16,0x4e71
one_plain:
        loop 1,0,0

        .balignw 16,0x4e71
        .globl fm_op_mod_one
        .type fm_op_mod_one,@function
fm_op_mod_one:
        operator_begin FAST_40001298
        inputs_begin
        move.l %a6,%d6
        or.l %d3,%d6
        jbne mod_one_both
        tst.l %d2
        jbne mod_one_ramp
        tst.l %d4
        jbeq one_plain
        loop 1,1,0
        .balignw 16,0x4e71
mod_one_ramp:
        loop 1,1,1
        .balignw 16,0x4e71
mod_one_both:
        or.l %d3,%d2
        jbne mod_one_both_ramp
        loop 1,2,0
        .balignw 16,0x4e71
mod_one_both_ramp:
        loop 1,2,1

| The end: the phase, and the last output for the feedback.
shifted_done:
        lsr.l #8,%d7
operator_done:
        movclr.l %acc1,%d2
        movea.l STATE(%sp),%a4
        move.l %d7,PHASE(%a4)
        movea.l LAST_AT(%sp),%a4
        move.l %d6,(%a4)
        movem.l SAVED(%sp),%d2-%d7/%a2-%a6
        lea FRAME(%sp),%sp
        rts
        .size fm_op_mod_one,.-fm_op_mod_one

        .balignw 16,0x4e71
        .globl fm_op_fb_two
        .type fm_op_fb_two,@function
fm_op_fb_two:
        operator_begin FAST_40001950
        feedback_begin
        waves_begin
        movea.l %d3,%a1
        movea.l %d6,%a2
        movea.l WAVES(%sp),%a6
        move.l %d4,%d6
        or.l %d2,%d6
        jbeq two_plain
        tst.l %d2
        jbne fb_two_ramp
        loop 2,3,0
        .balignw 16,0x4e71
fb_two_ramp:
        loop 2,3,1
        .balignw 16,0x4e71
two_plain:
        loop 2,0,0
        .size fm_op_fb_two,.-fm_op_fb_two

        .balignw 16,0x4e71
        .globl fm_op_mod_two
        .type fm_op_mod_two,@function
fm_op_mod_two:
        operator_begin FAST_40001410
        inputs_begin
        waves_begin
        move.l %a6,%d5
        or.l sG2(%sp),%d5
        jbne mod_two_both
        movea.l WAVES(%sp),%a6
        move.l %d4,%d5
        or.l %d2,%d5
        jbeq mod_two_plain
        movea.l %d3,%a2
        move.l %d6,%d5
        tst.l %d2
        jbne mod_two_ramp
        loop 2,1,0
mod_two_plain:
        movea.l %d3,%a1
        movea.l %d6,%a2
        moveq #15,%d5
        jbra two_plain
        .balignw 16,0x4e71
mod_two_ramp:
        loop 2,1,1
        .balignw 16,0x4e71
mod_two_both:
        move.l %d6,%d5
        or.l sG2(%sp),%d2
        jbne mod_two_both_ramp
        loop 2,2,0
        .balignw 16,0x4e71
mod_two_both_ramp:
        loop 2,2,1
        .size fm_op_mod_two,.-fm_op_mod_two

| void fm_op_out(u32 track, s32 mix): the engine's mixer (MIX fades from bus x to
| bus y) and its output stage (x2, saturated, to the track's words) in one loop.
        .set BUS,0x8000e8a0             | bindings.s: WS_SCRATCH
        .section .hot.10.fm_op_out,"ax",@progbits  | <syntakt/audio-hot.h>
        .balignw 16,0x4e71
        .globl fm_op_out
        .type fm_op_out,@function
fm_op_out:
        tst.b ECO_X2
        jbeq 1f
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr fm_core+0xf00
        jsr fm_core+0xd9c               | the track is its first word too
        addq.l #8,%sp
        rts
1:      lea -28(%sp),%sp
        movem.l %d2-%d5/%a2-%a4,(%sp)
        move.l 32(%sp),%d0
        move.l 36(%sp),%d5
        asr.l #2,%d5
        move.l %d0,%d1
        lsl.l #7,%d1
        lea 0x80003840,%a4
        adda.l %d1,%a4
        move.l #0x708,%d1
        muls.l %d1,%d0
        lea CONTEXTS,%a0
        adda.l %d0,%a0
        move.l 0x174(%a0),%d4
        move.l %d5,0x174(%a0)
        sub.l %d4,%d5
        asr.l #5,%d5
        move.l 0x160(%a0),%d0           | the algorithm: which outputs go to which bus
        jbpl 2f
        moveq #0,%d0
2:      moveq #7,%d1
        cmp.l %d0,%d1
        jbge 2f
        move.l %d1,%d0
2:      lea buses,%a0
        lsl.l #2,%d0
        adda.l %d0,%a0
        lea BUS+0x3f4,%a3
        moveq #0,%d0
        move.b (%a0)+,%d0
        lsl.l #8,%d0
        lea (%a3,%d0.l),%a1
        moveq #0,%d0
        move.b (%a0)+,%d0
        lsl.l #8,%d0
        lea (%a3,%d0.l),%a2
        moveq #0,%d0
        move.b (%a0)+,%d0
        lsl.l #8,%d0
        lea (%a3,%d0.l),%a0
        lea 0x300(%a3),%a3
        move.l #0x1fc00000,%d1
        sub.l %d4,%d1
        move.l (%a3)+,%d2
        moveq #16,%d0
        .balignw 16,0x4e71
3:      .rept 2
        mac.l %d1,%d2,(%a1)+,%d2,%acc0
        mac.l %d1,%d2,(%a2)+,%d2,%acc0
        mac.l %d4,%d2,(%a0)+,%d2,%acc0
        mac.l %d4,%d2,(%a3)+,%d2,%acc0
        add.l %d5,%d4
        sub.l %d5,%d1
        movclr.l %acc0,%d3
        add.l %d3,%d3
        sats.l %d3
        move.l %d3,(%a4)+
        .endr
        subq.l #1,%d0
        jbne 3b
        movem.l (%sp),%d2-%d5/%a2-%a4
        lea 28(%sp),%sp
        rts
        .size fm_op_out,.-fm_op_out
        .section .rodata,"a"
| Per algorithm, in 100h from BUS + 3f4h: bus x is the engine's output at 3 plus the
| first of these, bus y the second plus the third.
buses:  .byte 3,5,5,0, 3,5,5,0, 6,5,5,0, 3,5,5,0, 3,4,4,0, 3,5,5,0, 0,1,2,0, 2,1,1,0
        .text

| What the last block's DSP_PITCH ran with (audio.s): it writes the operators'
| increments, ratios and key scaling from the pitch and the parameters alone.
        .bss
        .balign 4
        .globl fm_held_pitch,fm_held
fm_held_pitch:
        .space 32                       | per track, its pitch
fm_held:
        .space 8                        | per track, 1: and no parameter has changed since
