| SPDX-License-Identifier: GPL-2.0-or-later
| 128-step editing prototype, OS 1.42 (docs/SEQ-128-STEPS-FEASIBILITY.md).
|
| A track of the pattern seq128_pattern whose seq128_len[t] is set counts
| 0..len-1 instead of 0..63. Each of its halves (steps 1..64 = half 0,
| 65..128 = half 1) lives in a whole pattern image: seq128_route[2t+h] names
| it (the live pattern, the shadow or the swap buffer; 0 = a stock track).
| The live pattern holds the half the UI shows (seq128_live_half[t]), so the
| stock editor edits it; main.c swaps the halves when the view changes bank.
| The sequencer is handed the image of the half it plays and step & 63.
|
| Sites, each over whole stock instructions (main.c lists the stock words):
|   sequencer   4008d178 advance, 4008cf78/4008cf8c/4008c27c trig
|               preparation, 4008d230 UI copy, 4008b7be the step the LEDs show
|   UI          400404ae PAGE, 400400aa PAGE+TRIG, 4003f324 / 4003f264 /
|               40036f92 the page LED loops, 400d30f0 / 400d317a the scale menu's length,
|               400d351a its PAGE steps, 400d3d66 its LENGTH text
|   stock image 400a7e1a track mirror, 40017870 lock lane update, 4001788a
|               compress, 400154c4 400161b2 4001a3f6 400b0c30 400b0e72
|               pattern encode, 40019e38 / 400aeea2 pattern decode
| The stock image (what the stock keeps and saves) only ever sees steps
| 1..64: the mirror is given the first half, a lane update of a swapped
| track is skipped, and an encode or a compress runs with every track
| swapped back (main.c, seq128_enter / seq128_leave).
.text
.balign 4
.globl seq128_advance,seq128_trig_a,seq128_trig_b,seq128_trig_c,seq128_ui_copy,seq128_shown
.globl seq128_page_key,seq128_page_trig,seq128_led_view,seq128_led_play,seq128_len_get_entry
.globl seq128_len_set_entry,seq128_mirror_entry,seq128_update_call,seq128_compress_call
.globl seq128_encode_call,seq128_decode_call,seq128_decode_pc,seq128_pick
.globl seq128_len_page_entry,seq128_len_text,seq128_led_live
.globl seq128_lock,seq128_unlock,seq128_code16,seq128_sync

