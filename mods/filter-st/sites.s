| SPDX-License-Identifier: GPL-2.0-or-later
| Writing the sites the module takes over, a halfword at a time (main.c).
        .text
        .globl filter_lock,filter_unlock,filter_code16,filter_sync
filter_lock:
        moveq #0,%d0
        move.w %sr,%d0
        move.w #0x2700,%sr
        rts
filter_unlock:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
filter_code16:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        move.w %d0,(%a0)
        move.l %a0,%d0
        andi.l #-16,%d0
        movea.l %d0,%a0
        cpushl %dc,(%a0)
        rts
filter_sync:
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        rts

| FLTR 2's cell label (bitmap, font, x, y, align, "%s", text). The page takes the
| text from the OS's 505 parameters and has made any ID past them 0 by now (d2);
| RESO's is the only such ID on it, on knob 6 (d5).
        .globl  filter_cell_label
filter_cell_label:
        tst.l   %d2
        bne.s   1f
        moveq   #6,%d0
        cmp.l   %d5,%d0
        bne.s   1f
        move.l  #filter_q_name,%d0
        move.l  %d0,28(%sp)
1:      jmp     0x400f8bd0

| FLTR 2 at 400424d4 (cmpi.l #137,d2): the IDs past 71 that get an icon, the
| others being the graph's. RESO's joins them.
        .globl  filter_cell_kind
filter_cell_kind:
        cmpi.l  #137,%d2
        beq.s   1f
        cmpi.l  #0x413,%d2                      | FILTER_Q_ID
        beq.s   1f
        jmp     0x400424dc
1:      jmp     0x400424c2

| The relative edit 40012316 past its prologue, at 4001231e (LFO3 enters there
| too): TYPE takes its own order.
        .globl  filter_relative
filter_relative:
        movea.l 48(%sp),%a2
        move.l  52(%sp),%d4
        moveq   #62,%d0
        cmp.l   %d4,%d0
        beq.s   1f
        jmp     0x40012326
1:      move.l  60(%sp),-(%sp)                  | delta
        move.l  60(%sp),-(%sp)                  | value
        jsr     filter_type_step
        addq.l  #8,%sp
        movem.l (%sp),%d2-%d7/%a2-%a3
        lea     44(%sp),%sp
        rts
