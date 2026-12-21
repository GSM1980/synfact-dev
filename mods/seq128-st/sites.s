| SPDX-License-Identifier: GPL-2.0-or-later
| 128 steps (seq128-st), OS 1.42 (README.md; docs/SEQ-128-STEPS-FEASIBILITY.md).
|
| A track of the pattern st_steps_pattern whose st_steps_len[t] is set counts
| 0..len-1 instead of 0..63. Each of its halves (steps 1..64 = half 0,
| 65..128 = half 1) lives in a whole pattern image: seq128_route[2t+h] names
| it (the live pattern, the shadow or the swap buffer; 0 = a stock track).
| The live pattern holds the half the UI shows (seq128_live_half[t]), so the
| stock editor edits it; main.c swaps the halves when the view changes bank.
| The sequencer is handed the image of the half it plays and step & 63: the
| step service (seqstep-st, mods/seqstep-st/seq-direction.s) owns the five
| sites where the step is used, shared with Playhead; it plays the track's
| order over its length, then calls seq128_pick for the half.
|
| Sites, each over whole stock instructions (main.c lists the stock words):
|   sequencer   4008d178 advance, 4008d564 the master counter's wrap, 4008d2c6
|               the cycle a pattern change waits for (the step service:
|               4008cf78/4008cf8c/4008c27c trig preparation, 4008d230 UI copy,
|               4008b7be the LEDs' step)
|   UI          400404ae PAGE, 400400aa PAGE+TRIG, 4003f324 / 40036f92 the
|               page LED loops, 400d30f0 / 400d317a the scale menu's length,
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
.globl seq128_advance,seq128_shown,seq128_master_len,seq128_cycle_len
.globl seq128_page_key,seq128_page_trig,seq128_led_view,seq128_led_play,seq128_len_get_entry
.globl seq128_len_set_entry,seq128_mirror_entry,seq128_update_call,seq128_compress_call,seq128_keep
.globl seq128_encode_call,seq128_decode_call,seq128_decode_pc,seq128_pick,seq128_project_call,seq128_load_call
.globl seq128_len_page_entry,seq128_len_text,seq128_powerdown_stub
.globl seq128_lock,seq128_unlock,seq128_code16,seq128_sync
.globl seq128_native_a,seq128_native_b,seq128_loop_bound,seq128_capture_entry,seq128_has_entry,seq128_loop_map
.globl seq128_mask_call,seq128_view_pages,seq128_view_end
.globl seq128_rec_now,seq128_rec_next,seq128_rec_take,seq128_rec_get,seq128_live_obj

| 4008d178: d1 = 21379h, a2 = pattern, a3 = track record, d2 = t,
| a4 = &step[t] (already advanced, new value also in a0's low byte),
| a5 = &loop[t] (already advanced, new value in d0's low byte).
| Stock: the length L is the track's (+3C9) when the pattern's byte +21379h
| is set, else the pattern's (+21374h); step[t] wraps when it reaches L;
| loop[t] wraps at the Page Loop's count (+458) if set, else at L, and its
| wrap goes on at 4008d1bc (clear, then the A:B counter); else 4008d1c6.
| A 128 track of st_steps_pattern takes L = st_steps_len[t], and loop[t]
| wraps at its own Page Loop's count (seq128_loop_n[t], main.c) if set.
| Scratch as stock: d0, d1, d4, d7, a1 (a1 = 0 for a track of 64 or less,
| &seq128_loop_n for a 128 track; suba/lea keep the flags).
seq128_advance:
        move.b (%a2,%d1.l),%d1
        bne.s 1f
        movea.l #0x21374,%a1            | pattern mode: the pattern's length
        mvs.w (%a2,%a1.l),%d7
        bra.s 12f
1:      mvs.w 969(%a3),%d7
12:     suba.l %a1,%a1
        cmpa.l st_steps_pattern,%a2
        bne.s 2f
        cmpi.l #13,%d2
        bcc.s 2f
        lea st_steps_len,%a1
        moveq #0,%d4
        move.b (%a1,%d2.l),%d4
        bne.s 8f
        suba.l %a1,%a1
        bra.s 2f
8:      move.l %d4,%d7
        lea seq128_loop_n,%a1
2:      move.w %a0,%d4
        mvz.b %d4,%d4
        cmp.l %d4,%d7
        bgt.s 3f
        clr.b (%a4)
3:      move.l %d7,%d4                  | L
        move.l %a1,%d1
        beq.s 10f
        mvz.b (%a1,%d2.l),%d7           | a 128 track: its own loop
        bra.s 11f
10:     mvz.b 1112(%a3),%d7
11:     beq.s 4f
        move.l %d7,%d1
        bra.s 5f
4:      move.l %d4,%d1
5:      mvz.b %d0,%d0
        cmp.l %d0,%d1
        bgt.s 6f
        jmp 0x4008d1bc
6:      jmp 0x4008d1c6

| 4008d564: movel #21374h,d0 / moveq #1,d5 / movew (a2,d0.l),d0 / mvsw d0,d2:
| the master counter wraps at the pattern's length. The playing pattern in
| pattern mode past 64 wraps at seq128_plen. d0 = the length, d5 = 1; on to
| 4008d570.
seq128_master_len:
        moveq #1,%d5
        cmpa.l st_steps_pattern,%a2
        bne.s 1f
        moveq #0,%d0
        move.b seq128_plen,%d0
        bne.s 2f
1:      move.l #0x21374,%d0
        move.w (%a2,%d0.l),%d0
2:      jmp 0x4008d570

| 4008d2c6: movel #21374h,d0 / mvsw (a2,d0.l),d2: in pattern mode with no
| song length, a pattern change waits for the end of the pattern's length;
| seq128_plen for the playing pattern past 64. d2 = it; on to 4008d2d0.
seq128_cycle_len:
        cmpa.l st_steps_pattern,%a2
        bne.s 1f
        moveq #0,%d2
        move.b seq128_plen,%d2
        bne.s 2f
1:      move.l #0x21374,%d0
        mvs.w (%a2,%d0.l),%d2
2:      jmp 0x4008d2d0

| d1 = a step (0..255), d7 = t, a0 = a pattern. For a 128 track of
| st_steps_pattern and a step below 128: a0 = the image of the step's half,
| d1 = step & 63. Otherwise nothing changes. Only d1 and a0 change.
seq128_pick:
        cmpa.l st_steps_pattern,%a0
        bne.s 9f
        cmpi.l #13,%d7
        bcc.s 9f
        cmpi.l #128,%d1
        bcc.s 9f
        move.l %d0,-(%sp)
        move.l %d7,%d0
        bsr.w seq128_loop_map           | its Page Loop (none for a stock track)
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
7:      movea.l st_steps_pattern,%a0
        move.l (%sp)+,%d0
9:      rts

| The step service's st_steps_shown (seq-direction.h): d0 = t, d1 = the step
| track t plays, in its order -> d0 = the step the trig and page LEDs show
| (UI task); d1/a0/a1 scratch. A 128 track gives step & 63; in grid recording (the flags at
| +353/+360 of seq128_grid, which 400c2f02 reads; before the UI has shown
| its object, 443dabfc, where 400c2f12 keeps the last reading) a step of
| the half the UI does not show gives 127 instead (on no page, so no LED
| runs).
seq128_shown:
        movea.l 0x43bd8430,%a0
        cmpa.l st_steps_pattern,%a0
        bne.s 9f
        cmpi.l #13,%d0
        bcc.s 9f
        lea st_steps_len,%a0
        tst.b (%a0,%d0.l)
        beq.s 9f
        cmpi.l #128,%d1
        bcc.s 9f
        bsr.w seq128_loop_map           | the step its Page Loop plays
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
        bne.s 3f
        tst.b 0x443dabfc
        beq.s 9f
        moveq #127,%d1
        bra.s 9f
3:      movea.l %d0,%a0
        tst.b 353(%a0)
        beq.s 9f
        tst.b 360(%a0)
        beq.s 9f
        moveq #127,%d1
9:      move.l %d1,%d0
        rts

| 400bd3fa: move.l #f0f0f0f0,d1 in the power-off handler (400bcf7a), after
| the stock's state image and the other copy's invalidation, before the card
| stops. Interrupts are masked. The working copy goes out (main.c).
seq128_powerdown_stub:
        lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        jsr seq128_powerdown
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        move.l #0xf0f0f0f0,%d1
        jmp 0x400bd400

| 400404ae: move.l 128(a2),-(sp) / jsr 40020172 / addq.l #1,d0 / push it /
| move.l 128(a2),-(sp) / jsr 40022a10 (PAGE: the next page), then 400404c6.
seq128_page_key:
        move.l 120(%a2),%d0             | the grid recording object
        move.l %d0,seq128_grid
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

| 40036f92: clr.l d6 / lea 40008366,a4, then the page LED loop that runs
| playing, with or without grid recording: d6 = the track, d3 = the LED
| manager, d7 = the playing page (-1: none), d4 = the blink phase.
seq128_led_play:
        move.l %d4,-(%sp)
        move.l %d7,-(%sp)
        move.l %d3,-(%sp)
        move.l %d6,-(%sp)
        jsr seq128_led_track
        lea 16(%sp),%sp
        move.l %d0,%d7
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
1:      move.l %a2,-(%sp)               | the stock's text drawer
        move.l 4(%sp),-(%sp)            | the length
        move.l %d2,-(%sp)               | the screen
        jsr seq128_len_draw
        lea 20(%sp),%sp                 | and the two the stock pushed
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
| image. The check takes the track and the matrix (0 the stock's call, 1
| done, 2 the stock's call with every track at steps 1..64, 3 refused);
| seq128_update_done may turn a full block into a lane the record keeps.
seq128_update_call:
        move.l 8(%sp),-(%sp)            | matrix
        move.l 24(%sp),-(%sp)           | track
        jsr seq128_update_check
        addq.l #8,%sp
        tst.l %d0
        bne.s 1f
        .rept 5
        move.l 20(%sp),-(%sp)
        .endr
        jsr 0x400a82f4
        lea 20(%sp),%sp
        bra.s 3f
1:      subq.l #1,%d0
        bne.s 2f
        moveq #1,%d0
        rts
2:      subq.l #1,%d0
        bne.s 4f
        jsr seq128_enter
        .rept 5
        move.l 20(%sp),-(%sp)
        .endr
        jsr 0x400a82f4
        lea 20(%sp),%sp
        move.l %d0,-(%sp)
        jsr seq128_leave
        move.l (%sp)+,%d0
3:      move.l 20(%sp),-(%sp)           | track
        move.l 20(%sp),-(%sp)           | slot
        move.l 16(%sp),-(%sp)           | matrix
        move.l %d0,-(%sp)
        jsr seq128_update_done
        lea 16(%sp),%sp
        rts
4:      moveq #0,%d0
        rts

| 400a81f4: in the stock compress, lane d2 of the block (slot d0, track
| d3): from lfo3_native_keep (state-st: 79, or 80 less the LFO3/ARP lanes)
| on, the lane is left to the record. d4 is loaded again before its use.
seq128_keep:
        move.l lfo3_native_keep,%d4
        cmp.l %d4,%d2
        bcc.s 1f
        jmp 0x400a81fa
1:      jmp 0x400a823c

| 4001788a: jsr 400a8192 (dst, matrix, flags): the whole matrix.
GUARD seq128_compress_call,0x400a8192,3,1,seq128_matrix_check
| 400154c4 400161b2 4001a3f6 400b0c30 400b0e72: jsr 400a8264 (dst,
| pattern, flags): the whole pattern.
GUARD seq128_encode_call,0x400a8264,3,1,seq128_pattern_check
| 400085c8, 40018292, 4001a794, 4006ef60, 4006efb2: jsr 400ae3b0 (container,
| project, ...), the whole project into its image: every save, the working
| one and a slot's, encodes the 128 patterns there (400a8264 by a pc-relative
| call, not the call sites above). It runs with every track at steps 1..64.
GUARD seq128_project_call,0x400ae3b0,5,0,seq128_project_check
| 400c1e28: jsr 400ae070 (project, container, ...): a load decodes the project
| from the container the slot was read into; the prints are taken first.
seq128_load_call:
        move.l 8(%sp),-(%sp)
        jsr seq128_load_seen
        addq.l #4,%sp
        jmp 0x400ae070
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

| d0 = t (0..12), d1 = a step (0..127) -> d1 = the step track t's Page Loop
| plays for it (seq128_loop_step, main.c); every other register kept. The
| step service's st_steps_loop (its UI copy), and seq128_pick/seq128_shown.
seq128_loop_map:
        lea -12(%sp),%sp
        movem.l %d0/%a0-%a1,(%sp)
        move.l %d1,-(%sp)
        move.l %d0,-(%sp)
        jsr seq128_loop_step
        addq.l #8,%sp
        move.l %d0,%d1
        movem.l (%sp),%d0/%a0-%a1
        lea 12(%sp),%sp
        rts

| d0 = a track's offset in a pattern image (499h * t), a2 = the image -> d0
| nonzero, flags ne, for a 128 track's image (the playing pattern or its
| track's other half: seq128_route); d0 = 0, eq, otherwise. Others kept.
native_long:
        move.l %a1,-(%sp)
        move.l %d1,-(%sp)
        moveq #0,%d1
1:      tst.l %d0
        beq.s 2f
        subi.l #0x499,%d0
        addq.l #1,%d1
        cmpi.l #13,%d1
        bcs.s 1b
        bra.s 8f
2:      lea st_steps_len,%a1
        tst.b (%a1,%d1.l)
        beq.s 8f
        lsl.l #3,%d1
        lea seq128_route,%a1
        cmpa.l (%a1,%d1.l),%a2
        beq.s 7f
        cmpa.l 4(%a1,%d1.l),%a2
        beq.s 7f
8:      moveq #0,%d0
        bra.s 9f
7:      moveq #1,%d0
9:      move.l (%sp)+,%d1
        movea.l (%sp)+,%a1
        tst.l %d0
        rts

| 4008b954 (trig preparation 4008b8fa: a2 = the image, a4 = 499h * t,
| a0 = a2 + a4, d3 = the step) and 4008bdbc (4008bd64: d4 = 499h * t): the
| stock remaps the step through the track's Page Loop table (+458h). A 128
| track's step is already its own loop's (seq128_pick): no stock remap.
| d0 is scratch there (the remap reloads it, 4008b966/4008bdce set it).
seq128_native_a:
        move.l %a4,%d0
        bsr.s native_long
        bne.s 1f
        move.b 1112(%a0),%d0
        beq.s 1f
        jmp 0x4008b95a
1:      jmp 0x4008b966
seq128_native_b:
        move.l %d4,%d0
        bsr.s native_long
        bne.s 1f
        move.b 1112(%a0),%d0
        beq.s 1f
        jmp 0x4008bdc2
1:      jmp 0x4008bdce

| 400400cc: subq.l #8,d2 / moveq #3,d0 / cmp.l d2,d0, then bcs 40040110
| (PAGE + TRIG 9..12 toggle the loop's pages 1..4). The bound is 7 while the
| edited pattern may go past 64 (seq128_loop_keys): TRIG 13..16, pages 5..8.
seq128_loop_bound:
        subq.l #8,%d2
        lea -12(%sp),%sp
        movem.l %d1/%a0-%a1,(%sp)
        jsr seq128_loop_keys
        movem.l (%sp),%d1/%a0-%a1
        lea 12(%sp),%sp
        cmp.l %d2,%d0
        jmp 0x400400d2

| 4002a43c, in a track's Page Loop setter 4002a422 (d4 = the pattern's mask,
| d0 = the track's block): addq.l #4,sp / tst.l d0 / beq.w 4002a4ce. The
| module keeps the mask for its 128 tracks (seq128_loop_capture), then the
| stock builds its own table as it does.
seq128_capture_entry:
        addq.l #4,%sp
        tst.l %d0
        bne.s 1f
        jmp 0x4002a4ce
1:      lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        move.l %d4,-(%sp)
        move.l %d0,-(%sp)
        jsr seq128_loop_capture
        addq.l #8,%sp
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        jmp 0x4002a444

| 4002a3a6, in 4002a382 (has a track a Page Loop; a0 = its block):
| tst.b 1112(a0) / sne d0, then neg.l d0 and the return. A 128 track of the
| playing pattern answers no (seq128_loop_native_off): the UI takes its step
| as the step service's UI copy gives it, already its loop's.
seq128_has_entry:
        move.l %a0,-(%sp)
        move.l %a0,-(%sp)
        jsr seq128_loop_native_off
        addq.l #4,%sp
        movea.l (%sp)+,%a0
        tst.l %d0
        bne.s 1f
        tst.b 1112(%a0)
        sne %d0
        jmp 0x4002a3ac
1:      moveq #0,%d0
        jmp 0x4002a3b2

| 400400e2, 40028834, 4003ef6a: jsr 4001635a (the pattern object's Page Loop
| mask, 4(sp) the object; d0 and a0 change). seq128_mask_get (main.c) gives a
| pattern with a 128 track its record's mask. d1, a1 kept, a0 = the object.
seq128_mask_call:
        move.l 4(%sp),-(%sp)
        jsr 0x4001635a
        addq.l #4,%sp
        lea -12(%sp),%sp
        movem.l %d1/%a0-%a1,(%sp)
        move.l %d0,-(%sp)
        move.l 20(%sp),-(%sp)
        jsr seq128_mask_get
        addq.l #8,%sp
        movem.l (%sp),%d1/%a0-%a1
        lea 12(%sp),%sp
        rts

| 4003eee2 (PAGE held, a track's trig LEDs: d3 = the track, d6 = its pages,
| -36(fp) the edited page, d7 the playing page, a5 the loop's playing page or
| -1), then clr.l d1 / lea 40008336,a4. The edited 128 track shows its 8
| pages and, on trigs 9..16, its 8-page loop (seq128_view8, main.c).
seq128_view_pages:
        lea -12(%sp),%sp
        movem.l %d0-%d1/%a0,(%sp)
        move.l %a5,-(%sp)
        move.l %d3,-(%sp)
        jsr seq128_view8
        addq.l #8,%sp
        tst.l %d0
        beq.s 1f
        moveq #0,%d6
        move.b %d0,%d6
        lsr.l #8,%d0
        moveq #0,%d1
        move.b %d0,%d1
        move.l %d1,-36(%fp)
        lsr.l #8,%d0
        moveq #0,%d7
        move.b %d0,%d7
        lsr.l #8,%d0
        extb.l %d0
        movea.l %d0,%a5
1:      movem.l (%sp),%d0-%d1/%a0
        lea 12(%sp),%sp
        clr.l %d1
        lea 0x40008336,%a4
        jmp 0x4003eeea

| 4003efdc: moveq #4,d0 / addq.l #1,a1 / cmp.l a1,d0, then bne 4003ef80 (the
| loop's pages on trigs 9..12) and trigs 13..16 at 4003efe4. A 128 track's
| view runs the loop to 8 and skips 13..16 (a5 as 4003eff4 leaves it).
seq128_view_end:
        addq.l #1,%a1
        moveq #4,%d0
        tst.b seq128_view_long
        beq.s 1f
        moveq #8,%d0
1:      cmp.l %a1,%d0
        beq.s 2f
        jmp 0x4003ef80
2:      tst.b seq128_view_long
        bne.s 3f
        jmp 0x4003efe4
3:      lea 0x40008220,%a5
        jmp 0x4003f00a

| 4008dbe2 and 4008dbf6, in 4008dae6 (a trig's record message: d3 = t,
| a3 = the UI's 444e3370, a5 = 444e337c, a0 = the track's pattern now or
| next): move.l #21388h,d0 / mvs.b (a3,d3.l),d7 (or 1(a5,d3.l), the next
| step) / move.l (a0,d0.l),d1. A 128 track of the playing pattern records
| its real step, 0..127 (the step service's st_steps_ui_real), if the UI's
| & 63 of it is the stock's. d0 is scratch after (4008dc06 sets it).
seq128_rec_now:
        move.l #0x21388,%d0
        mvs.b (%a3,%d3.l),%d7
        move.l (%a0,%d0.l),%d1
        moveq #0,%d0
        bsr.s rec_real
        jmp 0x4008dbf0
seq128_rec_next:
        move.l #0x21388,%d0
        mvs.b 1(%a5,%d3.l),%d7
        move.l (%a0,%d0.l),%d1
        moveq #16,%d0
        bsr.s rec_real
        jmp 0x4008dc04
rec_real:
        cmpa.l st_steps_pattern,%a0
        bne.s 9f
        cmpi.l #13,%d3
        bcc.s 9f
        move.l %a1,-(%sp)
        move.l %d2,-(%sp)
        lea st_steps_len,%a1
        tst.b (%a1,%d3.l)
        beq.s 8f
        lea st_steps_ui_real,%a1
        adda.l %d0,%a1
        moveq #0,%d0
        move.b (%a1,%d3.l),%d0
        move.l %d0,%d2
        andi.l #63,%d2
        cmp.l %d7,%d2
        bne.s 8f
        move.l %d0,%d7
8:      move.l (%sp)+,%d2
        movea.l (%sp)+,%a1
9:      rts

| 4001ecda, the live recorder 4001ecb6 (d4 = t, d2 = the message's step):
| move.l d2,d0 / not.l d0 / add.l d0,d0, then the stock's clamp to 0..63
| and 4001ecec (d1 = 63 there). seq128_rec_step (main.c) gives the step and
| loads its half first.
seq128_rec_take:
        lea -8(%sp),%sp
        movem.l %a0-%a1,(%sp)
        move.l %d2,-(%sp)
        move.l %d4,-(%sp)
        jsr seq128_rec_step
        addq.l #8,%sp
        move.l %d0,%d2
        movem.l (%sp),%a0-%a1
        lea 8(%sp),%sp
        moveq #63,%d1
        jmp 0x4001ecec

| 400c216c (the UI's step of a track, 8(sp) = t): move.l 8(sp),d0 /
| bge.s 400c2176 (else 400c2172). While recording live, the track's half
| first (seq128_rec_follow). d0, d1, a0 are the stock's scratch; a1 kept.
seq128_rec_get:
        move.l %a1,-(%sp)
        move.l 12(%sp),-(%sp)
        jsr seq128_rec_follow
        addq.l #4,%sp
        movea.l (%sp)+,%a1
        move.l 8(%sp),%d0
        bge.s 1f
        jmp 0x400c2172
1:      jmp 0x400c2176

| 400c3016 (live recording? 4(sp) = the recording object): jsr 4008b838
| (playing). The object is kept for seq128_rec_obj, then the stock's call.
seq128_live_obj:
        move.l %a0,-(%sp)
        movea.l 12(%sp),%a0
        move.l %a0,seq128_rec_obj
        movea.l (%sp)+,%a0
        jmp 0x4008b838
