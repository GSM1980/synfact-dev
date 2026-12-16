| SPDX-License-Identifier: GPL-2.0-or-later
| 128-step playback prototype, OS 1.42 (docs/SEQ-128-STEPS-FEASIBILITY.md).
|
| A track in seq128_mask, in the live pattern seq128_pattern, counts 0..127
| instead of 0..63: the stock advance compares its counters with
| seq128_length. Steps 64..127 are read from seq128_shadow, a whole copy of
| the pattern, as step - 64. The UI, the LEDs and live recording are given
| step - 64 too, so nothing reads or writes past the 64-step arrays.
|
| Six sites, each a `jmp abs.l` over whole stock instructions:
|   4008d178  the step advance's two compares (to 4008d1bc or 4008d1c6)
|   4008cf78  the trig preparation's pushes (4008b8fa), back 4008cf80
|   4008cf8c  the same for 4008bd64, back 4008cf94
|   4008c27c  the mid-pattern trig's pushes, back 4008c286
|   4008d230  the UI copy of last[t] and step[t], back 4008d23a
|   4008b7be  the accessor of the step the LEDs show (returns)
| Playhead uses the last five: the prototype goes in only over stock bytes.
.text
.balign 4
.globl seq128_advance,seq128_trig_a,seq128_trig_b,seq128_trig_c,seq128_ui_copy,seq128_shown
.globl seq128_lock,seq128_unlock,seq128_code16,seq128_sync

