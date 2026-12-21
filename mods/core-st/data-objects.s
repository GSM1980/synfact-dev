| SPDX-License-Identifier: GPL-2.0-or-later
| Host API 29: the header check of a module's Data object (data-objects.c).
        .section .run,"ax"
        .globl core_data_validate
| Native std::function BoolResult invoke(fn*, header*), hidden A0 result.
core_data_validate:
        move.l %a2,-(%sp)
        movea.l %a0,%a2
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        move.l %a2,-(%sp)
        jsr core_data_check_header
        lea 12(%sp),%sp
        move.l %a2,%d0
        movea.l (%sp)+,%a2
        rts
