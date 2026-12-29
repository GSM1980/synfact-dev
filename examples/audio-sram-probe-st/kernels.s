| SPDX-License-Identifier: GPL-2.0-or-later
| AUDIO SRAM probe: the measured code and the call that survives a fault.
| Every body is position independent, 16-byte aligned and ends in rts. The
| three long ones run 127 lines of 16 bytes and a last one, 2,048 bytes.
        .text
        .balignw 16,0x4e71
        .globl asp_empty,asp_reg,asp_mac,asp_loop,asp_bodies_end
asp_empty:
        rts
        .balignw 16,0x4e71
| Registers only.
asp_reg:
        .rept 127
        add.l %d1,%d0
        eor.l %d0,%d2
        add.l %d2,%d3
        addq.l #1,%d1
        eor.l %d3,%d4
        add.l %d4,%d5
        eor.l %d5,%d6
        add.l %d6,%d0
        .endr
        rts
        .balignw 16,0x4e71
| Four data loads and two MACs a line; (a0) returns to its start.
        .macro macline
        mac.l %d1,%d2,(%a0)+,%d2,%acc0
        mac.l %d3,%d4,(%a0)+,%d4,%acc0
        move.l -(%a0),%d3
        move.l -(%a0),%d1
        add.l %d3,%d5
        eor.l %d1,%d6
        .endm
asp_mac:
        .rept 127
        macline
        .endr
        rts
        .balignw 16,0x4e71
| The same line in a loop of four, 32 times: a loop's cost once it is cached.
asp_loop:
        moveq #32,%d0
        .balignw 16,0x4e71             | run through: nops, not zeros
1:      .rept 4
        macline
        .endr
        subq.l #1,%d0
        bne.w 1b
        rts
        .balignw 16,0x4e71
asp_bodies_end:

| u32 asp_run(void *body, const u32 *data, u32 *hash, u32 invalidate)
| Ticks of DTIM1 around one call, ffffffff after an exception. The registers
| start the same every time; hash gets what the body left in them. invalidate:
| the I-cache and branch cache are dropped first (the stock CACR without its
| data cache bit). MACSR and the callee's registers are kept.
        .globl asp_run,asp_fault,asp_stack
asp_run:
        lea -48(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        move.l %macsr,%d0
        move.l %d0,44(%sp)
        moveq #32,%d0
        move.l %d0,%macsr
        movea.l 52(%sp),%a2
        movea.l 56(%sp),%a0
        lea 0xfc07400c,%a3
        move.l %sp,asp_stack
        tst.l 64(%sp)
        beq.s 1f
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        nop
1:      move.l #0x12345678,%d0
        move.l #0x0f1e2d3c,%d1
        move.l #0x31415926,%d2
        move.l #0x27182818,%d3
        move.l #0x16180339,%d4
        moveq #5,%d5
        moveq #6,%d6
        bra.s 2f
        .balignw 16,0x4e71
2:      move.l (%a3),%d7
        jsr (%a2)
        move.l (%a3),%a4
        suba.l %d7,%a4
        add.l %d0,%d5
        eor.l %d2,%d6
        add.l %d3,%d5
        eor.l %d4,%d6
        movclr.l %acc0,%d0
        add.l %d0,%d5
        eor.l %d6,%d5
        movea.l 60(%sp),%a1
        move.l %d5,(%a1)
        move.l %a4,%d1
asp_out:
        move.l 44(%sp),%d0
        move.l %d0,%macsr
        move.l %d1,%d0
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea 48(%sp),%sp
        rts
| Vectors 2 to 15 while the boot measurements run: back to stock RAMBAR, and
| out of asp_run whatever the body had on the stack.
asp_fault:
        movea.l asp_stack,%sp
        move.l #0x80000235,%d0
        movec %d0,%rambar1
        movclr.l %acc0,%d0
        moveq #-1,%d1
        bra.s asp_out

| void asp_rambar(u32 value): drain the stores, write it, drop the I-cache.
        .globl asp_rambar
asp_rambar:
        move.l 4(%sp),%d0
        nop
        movec %d0,%rambar1
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        nop
        rts
| u32 asp_mask(void), void asp_unmask(u32): the interrupt level, 7 between them.
        .globl asp_mask,asp_unmask
asp_mask:
        moveq #0,%d0
        move.w %sr,%d0
        move.w #0x2700,%sr
        rts
asp_unmask:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
| In front of the stock AMP stage (40000abc jsr 4000168e), its arguments kept.
        .globl asp_amp
asp_amp:
        jsr asp_block
        jmp 0x4000168e
        .bss
        .balign 4
asp_stack:
        .space 4
