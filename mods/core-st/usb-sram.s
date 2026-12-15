| SPDX-License-Identifier: GPL-2.0-or-later
| USB SRAM lender (usb-sram.c): the two USB driver clears and the code-store
| helpers. The OVERBRIDGE and USB AUDIO/MIDI starts call 0x4000398c and
| 0x400039a0 (each clears 0x80008000..0x8000c100) from the USB interrupt;
| both now give the window back first.
        .section .run,"ax"
        .globl core_usb_reclaim_ob,core_usb_reclaim_audio
core_usb_reclaim_ob:
        jsr core_usb_sram_reclaim
        jmp 0x4000398c
core_usb_reclaim_audio:
        jsr core_usb_sram_reclaim
        jmp 0x400039a0

| u32 core_usb_sram_ipl(u32 level): raise the interrupt mask to at least
| level (never lower it); returns the old SR.
        .globl core_usb_sram_ipl,core_usb_sram_sr,core_usb_sram_store,core_usb_sram_sync
core_usb_sram_ipl:
        moveq #0,%d0
        move.w %sr,%d0
        movea.l %d0,%a0                 | the old SR
        move.l 4(%sp),%d1
        lsl.l #8,%d1                    | the requested mask, SR bits 8..10
        andi.l #0x0700,%d0
        cmp.l %d1,%d0
        bcc.s 1f                        | already at or above it
        move.l %a0,%d0
        andi.l #0xf8ff,%d0
        or.l %d1,%d0
        move.w %d0,%sr
1:      move.l %a0,%d0
        rts
| void core_usb_sram_sr(u32 sr)
core_usb_sram_sr:
        move.l 4(%sp),%d0
        move.w %d0,%sr
        rts
| void core_usb_sram_store(u32 at, u32 value): a 32-bit operand, then the
| D-cache lines it touches pushed so the next fetch reads it.
core_usb_sram_store:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        move.w %d0,2(%a0)
        swap %d0
        move.w %d0,(%a0)
        move.l %a0,%d0
        andi.l #-16,%d0
        movea.l %d0,%a1
        cpushl %dc,(%a1)
        lea 16(%a1),%a1
        cpushl %dc,(%a1)
        rts
| void core_usb_sram_sync(void): instruction and branch caches invalidated
| with the native MAIN CACR value (as the mods' code changes do).
core_usb_sram_sync:
        nop
        move.l #0xa40ce100,%d0
        movec %d0,%cacr
        rts
