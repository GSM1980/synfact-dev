| SPDX-License-Identifier: GPL-2.0-or-later
| The SETTINGS row's label: the same native call as System info's.
        .text
        .globl usp_label
usp_label:
        link %a6,#-4
        move.l %d2,-(%sp)
        move.l %a0,%d2
        jsr usp_label_text
        pea -1(%a6)
        move.l %d0,-(%sp)
        move.l %d2,-(%sp)
        jsr 0x401bf31e
        lea 12(%sp),%sp
        move.l %d2,%d0
        move.l -8(%a6),%d2
        unlk %a6
        rts
