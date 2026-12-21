| SPDX-License-Identifier: GPL-2.0-or-later
| Sequencer probe (test only): the trace stubs, the power-off stub, the code
| writer and the SETTINGS label. OS 1.42 only.
|
| Each trace site is a `jmp abs.l` written over whole stock instructions at a
| function's entry (main.c checks the stock bytes before and puts them back).
| Its stub calls seq_probe_log(site, frame) with interrupts masked, the
| frame being the caller's stack at the entry (0 the return address, 4.. the
| arguments), then runs the instructions it covered and jumps back.
        .text
        .globl seq_probe_t0,seq_probe_t1,seq_probe_t2,seq_probe_t3,seq_probe_t4
        .globl seq_probe_holdup_stub,seq_probe_code16,seq_probe_sync,seq_probe_label
        .globl seq_probe_lock,seq_probe_unlock

        .macro ENTER site
        lea -20(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        moveq #0,%d0
        move.w %sr,%d0
        move.l %d0,16(%sp)
        move.w #0x2700,%sr
        pea 20(%sp)
        pea \site
        jsr seq_probe_log
        addq.l #8,%sp
        move.l 16(%sp),%d0
        move.w %d0,%sr
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 20(%sp),%sp
        .endm

| 40008220 the LED setter (manager, led, mode, palette)
seq_probe_t0:
        ENTER 0
        lea -16(%sp),%sp
        movem.l %d2-%d4/%a2,(%sp)
        jmp 0x40008228
| 400a7e1a the track mirror copy (dst mirror track, src live track, 0,
| step mask low, high): the body of the Track::updateMirror job (40027052)
seq_probe_t1:
        ENTER 1
        lea -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        jmp 0x400a7e22
| 400171a0 the lock matrix's lane total
seq_probe_t2:
        ENTER 2
        lea -24(%sp),%sp
        movem.l %d2-%d6/%a2,(%sp)
        jmp 0x400171a8
| 400170ee the lock matrix's row count
seq_probe_t3:
        ENTER 3
        lea -12(%sp),%sp
        movem.l %d2-%d3/%a2,(%sp)
        jmp 0x400170f6
| 400bdc48 the named job queue (the mirror's encodings go through it)
seq_probe_t4:
        ENTER 4
        clr.b %d1
        link %a6,#-116
        jmp 0x400bdc4e

| 400bd3fa: the power-off handler (400bcf7a), after it has written the state
| image, before it stops the card. Interrupts are already masked there.
seq_probe_holdup_stub:
        lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        jsr seq_probe_holdup
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        move.l #0xf0f0f0f0,%d1
        jmp 0x400bd400

seq_probe_lock:
        moveq #0,%d0
        move.w %sr,%d0
        move.w #0x2700,%sr
        rts
seq_probe_unlock:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
| seq_probe_code16(at, half): one code halfword, pushed out of the D-cache.
seq_probe_code16:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        move.w %d0,(%a0)
        move.l %a0,%d0
        andi.l #-16,%d0
        movea.l %d0,%a0
        cpushl %dc,(%a0)
        rts
| The native MAIN CACR with the instruction cache invalidated (as Playhead).
seq_probe_sync:
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        rts

| The SETTINGS row's label (as System info's si_label).
seq_probe_label:
        link %a6,#-4
        move.l %d2,-(%sp)
        move.l %a0,%d2
        jsr seq_probe_label_text
        pea -1(%a6)
        move.l %d0,-(%sp)
        move.l %d2,-(%sp)
        jsr 0x401bf31e
        lea 12(%sp),%sp
        move.l %d2,%d0
        move.l -8(%a6),%d2
        unlk %a6
        rts