| 4008d178: d1 = 21379h, a2 = pattern, a3 = track record, d2 = t,
| a4 = &step[t] (already advanced, new value also in a0's low byte),
| a5 = &loop[t] (already advanced, new value in d0's low byte).
| Stock: the length L is the track's (+3C9) when the pattern's byte +21379h
| is set, else the pattern's (+21374h); step[t] wraps when it reaches L;
| loop[t] wraps at the Page Loop's count (+458) if set, else at L, and its
| wrap goes on at 4008d1bc (clear, then the A:B counter); else 4008d1c6.
| Scratch as stock: d0, d1, d4, d7, a1.
seq128_advance:
        move.b (%a2,%d1.l),%d1
        bne.s 1f
        movea.l #0x21374,%a1
        mvs.w (%a2,%a1.l),%d7
        bra.s 2f
1:      mvs.w 969(%a3),%d7
        cmpa.l seq128_pattern,%a2
        bne.s 2f
        move.l seq128_mask,%d4
        btst %d2,%d4
        beq.s 2f
        move.l seq128_length,%d7
2:      move.w %a0,%d4
        mvz.b %d4,%d4
        cmp.l %d4,%d7
        bgt.s 3f
        clr.b (%a4)
3:      move.l %d7,%d4                  | L
        mvz.b 1112(%a3),%d7
        beq.s 4f
        move.l %d7,%d1
        bra.s 5f
4:      move.l %d4,%d1
5:      mvz.b %d0,%d0
        cmp.l %d0,%d1
        bgt.s 6f
        jmp 0x4008d1bc
6:      jmp 0x4008d1c6

| d1 = a step (0..255), d7 = t, a0 = the pattern -> if t's step is in the
| second half: d1 = step - 64, Z clear; else Z set. Only d1 and the flags
| change.
seq128_half:
        cmpa.l seq128_pattern,%a0
        bne.s 1f
        move.l %d0,-(%sp)
        move.l seq128_mask,%d0
        btst %d7,%d0
        movem.l (%sp),%d0               | movem keeps the flags
        addq.l #4,%sp                   | so does addq to an address register
        beq.s 1f
        cmpi.l #64,%d1
        bcs.s 1f
        cmpi.l #128,%d1
        bcc.s 1f
        subi.l #64,%d1
        cmpi.l #-1,%d1                  | 0..63: never equal, so Z clear
        rts
1:      cmp.l %d1,%d1                   | Z set
        rts

| 4008cf78 / 4008cf8c: move.l d5,-(sp) / clr.l -(sp) / mvz.b (a6),d1 /
| move.l d1,-(sp); then the stock pushes a1 (kit), d0 (pattern), d6 (t) and
| calls. d0 is only pushed: a second-half step pushes the shadow in its place.
seq128_trig_a:
        bsr.s seq128_trig
        jmp 0x4008cf80
seq128_trig_b:
        bsr.s seq128_trig
        jmp 0x4008cf94
| Called with our return on the stack: leaves d5, 0, step under it.
seq128_trig:
        lea -12(%sp),%sp
        move.l 12(%sp),(%sp)            | the return, at the new top
        move.l %d5,12(%sp)
        clr.l 8(%sp)
        lea -8(%sp),%sp
        movem.l %d7/%a0,(%sp)           | 0 d7, 4 a0, 8 return, 12 step, 16 0, 20 d5
        move.l %d6,%d7
        movea.l %d0,%a0
        moveq #0,%d1
        move.b (%a6),%d1
        bsr.w seq128_half
        beq.s 1f
        move.l seq128_shadow,%d0
        addq.l #1,seq128_b_trigs
1:      move.l %d1,12(%sp)
        movem.l (%sp),%d7/%a0
        addq.l #8,%sp
        rts

| 4008c27c: move.l d0,-(sp) / move.l a0,-(sp) / move.l 43bd8430,-(sp).
| d0 = the step (sign-extended byte), d2 = t, a0 = the kit. d0 is kept.
seq128_trig_c:
        lea -24(%sp),%sp
        movem.l %d1/%d7/%a0,(%sp)       | 0 d1, 4 d7, 8 a0; 12 pattern, 16 kit, 20 step
        move.l 8(%sp),16(%sp)
        moveq #0,%d1
        move.b %d0,%d1
        move.l %d2,%d7
        movea.l 0x43bd8430,%a0
        bsr.w seq128_half
        beq.s 1f
        move.l %d1,20(%sp)
        move.l seq128_shadow,%d1
        move.l %d1,12(%sp)
        addq.l #1,seq128_b_trigs
        bra.s 2f
1:      move.l %d0,20(%sp)
        move.l %a0,12(%sp)
2:      movem.l (%sp),%d1/%d7/%a0
        lea 12(%sp),%sp
        jmp 0x4008c286

| 4008d230: move.b (a6)+,(a1,d0.l) / movea.l d7,a1 / addq.l #1,d0 /
| move.b (a5)+,(a4)+. d0 = t, d4 = the playing pattern, a6 = &last[t],
| a5 = &step[t], a1 = the UI's last[] array.
seq128_ui_copy:
        lea -12(%sp),%sp
        movem.l %d1/%d7/%a0,(%sp)
        move.l %d0,%d7
        movea.l %d4,%a0
        moveq #0,%d1
        move.b (%a6)+,%d1
        bsr.w seq128_half
        move.b %d1,(%a1,%d0.l)
        moveq #0,%d1
        move.b (%a5)+,%d1
        bsr.w seq128_half
        move.b %d1,(%a4)+
        movem.l (%sp),%d1/%d7/%a0
        lea 12(%sp),%sp
        movea.l %d7,%a1
        addq.l #1,%d0
        jmp 0x4008d23a

| 4008b7be: lea 43bd8414,a0 / mvz.b 2(a0,d0.l),d0 / rts: last[t], t < 13,
| for the trig LEDs (UI task). d0-d1/a0-a1 are the caller's scratch.
seq128_shown:
        lea 0x43bd8416,%a0
        moveq #0,%d1
        move.b (%a0,%d0.l),%d1
        move.l %d7,-(%sp)
        move.l %d0,%d7
        movea.l 0x43bd8430,%a0
        bsr.w seq128_half
        move.l (%sp)+,%d7
        move.l %d1,%d0
        rts

| IRQ exclusion and one code halfword write (as Playhead).
seq128_lock:
        moveq #0,%d0
        move.w %sr,%d0
        move.w #0x2700,%sr
        rts
seq128_unlock:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
seq128_code16:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        move.w %d0,(%a0)
        move.l %a0,%d0
        andi.l #-16,%d0
        movea.l %d0,%a0
        cpushl %dc,(%a0)
        rts
seq128_sync:
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        rts

| The SETTINGS row's label (as System info's si_label).
.globl seq128_label
seq128_label:
        link %a6,#-4
        move.l %d2,-(%sp)
        move.l %a0,%d2
        jsr seq128_label_text
        pea -1(%a6)
        move.l %d0,-(%sp)
        move.l %d2,-(%sp)
        jsr 0x401bf31e
        lea 12(%sp),%sp
        move.l %d2,%d0
        move.l -8(%a6),%d2
        unlk %a6
        rts
