| SPDX-License-Identifier: GPL-2.0-or-later
| OS 1.41 USB MAIN, after native 4008ee80 combines the ADC/main sum with
| DIRECT, and after 4008eeca scales it. The 32 stereo PCM32 frames at
| 8000ded0 are copied to USB slots 0/1 (stride 20 words) at 4008fb88.
| This event replaces USB MAIN only; the physical analog sum is independent.
| void f(int *interleaved), MAIN IRQ; no heap, IO, waits, or EMAC changes.
| Empty path uses A4, which the displaced LEA overwrites anyway. With a
| subscriber, C-volatile D0/D1/A0/A1 are dead here: the following scatter
| rewrites D0/A0/A1; D1 is not read before the next native call (4008fbe2),
| whose ABI already clobbers it. All live D2-D7/A2-A3/A5-A6 survive C calls.
| A4 holds the list across calls, then receives its exact stock value.
        .section .run,"ax"
        .globl core_usb_main,core_usb_main_table
core_usb_main:
core_usb_main_table:
        lea ev_usb_main,%a4
        tst.l (%a4)
        beq.s 3f
1:      move.l (%a4)+,%d0
        beq.s 2f
        movea.l %d0,%a0
        pea 0x8000ded0
        jsr (%a0)
        addq.l #4,%sp
        bra.s 1b
2:
3:      lea 0x80004760,%a4
        rts
