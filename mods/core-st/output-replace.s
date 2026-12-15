| SPDX-License-Identifier: GPL-2.0-or-later
| OS 1.42 final MAIN output replacement. Render-in clears the selection once
| per IRQ before subscribers run. A selected block keeps both FX sends, analog
| FX DAC words, control frame publication and all per-track USB work.
        .section .run,"ax"
        .globl core_main_output_replace,core_main_output_replace_cached
core_main_output_replace:
        clr.l core_smoother_cache
        bra.s .Lreplace
core_main_output_replace_cached:
        move.l 4(%sp),%d0
        move.l %d0,core_smoother_cache
.Lreplace:
        moveq #1,%d0
        move.l %d0,core_main_output_replacing
        rts

| Replay the displaced PEA and let the original indirect JSR execute when
| normal. The suppressed kernels add each gain step exactly 32 times. Commit
| the final gains with the same modulo-32-bit arithmetic for the next block.
        .macro OUTPUT_SUM name, bus, callsite, continuation, tracks
        .globl core_output_\name
core_output_\name:
        pea \bus
        tst.l core_main_output_replacing
        bne.s 1f
core_usbref_\name\()_call:
        jmp \callsite
1:      moveq #\tracks,%d0
        bsr.w advance_output_gains
core_usbref_\name\()_cont:
        jmp \continuation
        .endm

        OUTPUT_SUM direct_l,0x8000dfd0,0x4008fb26,0x4008fb28,10
        OUTPUT_SUM direct_r,0x8000dfd4,0x4008fb76,0x4008fb78,10
        OUTPUT_SUM adc_l,0x8000ded0,0x4008fb92,0x4008fb94,8
        OUTPUT_SUM adc_r,0x8000ded4,0x4008fbaa,0x4008fbac,8

advance_output_gains:
        movea.l 12(%sp),%a0
        movea.l 16(%sp),%a1
1:      move.l (%a1)+,%d1
        lsl.l #5,%d1
        add.l %d1,(%a0)+
        subq.l #1,%d0
        bne.s 1b
        rts

        .globl core_output_combine,core_output_scale_direct,core_output_dac_main
core_output_combine:
        tst.l core_main_output_replacing
        bne.s 1f
        pea -496(%a6)
        pea -504(%a6)
.Lur0:  jmp 0x4008fbb8
1: .Lur1:  lea 0x4008ef42,%a3           | later scaling of the analog FX bus
.Lur2:  jmp 0x4008fbec
core_output_scale_direct:
        pea 0x8000dfd0
        tst.l core_main_output_replacing
        bne.s 1f
.Lur3:  jmp 0x4008fc66
1: .Lur4:  jmp 0x4008fc68
core_output_dac_main:
        tst.l core_main_output_replacing
        bne.s 1f
.Lur9:  jmp 0x400955f8                | displaced call, same return frame
1:      lea 20(%sp),%sp              | return PC and four native arguments
.Lur5:  jmp 0x4008fde2

| The per-track USB PCM can also feed the next native input block. Keep
| generating every channel, using the exact constant-gain form when possible.
        .globl core_output_stems
core_output_stems:
.Lur6:  move.l #0x4008ff34,%d4
        tst.l core_main_output_replacing
        beq.s 1f
        move.l #core_output_stem_constant,%d4
1: .Lur7:  jmp 0x4008fe0e

        .macro STEM_GROUP
        msac.l %d2,%d1,(%a0)+,%d2,%acc0
        msac.l %d2,%d1,(%a0)+,%d2,%acc1
        msac.l %d2,%d1,(%a0)+,%d2,%acc2
        msac.l %d2,%d1,(%a0)+,%d2,%acc3
        movclr.l %acc0,%d3
        move.l %d3,(%a2)+
        movclr.l %acc1,%d3
        move.l %d3,(%a2)+
        movclr.l %acc2,%d3
        move.l %d3,(%a2)+
        movclr.l %acc3,%d3
        move.l %d3,(%a2)+
        .endm

        .globl core_output_stem_constant
core_output_stem_constant:
        move.l 8(%sp),%d1
        move.l 12(%sp),%d0
        sub.l %d1,%d0
        asr.l #5,%d0
        bne.w 3f                      | native arithmetic, including wrap
        lea -12(%sp),%sp
        movem.l %d2-%d3/%a2,(%sp)
        movea.l 16(%sp),%a0
        movea.l %a0,%a2
        move.l (%a0)+,%d2
        tst.l %d1
        beq.s 2f
        moveq #8,%d0
