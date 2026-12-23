| SPDX-License-Identifier: GPL-2.0-or-later
| SP WAVETBL's oscillator loop on the AUDIO CPU: the samples of engine.c's
| render(), word for word, for the blocks that stay between the same two waves.
|
| u32 wt_osc_run(s32 *acc, const struct wt_run *r), 32 frames, the phase back.
| The machines run with the EMAC in fractional mode. A sample between a and b at
| f/32768 is a + floor((b - a) f / 32768) = floor((b f - a (f - 32768)) / 32768),
| two products of 16 bits whose sum has it in its upper half: f - 32768 is f with
| bit 15 set. The same gives the way between the two waves. Then
| acc += sample x gain, in whole numbers.
| d1 gain, d4 the index's shift, d5 the fraction's, d7 phase, a1 its step, a2 and
| a3 the waves, a5 the gain's step, a6 80000000h; a4 the way between the waves:
| still, x in the upper half and x - 32768 in the lower; moving, x << 17.
        .set MASK,0
        .set STEP,4
        .set END,8
        .set SAVED,12
        .set FRAME,56

| Both products of a wave's pair of samples (d3), the fraction in d6 and d0.
        .macro pair acc
        mac.w %d6u,%d3l,\acc
        msac.w %d0u,%d3u,\acc
        .endm
        .macro frame T,R
        .if \R
        adda.l STEP(%sp),%a4
        .endif
        add.l %a1,%d7
        add.l %a5,%d1
        move.l %d7,%d2
        lsr.l %d4,%d2
        move.l %d7,%d6
        lsl.l %d5,%d6
        lsr.l #1,%d6
        move.l %d6,%d0
        add.l %a6,%d0
        cmp.l (%sp),%d2
        jbeq .Lwrap\@
        move.l (%a2,%d2.l*2),%d3
        pair %acc0
        .if \T == 2
        move.l (%a3,%d2.l*2),%d3
        pair %acc1
        .endif
.Lback\@:
        movclr.l %acc0,%d2
        .if \T == 2
        movclr.l %acc1,%d3
        .if \R
        move.l %a4,%d6
        lsr.l #1,%d6
        move.l %d6,%d0
        add.l %a6,%d0
        mac.w %d6u,%d3u,%acc0
        msac.w %d0u,%d2u,%acc0
        .else
        mac.w %a4u,%d3u,%acc0
        msac.w %a4l,%d2u,%acc0
        .endif
        movclr.l %acc0,%d2
        .endif
        swap %d2
        muls.w %d1,%d2
        add.l (%a0),%d2
        move.l %d2,(%a0)+
        .subsection 1                   | the wave's last sample: the next is its first
.Lwrap\@:
        move.w (%a2,%d2.l*2),%d3
        swap %d3
        move.w (%a2),%d3
        pair %acc0
        .if \T == 2
        move.w (%a3,%d2.l*2),%d3
        swap %d3
        move.w (%a3),%d3
        pair %acc1
        .endif
        jbra .Lback\@
        .previous
        .endm
        .macro run T,R
        .balignw 16,0x4e71
1:      frame \T,\R
        frame \T,\R
        cmpa.l END(%sp),%a0
        jbne 1b
        .endm
        .section .hot.44.wt_osc_run,"ax",@progbits  | <syntakt/audio-hot.h>
        .balignw 16,0x4e71
        .globl wt_osc_run
        .type wt_osc_run,@function
wt_osc_run:
        lea -FRAME(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,SAVED(%sp)
        movea.l FRAME+4(%sp),%a0
        movea.l FRAME+8(%sp),%a6
        lea 128(%a0),%a1
        move.l %a1,END(%sp)
        movem.l 36(%a6),%d0/%d2/%d3
        move.l %d0,(%sp)
        move.l %d2,STEP(%sp)
        movem.l (%a6),%d1/%d4-%d5/%d7/%a1-%a5
        movea.l #0x80000000,%a6
        tst.l %d3
        jbmi 3f
        jbeq 1f
        run 2,0
        jbra 9f
1:      run 1,0
        jbra 9f
3:      run 2,1
9:      move.l %d7,%d0
        movem.l SAVED(%sp),%d2-%d7/%a2-%a6
        lea FRAME(%sp),%sp
        rts
        .size wt_osc_run,.-wt_osc_run
