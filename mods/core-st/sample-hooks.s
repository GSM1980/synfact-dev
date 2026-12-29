| SPDX-License-Identifier: GPL-2.0-or-later
| Generic application hooks; no machine-specific hooks are carried in SMZ4.
        .section .run,"ax"
        .globl core_pool_blob,core_pool_count,core_pool_map
core_pool_blob:
        jsr core_pool_prepare
        jmp 0x40082e9c
| D1 holds the mailbox command (2) for after the call: D0, A0 only here.
core_pool_count:
        move.l 0xfc07000c,%d0
        lea core_pool_boot_timing,%a0
        tst.l 8(%a0)
        bne.s 2f
        move.l %d0,core_pool_boot_first
2:      move.l %d0,core_pool_boot_from
        addq.l #1,8(%a0)
        move.l core_pool_boot_pages,%d0
        add.l core_machine_pages,%d0
        beq.s 1f
        move.l core_pool_stock_bytes,%d2
        addi.l #2047,%d2
        lsr.l #8,%d2
        lsr.l #3,%d2
        add.l %d0,%d2
        lsl.l #8,%d2
        lsl.l #3,%d2
        rts
1:      move.l core_pool_stock_bytes,%d2
        rts
core_pool_map:
        lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        move.l %d2,-(%sp)
        move.l 0x41bbf424,-(%sp)
        jsr core_sample_progress
        addq.l #8,%sp
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        move.l core_pool_stock_bytes,%d1
        addi.l #2047,%d1
        lsr.l #8,%d1
        lsr.l #3,%d1
        add.l core_machine_pages,%d1
        move.l 0x41bbf424,%d0
        sub.l %d1,%d0
        bcs.s 1f
        tst.l core_pool_boot_pages
        beq.s 1f
        lea -20(%sp),%sp
        movem.l %a0-%a2,(%sp)
        lea 12(%sp),%a0
        move.l %a0,-(%sp)
        move.l %d0,-(%sp)
        jsr core_pool_boot_page
        addq.l #8,%sp
        move.l 12(%sp),%d1
        move.w %d1,0x1000000c
        subi.l #0x4d84f2c5,%d0
        movem.l (%sp),%a0-%a2
        lea 20(%sp),%sp
        rts
| The native sender enters with D1=11 (2048-byte pages). Our pool boundary
| calculation replaces it with the stock page count. Restore it even when
| core_machine_pages is zero: that fallback shifts D0 by D1 directly.
1:      moveq #11,%d1
        jmp core_machine_page_map

| TASK context, after the last 2048-byte memcpy into the FPGA mailbox.
| No sender can still read MAIN scratch when it is returned to the heap: the
| pool's page buffers, and the bank's file with its AUDIO section (2.1.1).
| Core 2.16: replaces the sender's `jsr (a2); bra loop` at 4008302e. The
| kick (40082f6a through A2) hands the page to AUDIO; while AUDIO copies it
| out of the mailbox, the task prepares the next one (the counter at 41bbf424
| already names it), then waits for AUDIO's interrupt at the loop's top as
| before. The loop keeps D2 and A2-A5, which C preserves.
        .globl core_pool_kick
core_pool_kick:
        jsr (%a2)
        move.l 0x41bbf424,-(%sp)
        jsr core_pool_prefetch
        addq.l #4,%sp
        move.l 0xfc07000c,%d0
        move.l %d0,%d1
        sub.l core_pool_boot_from,%d0
        add.l %d0,core_pool_boot_timing+4
        sub.l core_pool_boot_first,%d1
        move.l %d1,core_pool_boot_timing
        jmp 0x40082fac

        .globl core_pool_sender_done
core_pool_sender_done:
        jsr core_pool_boot_release
        jsr core_machine_audio_release
        moveq #4,%d0
        move.l %d0,0x41bb32b0
        rts

        .globl core_machine_raw,core_machine_length
| Core 2.12.2: D0 is the sign-extended type byte. With its bit 6 clear it is
| 0..63 or -128..-65, never a present machine (64..79): take the stock path
| without the call. BTST sets only Z; the path's own compare sets the flags. Both stock paths
| come first and fall through, so the two entries' per-block code shares
| three cache lines; the present check follows them.
core_machine_raw:
        btst #6,%d0
        bne.s 5f
1:      cmp.l %d0,%d1
        bne.s 2f
        move.w 0x42(%a1),0x1e(%a0)
.Lur0:  jmp 0x40097a68
2: .Lur1:  jmp 0x40097a6e
core_machine_length:
        btst #6,%d0
        bne.s 6f
3:      move.b #44,%d1
        cmp.l %d0,%d1
        rts
5:      lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        move.l %d0,-(%sp)
        jsr core_machine_present
        addq.l #4,%sp
        tst.l %d0
        beq.s 0f
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        move.l 0x40(%a1),0x1c(%a0)
        move.l 0x44(%a1),0x20(%a0)
        move.l 0x48(%a1),0x24(%a0)
        move.w 0x4e(%a1),0x2a(%a0)
        move.w 0x50(%a1),0x2c(%a0)
