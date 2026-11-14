| SPDX-License-Identifier: GPL-2.0-or-later
| Cold parser reader: compact byte/longword copy, identical to the host C
| oracle. No overread/write. Four-byte alignment is checked before longs;
| strings/unaligned metadata retain byte copies. No EMAC or callee saves.
        .section .run,"ax"
        .globl core_smz_memory_read
core_smz_memory_read:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d1
        adda.l %d1,%a0
        movea.l 12(%sp),%a1
        move.l 16(%sp),%d0
        move.l %a0,%d1
        andi.l #3,%d1
        bne.s 3f
        move.l %a1,%d1
        andi.l #3,%d1
        bne.s 3f
        move.l %d0,%d1
        lsr.l #2,%d1
        beq.s 3f
1:      move.l (%a0)+,(%a1)+
        subq.l #1,%d1
        bne.s 1b
        andi.l #3,%d0
3:      tst.l %d0
        beq.s 4f
2:      move.b (%a0)+,(%a1)+
        subq.l #1,%d0
        bne.s 2b
4:      moveq #0,%d0
        rts
