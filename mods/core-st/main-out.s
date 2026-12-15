| SPDX-License-Identifier: GPL-2.0-or-later
| At OS 1.42 400a504c: the native 4008f242 mixer has finished both physical
| DAC banks and USB MAIN. (sp)+4 holds the mixer's first argument: codec TX.
| The native 40115b68 cache flush is later (400a5306); the analog-control
| send is later (400a538a). The reduced mixer bypasses output observers.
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
        tst.l core_audio_idle_active
        bne.s 3f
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
3: .Lur0:  jmp 0x40006f36

| Operands into stock audio code the USB SRAM lender may point at its copy
| (usb-sram.c): the code above runs only in the MAIN audio interrupt.
        .section .rodata,"a"
        .globl core_usb_refs_main_out
        .align 2
core_usb_refs_main_out:
        .long .Lur0+2
        .long 0