.Lur2:  jmp 0x40097a6e
0:      movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        bra.s 1b
6:      lea -16(%sp),%sp
        movem.l %d0-%d1/%a0-%a1,(%sp)
        move.l %d0,-(%sp)
        jsr core_machine_present
        addq.l #4,%sp
        tst.l %d0
        beq.s 0f
        movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        cmp.l %d0,%d0
        rts
0:      movem.l (%sp),%d0-%d1/%a0-%a1
        lea 16(%sp),%sp
        bra.s 3b

        .globl core_pool_initialize,core_stock_pool_initialize
core_pool_initialize:
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr core_stock_pool_initialize
        addq.l #8,%sp
        move.l %d0,-(%sp)
        jsr core_pool_created
        move.l (%sp)+,%d0
        rts
core_stock_pool_initialize:
        .byte 0x4e,0x56,0xff,0xa8,0x48,0xd7,0x1c,0x3c
        jmp 0x4001d172

        .globl core_pool_new,core_pool_snapshot,core_pool_validate,core_pool_load,core_pool_save
core_pool_new:
        move.l 4(%sp),-(%sp)
        jsr pool_native_new
        move.l %d0,(%sp)
        move.l 8(%sp),-(%sp)
        jsr core_pool_empty
        addq.l #4,%sp
        move.l (%sp)+,%d0
        rts
pool_native_new:
        lea -24(%sp),%sp
        movem.l %d2-%d4/%a2-%a4,(%sp)
        jmp 0x40018ab8
core_pool_snapshot:
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr pool_native_snapshot
        addq.l #8,%sp
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr core_pool_after_snapshot
        addq.l #8,%sp
        rts
pool_native_snapshot:
        movea.l 4(%sp),%a0
        move.l 8(%sp),%d0
        jmp 0x401a01a0
core_pool_validate:
        move.l 4(%sp),-(%sp)
        jsr core_pool_before_validate
        addq.l #4,%sp
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        jsr pool_native_validate
        lea 12(%sp),%sp
        move.l %d0,-(%sp)
        move.l %d0,-(%sp)
        move.l 12(%sp),-(%sp)
        jsr core_pool_after_validate
        addq.l #8,%sp
        move.l (%sp)+,%d0
        rts
pool_native_validate:
        lea -44(%sp),%sp
        movem.l %d2-%d3/%a2-%a6,(%sp)
        jmp 0x400afafe
core_pool_load:
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        jsr pool_native_load
        lea 12(%sp),%sp
        move.l %d0,-(%sp)
        move.l %d0,-(%sp)
        move.l 16(%sp),-(%sp)
        jsr core_pool_after_load
        addq.l #8,%sp
        move.l (%sp)+,%d0
        rts
pool_native_load:
        lea -36(%sp),%sp
        movem.l %d2-%d5/%a2,(%sp)
        jmp 0x4001d706
| 4001a7be: jsr 400c1cbc(object, slot, d2) saves the working project to a
| slot. Core 2.17 calls it and then notifies modules (40: {slot, result}).
core_pool_save:
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr core_pool_before_save
        addq.l #8,%sp
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        move.l 12(%sp),-(%sp)
        jsr 0x400c1cbc
        lea 12(%sp),%sp
        move.l %d0,-(%sp)
        move.l %d0,-(%sp)
        move.l 16(%sp),-(%sp)           | the slot (d0, d0, return, object, slot)
        jsr core_project_saved
        addq.l #8,%sp
        move.l (%sp)+,%d0
        rts

        .globl core_pool_sound_menu,core_pool_label
core_pool_sound_menu:
        move.l 4(%sp),-(%sp)
        jsr pool_native_menu
        addq.l #4,%sp
        move.l 4(%sp),-(%sp)
        jsr core_pool_menu
        addq.l #4,%sp
        rts
pool_native_menu:
        lea -168(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        jmp 0x40064998
core_pool_label:
        link %a6,#-4
        move.l %d2,-(%sp)
        move.l %a0,%d2
        pea -1(%a6)
        pea pool_label_text
        move.l %d2,-(%sp)
        jsr fw_string_ctor
        lea 12(%sp),%sp
        move.l %d2,%d0
        move.l -8(%a6),%d2
        unlk %a6
        rts
        .section .rodata,"a"
pool_label_text: .asciz "SAMPLE MANAGER"
        .balign 2
        .section .run,"ax"
        .globl core_pool_value
core_pool_value:
        move.l 8(%sp),-(%sp)
        move.l 8(%sp),-(%sp)
        jsr core_pool_format
        addq.l #8,%sp
        tst.l %d0
        bne.s 1f
        jmp core_machine_format_value
1:      rts

| Operands into stock audio code the USB SRAM lender may point at its copy
| (usb-sram.c): the code above runs only in the MAIN audio interrupt.
        .section .rodata,"a"
        .globl core_usb_refs_sample_hooks
        .align 2
core_usb_refs_sample_hooks:
        .long .Lur0+2,.Lur1+2,.Lur2+2
        .long 0
