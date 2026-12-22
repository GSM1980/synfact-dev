| SPDX-License-Identifier: GPL-2.0-or-later
| recreplace-st: the one code site, 400088c6, the OS 1.42 UI loop's only call
| of the live recorder 4001ecb6(app, track, note, velocity, flag, step,
| micro, +36, +40, +44). The stub sees the recorder's own stack, lets rr_before
| clear the track first, then goes on to the recorder with that stack as it was.
        .text
        .globl rr_recorder,rr_lock,rr_unlock,rr_code16,rr_sync
rr_recorder:
        move.l 24(%sp),-(%sp)           | step
        move.l 12(%sp),-(%sp)           | track
        move.l 12(%sp),-(%sp)           | app
        jsr rr_before
        lea 12(%sp),%sp
        jmp 0x4001ecb6

| As mods/seq128-st/sites.s: mask interrupts, write one code word and push its
| cache line, then invalidate the instruction cache.
rr_lock:
        moveq #0,%d0
        move.w %sr,%d0
        move.w #0x2700,%sr
        rts
rr_unlock:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
rr_code16:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        move.w %d0,(%a0)
        move.l %a0,%d0
        andi.l #-16,%d0
        movea.l %d0,%a0
        cpushl %dc,(%a0)
        rts
rr_sync:
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        rts