1:      STEM_GROUP
        subq.l #1,%d0
        bne.s 1b
        bra.s 4f
2:      | The first quartet consumes and clears the incoming accumulators.
        | The second establishes the stock MACSR flags for an all-zero group.
        STEM_GROUP
        STEM_GROUP
        moveq #0,%d0
        move.l %d0,%d1
        move.l %d0,%d2
        move.l %d0,%d3
        movea.l %d0,%a0
        movea.l %d0,%a1
        movem.l %d0-%d3/%a0-%a1,(%a2)
        movem.l %d0-%d3/%a0-%a1,24(%a2)
        movem.l %d0-%d3/%a0-%a1,48(%a2)
        movem.l %d0-%d3/%a0-%a1,72(%a2)
        bra.s 4f
3: .Lur8:  jmp 0x4008ff34
4:      movem.l (%sp),%d2-%d3/%a2
        lea 12(%sp),%sp
        rts

| Keep the entire parameter filter, including live lock/LFO writes. Four
| native pairs per branch give a shorter path with the exact EMAC sequence.
        .macro SMOOTH_PAIR
        mac.w %d6u,%d0u,(%a1),%d4,%acc0
        mac.l %d5,%d4,%acc0
        move.l %d1,(%a2)+
        mac.w %d6u,%d0l,4(%a1),%d0,%acc1
        mac.l %d5,%d0,(%a0)+,%d0,%acc1
        movclr.l %acc0,%d1
        move.l %d1,(%a1)+
        movclr.l %acc1,%d4
        move.l %d4,(%a1)+
        add.l %d2,%d4
        swap %d4
        add.l %d2,%d1
        move.w %d4,%d1
        .endm

        .globl core_output_smooth,core_output_smooth_unrolled
core_output_smooth:
        tst.l core_main_output_replacing
        bne.s .Lchoose_smoother
.Lur10:  jmp 0x400979ca
.Lchoose_smoother:
        move.l core_smoother_cache,%d0
        beq.s core_output_smooth_unrolled
        move.l %macsr,%d1
        and.l #0xf0,%d1
        cmp.l #0x20,%d1
        beq.w .Ladaptive

        .macro SMOOTH_ENTER
        lea -28(%sp),%sp
        movem.l %d2-%d6/%a2-%a3,(%sp)
        movea.l 32(%sp),%a3
        move.l #0x7c290000,%d5
        movea.l %a3,%a0
        move.l #0x03d70000,%d6
        lea 0x8000e9b0,%a1
        lea 0x80006348,%a2
        move.l #0x8000,%d2
        move.l -(%a2),%d1
        move.l (%a0)+,%d0
        .endm
core_output_smooth_unrolled:
        SMOOTH_ENTER
        moveq #117,%d3
1:      .rept 4
        SMOOTH_PAIR
        .endr
        subq.l #1,%d3
        bne.w 1b
        SMOOTH_PAIR
.Lur11:  jmp 0x40097a28               | final packed pair and native overrides

| Observe one 16-pair group per block. Certify it only if the real EMAC
| left its state unchanged and produced the packed targets. A hit checks
| both inputs byte for byte. Two misses end checks for this IRQ. First and
| last pairs run natively to preserve the EMAC boundary and native tail.
        .equ SMOOTH_GROUPS,29
        .equ SMOOTH_GROUP_BYTES,196    | certified + 16 targets + 32 states
        .equ SMOOTH_PROBE,12           | private stack, above saved d7/a4-a5
        .equ SMOOTH_MISSES,16
.Ladaptive:
        SMOOTH_ENTER
        lea -20(%sp),%sp
        movem.l %d7/%a4-%a5,(%sp)
        movea.l core_smoother_cache,%a4
        move.l (%a4),%d3
        bne.s .Lprobe_index
        moveq #SMOOTH_GROUPS,%d3
.Lprobe_index:
        move.l %d3,SMOOTH_PROBE(%sp)
        subq.l #1,%d3
        move.l %d3,(%a4)+
        moveq #2,%d3
        move.l %d3,SMOOTH_MISSES(%sp)
        moveq #SMOOTH_GROUPS,%d7
        SMOOTH_PAIR

