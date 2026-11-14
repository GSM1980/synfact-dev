| SPDX-License-Identifier: GPL-2.0-or-later
| At OS 1.41 400a4fd4: the native 4008f1ca mixer has finished both physical
| DAC banks and USB MAIN. (sp)+4 holds the mixer's first argument: codec TX.
| The native 401159a4 cache flush is later (400a528e); the analog-control
| send is later (400a5312). No subscriber runs after DMA publication.
| void f(int *codec,const int *usb_main), MAIN IRQ; preserve physical EMAC.
| C-volatile registers are dead across the displaced no-arg native query;
| A2 is the only callee register used by this bridge and is restored.
        .section .run,"ax"
        .globl core_main_out,core_main_out_table
core_main_out:
core_main_out_table:
        lea ev_main_out,%a0
        tst.l (%a0)
        beq.s 3f
        move.l %a2,-(%sp)
        movea.l %a0,%a2
1:      move.l (%a2)+,%d0
        beq.s 2f
        movea.l %d0,%a0
        pea 0x8000ded0
        move.l 12(%sp),-(%sp)
        jsr (%a0)
        addq.l #8,%sp
        bra.s 1b
2:      movea.l (%sp)+,%a2
3:      jmp 0x40006f36
