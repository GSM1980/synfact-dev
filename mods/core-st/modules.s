| SPDX-License-Identifier: GPL-2.0-or-later
| Publish fully built event lists once, before project/sample startup. The
| addresses are source labels inside the core's own 64 KiB RAM image. Mask IRQs
| during the operand stores/cache flush so no interrupt sees a partial binding.
        .section .run,"ax"
        .globl core_event_publish
core_event_publish:
        movea.l 4(%sp),%a0
        move.w %sr,%d1
        move.w #0x2700,%sr
1:      move.l (%a0)+,%d0
        beq.s 2f
        movea.l %d0,%a1
        move.l (%a0)+,(%a1)
        andi.l #-16,%d0
        movea.l %d0,%a1
        cpushl %dc,(%a1)
        lea 16(%a1),%a1
        cpushl %dc,(%a1)
        bra.s 1b
2:      move.l #0xa40ce100,%d0
        movec %d0,%cacr
        move.w %d1,%sr
        rts

| Exact, bounded-by-NUL module-name equality, used only at startup. Keeping
| one byte loop avoids duplicating two strcmp expansions in the 64 KiB core.
        .globl core_module_name_is
core_module_name_is:
        movea.l 4(%sp),%a0
        movea.l 8(%sp),%a1
1:      move.b (%a0)+,%d0
        move.b (%a1)+,%d1
        cmp.b %d1,%d0
        bne.s 2f
        tst.b %d0
        bne.s 1b
        moveq #1,%d0
        rts
2:      moveq #0,%d0
        rts