.Lgroup:
        tst.l SMOOTH_MISSES(%sp)
        beq.w .Lgroup_native
        tst.l (%a4)
        beq.w .Lgroup_uncertified
        cmp.l 4(%a4),%d0
        bne.w .Lgroup_miss
        lea 8(%a4),%a5
        .set disp,0
        .rept 15
        move.l disp(%a0),%d4
        cmp.l (%a5)+,%d4
        bne.w .Lgroup_miss
        .set disp,disp+4
        .endr
        .set disp,0
        .rept 32
        move.l disp(%a1),%d4
        cmp.l (%a5)+,%d4
        bne.w .Lgroup_miss
        .set disp,disp+4
        .endr
        move.l %d1,(%a2)+
        move.l %d0,(%a2)+
        movem.l (%a0),%d0/%d2-%d6/%a5
        movem.l %d0/%d2-%d6/%a5,(%a2)
        movem.l 28(%a0),%d0/%d2-%d6/%a5
        movem.l %d0/%d2-%d6/%a5,28(%a2)
        lea 56(%a2),%a2
        move.l 56(%a0),%d1           | last output carries into the next group
        move.l 60(%a0),%d0
        lea 64(%a0),%a0
        lea 128(%a1),%a1
        move.l #0x8000,%d2
        move.l #0x7c290000,%d5
        move.l #0x03d70000,%d6
        bra.w .Lnext_group

.Lgroup_miss:
        clr.l (%a4)
        move.l SMOOTH_MISSES(%sp),%d3
        subq.l #1,%d3
        move.l %d3,SMOOTH_MISSES(%sp)
        bra.s .Lgroup_native
.Lgroup_uncertified:
        cmp.l SMOOTH_PROBE(%sp),%d7
        beq.w .Lprobe_group
.Lgroup_native:
        moveq #4,%d3
.Lnative4:
        .rept 4
        SMOOTH_PAIR
        .endr
        subq.l #1,%d3
        bne.w .Lnative4
        tst.l %d7                        | negative while probing
        bmi.w .Lverify_probe
.Lnext_group:
        lea SMOOTH_GROUP_BYTES(%a4),%a4
        subq.l #1,%d7
        bne.w .Lgroup
        .rept 4
        SMOOTH_PAIR
        .endr
        movem.l (%sp),%d7/%a4-%a5
        lea 20(%sp),%sp
.Lur12:  jmp 0x40097a28

.Lprobe_group:
        move.l %d0,4(%a4)
        lea 8(%a4),%a5
        .set disp,0
        .rept 15
        move.l disp(%a0),(%a5)+
        .set disp,disp+4
        .endr
        .set disp,0
        .rept 32
        move.l disp(%a1),(%a5)+
        .set disp,disp+4
        .endr
        neg.l %d7
        bra.w .Lgroup_native
.Lverify_probe:
        neg.l %d7
        lea 4(%a4),%a5
        .set disp,-60
        .rept 15
        move.l disp(%a2),%d4
        cmp.l (%a5)+,%d4
        bne.w .Lnext_group
        .set disp,disp+4
        .endr
        cmp.l (%a5)+,%d1
        bne.w .Lnext_group
        .set disp,-128
        .rept 32
        move.l disp(%a1),%d4
        cmp.l (%a5)+,%d4
        bne.w .Lnext_group
        .set disp,disp+4
        .endr
        moveq #1,%d3
        move.l %d3,(%a4)
        bra.w .Lnext_group

        .section .bss
        .balign 4
        .globl core_main_output_replacing
core_main_output_replacing:
        .skip 4
core_smoother_cache:
        .skip 4

| Operands that name the audio blocks the USB SRAM lender copies (usb-sram.c).
        .section .rodata,"a"
        .globl core_usb_refs_output_replace
        .align 2
core_usb_refs_output_replace:
        .long core_usbref_adc_r_call+2,core_usbref_adc_r_cont+2,core_usbref_adc_l_call+2,core_usbref_adc_l_cont+2
        .long core_usbref_direct_r_call+2,core_usbref_direct_r_cont+2,core_usbref_direct_l_call+2,core_usbref_direct_l_cont+2
        .long .Lur0+2,.Lur1+2,.Lur2+2,.Lur3+2
        .long .Lur4+2,.Lur5+2,.Lur6+2,.Lur7+2
        .long .Lur8+2,.Lur9+2,.Lur10+2,.Lur11+2
        .long .Lur12+2
        .long 0
