| SPDX-License-Identifier: GPL-2.0-or-later
| MAIN IRQ. The stock track loop at 400a4b6a..400a4bb6 has written twelve
| Q16 pitches at 80004688. Digital frame copy and analog slots read them next.
        .section .run,"ax"
        .globl core_pitch_hook
core_pitch_hook:
        move.l core_pitch_active,%d0
        beq.s .Lpitch_stock
        lea -16(%sp),%sp
        movem.l %d1/%a0-%a1,(%sp)
        move.w %sr,%d1
        move.l %d1,12(%sp)
        move.l %d0,-(%sp)
        pea 0x80004688
        jsr core_pitch_apply
        addq.l #8,%sp
        move.l 12(%sp),%d1
        move.w %d1,%sr
        movem.l (%sp),%d1/%a0-%a1
        lea 16(%sp),%sp
.Lpitch_stock:
        move.l 0x43bdd4c8,%d0
        jmp 0x400a4bbe