| 4008d178: d1 = 21379h, a2 = pattern, a3 = track record, d2 = t,
| a4 = &step[t] (already advanced, new value also in a0's low byte),
| a5 = &loop[t] (already advanced, new value in d0's low byte).
| Stock: the length L is the track's (+3C9) when the pattern's byte +21379h
| is set, else the pattern's (+21374h); step[t] wraps when it reaches L;
| loop[t] wraps at the Page Loop's count (+458) if set, else at L, and its
| wrap goes on at 4008d1bc (clear, then the A:B counter); else 4008d1c6.
| A 128 track of seq128_pattern takes L = seq128_len[t].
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
        cmpi.l #12,%d2
        bcc.s 2f
        lea seq128_len,%a1
        moveq #0,%d4
        move.b (%a1,%d2.l),%d4
        beq.s 2f
        move.l %d4,%d7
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

| d1 = a step (0..255), d7 = t, a0 = a pattern. For a 128 track of
| seq128_pattern and a step below 128: a0 = the image of the step's half,
| d1 = step & 63. Otherwise nothing changes. Only d1 and a0 change.
seq128_pick:
        cmpa.l seq128_pattern,%a0
        bne.s 9f
        cmpi.l #12,%d7
        bcc.s 9f
        cmpi.l #128,%d1
        bcc.s 9f
        move.l %d0,-(%sp)
        move.l %d7,%d0
        lsl.l #3,%d0
        cmpi.l #64,%d1
        bcs.s 1f
        addq.l #4,%d0
1:      lea seq128_route,%a0
        move.l (%a0,%d0.l),%d0
        beq.s 7f
        movea.l %d0,%a0
        moveq #63,%d0
        and.l %d0,%d1
        move.l (%sp)+,%d0
        rts
7:      movea.l seq128_pattern,%a0
        move.l (%sp)+,%d0
9:      rts

| 4008cf78 / 4008cf8c: move.l d5,-(sp) / clr.l -(sp) / mvz.b (a6),d1 /
| move.l d1,-(sp); then the stock pushes a1 (kit), d0 (pattern), d6 (t) and
| calls. d0 is only pushed: the half's image goes in its place.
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
        bsr.w seq128_pick
        move.l %a0,%d0
        move.l %d1,12(%sp)
        movem.l (%sp),%d7/%a0
        addq.l #8,%sp
        rts

| 4008c27c: move.l d0,-(sp) / move.l a0,-(sp) / move.l 43bd8430,-(sp).
| d0 = the step (sign-extended byte), d2 = t, a0 = the kit. d0 is kept, and
| pushed as it is unless the step is of a second half.
seq128_trig_c:
        lea -24(%sp),%sp
        movem.l %d1/%d7/%a0,(%sp)       | 0 d1, 4 d7, 8 a0; 12 pattern, 16 kit, 20 step
        move.l 8(%sp),16(%sp)
        move.l %d0,20(%sp)
        moveq #0,%d1
        move.b %d0,%d1
        move.l %d2,%d7
        movea.l 0x43bd8430,%a0
        bsr.w seq128_pick
        move.l %a0,12(%sp)
        moveq #0,%d7
        move.b %d0,%d7
        cmp.l %d7,%d1
        beq.s 1f
        move.l %d1,20(%sp)              | a step of the second half: step & 63
1:      movem.l (%sp),%d1/%d7/%a0
        lea 12(%sp),%sp
        jmp 0x4008c286

| 4008d230: move.b (a6)+,(a1,d0.l) / movea.l d7,a1 / addq.l #1,d0 /
| move.b (a5)+,(a4)+. d0 = t, d4 = the playing pattern, a6 = &last[t],
| a5 = &step[t], a1 = the UI's last[] array. The UI gets step & 63, so live
| recording never writes past the 64-step arrays.
seq128_ui_copy:
        lea -12(%sp),%sp
        movem.l %d1/%d7/%a0,(%sp)
        move.l %d0,%d7
        movea.l %d4,%a0
        moveq #0,%d1
        move.b (%a6)+,%d1
        bsr.w seq128_pick
        move.b %d1,(%a1,%d0.l)
        movea.l %d4,%a0
        moveq #0,%d1
        move.b (%a5)+,%d1
        bsr.w seq128_pick
        move.b %d1,(%a4)+
        movem.l (%sp),%d1/%d7/%a0
        lea 12(%sp),%sp
        movea.l %d7,%a1
        addq.l #1,%d0
        jmp 0x4008d23a

| 4008b7be: lea 43bd8414,a0 / mvz.b 2(a0,d0.l),d0 / rts: last[t], t < 13,
| for the trig and page LEDs (UI task). d0-d1/a0-a1 are the caller's
| scratch. A 128 track gives step & 63; in grid recording (the flags at
| +353/+360 of seq128_grid, which 400c2f02 reads) a step of the half the UI
| does not show gives 127 instead (on no page, so no LED runs).
seq128_shown:
        lea 0x43bd8416,%a0
        moveq #0,%d1
        move.b (%a0,%d0.l),%d1
        movea.l 0x43bd8430,%a0
        cmpa.l seq128_pattern,%a0
        bne.s 9f
        cmpi.l #12,%d0
        bcc.s 9f
        lea seq128_len,%a0
        tst.b (%a0,%d0.l)
        beq.s 9f
        cmpi.l #128,%d1
        bcc.s 9f
        lea seq128_live_half,%a0
        move.b (%a0,%d0.l),%d0          | the half the UI shows
        cmpi.l #64,%d1
        bcs.s 1f
        subi.l #64,%d1
        tst.b %d0
        bne.s 9f
        bra.s 2f
1:      tst.b %d0
        beq.s 9f
2:      move.l seq128_grid,%d0          | the other half plays
        beq.s 9f
        movea.l %d0,%a0
        tst.b 353(%a0)
        beq.s 9f
        tst.b 360(%a0)
        beq.s 9f
        moveq #127,%d1
9:      move.l %d1,%d0
        rts

| 400404ae: move.l 128(a2),-(sp) / jsr 40020172 / addq.l #1,d0 / push it /
| move.l 128(a2),-(sp) / jsr 40022a10 (PAGE: the next page), then 400404c6.
seq128_page_key:
        move.l 128(%a2),-(%sp)
        jsr seq128_page_next
        addq.l #4,%sp
        tst.l %d0
        bne.s 1f
        move.l 128(%a2),-(%sp)
        jsr 0x40020172
        jmp 0x400404b8
1:      lea -12(%sp),%sp                | the three pushes the stock leaves
        jmp 0x400404c6

| 400400aa: cmp.l d2,d1 / ble.s 400400cc / move.l d2,-(sp) (PAGE+TRIG:
| d2 = the trig, d1 = the pages). Then 400400b0 pushes 128(a2) and sets the
| page; 400400ba goes on with the two pushes on the stack.
seq128_page_trig:
        move.l %d1,-(%sp)
        move.l %d2,-(%sp)
        move.l 128(%a2),-(%sp)
        jsr seq128_page_jump
        addq.l #8,%sp
        move.l (%sp)+,%d1
        tst.l %d0
        bne.s 2f
        cmp.l %d2,%d1
        ble.s 1f
        move.l %d2,-(%sp)
        jmp 0x400400b0
1:      jmp 0x400400cc
2:      subq.l #8,%sp
        jmp 0x400400ba

| 4003f324: moveq #3,d1 / clr.l d7 / and.l d1,d6, then the loop over the
| page LEDs 41..44 in grid recording: a2 = the view, d2 = the LED manager,
| d4 = the playing page (-1: stopped), d6 = the step (its two low bits blink
| the page). 120(a2) is the object whose flags say grid recording.
seq128_led_view:
        move.l 120(%a2),%d0
        move.l %d0,seq128_grid
        move.l %d6,-(%sp)
        move.l %d4,-(%sp)
        move.l %d2,-(%sp)
        move.l 128(%a2),-(%sp)
        jsr seq128_led_model
        lea 16(%sp),%sp
        move.l %d0,%d4
        moveq #3,%d1
        clr.l %d7
        and.l %d1,%d6
        jmp 0x4003f32a

| 4003f264: clr.l d3 / lea 4000828a,a2, then the page LED loop that shows
| the playing page (no grid recording): d3 = the track, d2 = the LED
| manager, d7 = the playing page (-1: stopped).
seq128_led_live:
        move.l %d7,-(%sp)
        move.l %d2,-(%sp)
        move.l %d3,-(%sp)
        jsr seq128_led_playing
        lea 12(%sp),%sp
        clr.l %d3
        lea 0x4000828a,%a2
        jmp 0x4003f26c

| 40036f92: clr.l d6 / lea 40008366,a4, then the other page LED loop:
| d6 = the track, d3 = the LED manager, d7 = the playing page (-1: none),
| d4 = the blink phase.
seq128_led_play:
        move.l %d7,-(%sp)
        move.l %d3,-(%sp)
        move.l %d6,-(%sp)
        jsr seq128_led_playing
        lea 12(%sp),%sp
        clr.l %d6
        lea 0x40008366,%a4
        jmp 0x40036f9a

| 400d30f0 (the scale menu's length, menu): a 128 track gives its length.
seq128_len_get_entry:
        move.l 4(%sp),-(%sp)
        jsr seq128_len_get
        addq.l #4,%sp
        tst.l %d0
        beq.s 1f
        rts
1:      lea -16(%sp),%sp
        movem.l %d2/%a2-%a4,(%sp)
        jmp 0x400d30f8

| 400d317a (menu, length): main.c keeps a length past 64 and hands the stock 64.
seq128_len_set_entry:
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr seq128_len_set
        addq.l #8,%sp
        move.l %d0,8(%sp)
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        jmp 0x400d3182

| 400d351a: add.l d2,d0 / tst.l d2 / ble.s 400d353a (the scale menu's PAGE:
| d0 = the length, d2 = the direction; the stock steps 16, 32, 48, 64 and
| wraps). With 128 on it steps 16..128; 400d3564 pushes d0 and sets it.
seq128_len_page_entry:
        move.l %d0,-(%sp)
        move.l %d2,-(%sp)
        move.l %d0,-(%sp)
        jsr seq128_len_page
        addq.l #8,%sp
        tst.l %d0
        beq.s 1f
        addq.l #4,%sp
        jmp 0x400d3564
1:      move.l (%sp)+,%d0
        add.l %d2,%d0
        tst.l %d2
        ble.s 2f
        jmp 0x400d3520
2:      jmp 0x400d353a

| 400d3d66: pea "%d/%d", then the stock draws length/total with the large
| font centred at x 18 (a2 = the text drawer, d2 = the bitmap; the length
| and the total are on the stack). With 128 on: length/128 in the small
| font, which fits seven characters.
seq128_len_text:
        move.l (%sp),-(%sp)
        jsr seq128_len_shown
        addq.l #4,%sp
        tst.l %d0
        bne.s 1f
        pea 0x40250cb8
        jmp 0x400d3d6c
1:      move.l #128,%d0
        move.l %d0,4(%sp)
        pea 0x40250cb8
        pea 0x2
        pea 0x17
        pea 0x12
        pea 0x443db230
        move.l %d2,-(%sp)
        jsr (%a2)
        lea 32(%sp),%sp
        jmp 0x400d3d86

| 400a7e1a (dst, track block, 0, step mask): the track mirror. A swapped
| track's block is replaced by the shadow's, which holds steps 1..64.
seq128_mirror_entry:
        move.l 8(%sp),-(%sp)
        jsr seq128_mirror_src
        addq.l #4,%sp
        move.l %d0,8(%sp)
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        jmp 0x400a7e22

| A `jsr abs.l` site whose callee may only see steps 1..64: \check, given
| argument \arg, says 0: call as is; 1: skip it, d0 = 1; 2: call it with
| every track swapped back to steps 1..64 (seq128_enter / seq128_leave).
.macro GUARD name,target,args,arg,check
\name:
        move.l 4+4*\arg(%sp),-(%sp)
        jsr \check
        addq.l #4,%sp
        tst.l %d0
        bne.s 1f
        jmp \target
1:      subq.l #1,%d0
        bne.s 2f
        moveq #1,%d0
        rts
2:      jsr seq128_enter
        .rept \args
        move.l 4*\args(%sp),-(%sp)
        .endr
        jsr \target
        lea 4*\args(%sp),%sp
        move.l %d0,-(%sp)
        jsr seq128_leave
        move.l (%sp)+,%d0
        rts
.endm

| 40017870: jsr 400a82f4 (dst, matrix, 0, slot, track), one lane of the
| image. The check takes the track and the matrix.
seq128_update_call:
        move.l 8(%sp),-(%sp)            | matrix
        move.l 24(%sp),-(%sp)           | track
        jsr seq128_update_check
        addq.l #8,%sp
        tst.l %d0
        bne.s 1f
        jmp 0x400a82f4
1:      subq.l #1,%d0
        bne.s 2f
        moveq #1,%d0
        rts
2:      jsr seq128_enter
        .rept 5
        move.l 20(%sp),-(%sp)
        .endr
        jsr 0x400a82f4
        lea 20(%sp),%sp
        move.l %d0,-(%sp)
        jsr seq128_leave
        move.l (%sp)+,%d0
        rts

| 4001788a: jsr 400a8192 (dst, matrix, flags): the whole matrix.
GUARD seq128_compress_call,0x400a8192,3,1,seq128_matrix_check
| 400154c4 400161b2 4001a3f6 400b0c30 400b0e72: jsr 400a8264 (dst,
| pattern, flags): the whole pattern.
GUARD seq128_encode_call,0x400a8264,3,1,seq128_pattern_check
| 40019e38: jsr 400a80c0 (pattern, src, flags): the image replaces the
| live pattern, so its tracks go back to steps 1..64 first (the check
| swaps them and gives 0).
GUARD seq128_decode_call,0x400a80c0,3,0,seq128_decode_check
| 400aeea2: jsr pc@(400a80c0) / pea 23552(a2), the same call.
seq128_decode_pc:
        jsr seq128_decode_call
        pea 23552(%a2)
        jmp 0x400aeeaa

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
