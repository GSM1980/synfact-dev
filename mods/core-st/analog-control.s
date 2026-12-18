| SPDX-License-Identifier: GPL-2.0-or-later
| OS 1.42 MAIN, audio interrupt. Compact parts of the stock three-drum
| oscillator control path. The note, envelope and filter state stays native.
        .text
        .globl core_analog_switches,core_analog_calibration,core_analog_ramp

| At 4009f240: A2 = frame, A6 = Sound row, D4 = drum index. Keep the
| outputs used by the stock continuation: D1, D5, and locals 56/60/64.
        .type core_analog_switches,@function
core_analog_switches:
        mvs.b   14(%fp),%d2
        bpl.s   1f
        moveq   #0,%d2
1:      moveq   #79,%d0
        cmp.l   %d0,%d2
        ble.s   2f
        move.l  %d0,%d2
2:      moveq   #1,%d0
        and.l   %d2,%d0
        eori.l  #1,%d0
        move.l  %d0,56(%sp)     | Even mode: pulse on a note.
        lsr.l   #1,%d2
        lea     .Lmode_info,%a0
        mvz.w   (%a0,%d2.l*2),%d2
        move.l  %d2,%d0
        moveq   #7,%d1
        and.l   %d1,%d0         | The high-level mode, 0..7.
        moveq   #1,%d5
        and.l   %d0,%d5
        move.l  %d5,%d1
        add.l   %d5,%d5
        add.l   %d1,%d5         | Oscillator 1 selector: 0 or 3.
        move.l  %d0,%d1
        lsr.l   #1,%d1
        andi.l  #1,%d1
        lsr.l   #2,%d0
        move.l  %d0,60(%sp)
        move.l  %d2,%d0
        lsr.l   #4,%d0
        andi.l  #7,%d0
        move.l  %d0,64(%sp)     | Oscillator 2 selector.
        lsr.l   #8,%d2          | Offset of the pair's set masks.
        lea     .Lvoice_masks,%a0
        moveq   #2,%d0
        cmp.l   %d0,%d4
        bhi.s   3f              | Stock uses voice 0's layout in this case.
        moveq   #88,%d0
        mulu.l  %d4,%d0
        adda.l  %d0,%a0
3:      move.l  160(%a2),%d0
        and.l   (%a0),%d0
        or.l    8(%a0,%d2.l),%d0
        move.l  %d0,160(%a2)
        move.l  164(%a2),%d0
        and.l   4(%a0),%d0
        or.l    12(%a0,%d2.l),%d0
        move.l  %d0,164(%a2)
        jmp     0x4009f4fa
        .size core_analog_switches,.-core_analog_switches

| The calibration table is live data. The forward scan returns the highest
| index whose signed threshold is <= the input, with zero as the default.
| Looking backwards allows an early exit, even with repeated or unordered
| thresholds. At 4009f19a A0 points to the ten thresholds and A1 to results.
        .type core_analog_calibration,@function
core_analog_calibration:
        lea     40(%a0),%a0
        move.l  %a0,%d3
        move.l  28(%sp),%d2
        moveq   #9,%d0
4:      cmp.l   -(%a0),%d2
        bge.s   5f
        subq.l  #1,%d0
        bne.s   4b
5:      move.l  %d3,%a0
        moveq   #10,%d1
        jmp     0x4009f1ae
        .size core_analog_calibration,.-core_analog_calibration

| At 4009f93e: write the same 32 wrapping fixed-point values. Each MOVEM
| writes eight consecutive samples, then all lanes advance by eight steps.
| D0 and D2 retain the step and starting value for the native state update.
        .type core_analog_ramp,@function
core_analog_ramp:
        move.l  %d4,-(%sp)
        move.l  %d4,%a0
        adda.l  #0x80004250,%a0
        pea     128(%a0)
        move.l  %d0,%d4
        lsl.l   #3,%d4
        move.l  %d2,%d5
        move.l  %d5,%d6
        add.l   %d0,%d6
        move.l  %d6,%d7
        add.l   %d0,%d7
        move.l  %d7,%a1
        adda.l  %d0,%a1
        move.l  %a1,%a2
        adda.l  %d0,%a2
        move.l  %a2,%a3
        adda.l  %d0,%a3
        move.l  %a3,%a5
        adda.l  %d0,%a5
        move.l  %a5,%fp
        adda.l  %d0,%fp
6:      movem.l %d5-%d7/%a1-%a3/%a5-%fp,(%a0)
        lea     32(%a0),%a0
        cmpa.l  (%sp),%a0
        beq.s   7f
        add.l   %d4,%d5
        add.l   %d4,%d6
        add.l   %d4,%d7
        adda.l  %d4,%a1
        adda.l  %d4,%a2
        adda.l  %d4,%a3
        adda.l  %d4,%a5
        adda.l  %d4,%fp
        bra.s   6b
7:      move.l  %d4,%d5
        lsl.l   #2,%d5
        add.l   %d2,%d5
        move.l  %d5,%a1         | Preserve the native loop's final A1.
        addq.l  #4,%sp
        move.l  (%sp)+,%d4
        jmp     0x4009f958
        .size core_analog_ramp,.-core_analog_ramp

        .balign 16
| A mode consists of five waveform choices times eight modes. The low
| byte carries the second waveform selector and the mode. The high byte
| indexes the pair of set masks below. Each pair repeats every two modes.
        .macro mode_row mode
        .set pair_offset, (\mode & 1) * 40
        .irp selector,0,1,2,3,5
        .word (pair_offset << 8) + (\selector << 4) + \mode
        .set pair_offset, pair_offset + 8
        .endr
        .endm
.Lmode_info:
        .irp mode,0,1,2,3,4,5,6,7
        mode_row \mode
        .endr

| Convert a frame bit number (bit zero at the least significant bit of
| byte zero) to the value for a big-endian longword at offset group * 4.
        .macro frame_bit value,bit,group
        .if (\bit / 32) == \group
        .set \value, \value + (1 << ((3 - ((\bit / 8) & 3)) * 8 + (\bit & 7)))
        .endif
        .endm

| c,b,a are the stock switch locations for one oscillator. Its wave codes
| 0,1,2,3,5 set respectively a+b, b, a+b+c, a, a+c.
        .macro voice_masks c1,b1,a1,c2,b2,a2
        .irp group,0,1
        .set mask,0
        .irp bit,\c1,\b1,\a1,\c2,\b2,\a2
        frame_bit mask,\bit,\group
        .endr
        .long ~mask
        .endr
        .irp primary_b,\b1,-1
        .irp wave,0,1,2,3,5
        .irp group,0,1
        .set mask,0
        frame_bit mask,\a1,\group
        .if \primary_b >= 0
        frame_bit mask,\primary_b,\group
        .endif
        .if \wave != 1
        frame_bit mask,\a2,\group
        .endif
        .if \wave <= 2
        frame_bit mask,\b2,\group
        .endif
        .if (\wave == 2) + (\wave == 5)
        frame_bit mask,\c2,\group
        .endif
        .long mask
        .endr
        .endr
        .endr
        .endm
.Lvoice_masks:
        voice_masks 1,7,0,3,23,2
        voice_masks 9,37,8,11,39,10
        voice_masks 17,44,16,19,46,18
