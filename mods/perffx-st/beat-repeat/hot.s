| SPDX-License-Identifier: GPL-2.0-or-later
| Performance FX's four per-block entries (main.c subscribes these).
.text
.ifndef BR_CAPACITY
.set BR_CAPACITY,1310720
.endif
| Per-block entries, in the order a block calls them, in one short run of
| code so that an idle block (no Beat Repeat gesture, no MASHUP key or tail,
| the native mix playing) touches few cache lines. Each one tells idle from a
| few words and otherwise jumps, arguments untouched, to the C entry that
| does the whole work (module.c), so the result is the C one in every case.
| Idle means: MASHUP's keys, applied, xf and w zero (mu_state +0/12/16/20),
| Beat Repeat's mode bits (command & 31), active and fade zero. An idle
| block is recorded only while br_recording is set (module.c, br_record).
| D0/D1/A0/A1 only, as C may clobber; the capture saves what it uses.
|
| MASHUP playing a voice steadily (mashup.c's steady_ready word, mu_state
| +412, set) with Beat Repeat idle and a ring: the begin, audio and output
| entries do module.c's MASHUP branch here, with mashup/steady.s for the
| block, and fall back to the C for anything else (mu_steady returns -1
| when the block is not a steady one, having changed nothing).
.set SREADY,412
.set CUR_TYPE,36
.set CUR_KEEP,128
.set MU_KNOBS1,8
.set MU_APPLIED,12
.set MU_PH,260
.set MU_N16,264
.set MU_W_KEYS,396
.set MU_W_N16,400
.set MU_W_VAL,404
.set MU_W_OK,408
.set INT_TO_MAIN,0x8000313d
.balignw 16,0x4e71
.globl br_hot_begin
.type br_hot_begin,@function
br_hot_begin:                           | ST_EV_RENDER_IN: br_physical_begin
 lea mu_state,%a0
 move.l (%a0),%d0
 or.l 12(%a0),%d0
 or.l 16(%a0),%d0
 or.l 20(%a0),%d0
 lea br_engine_state,%a1
 or.l 52(%a1),%d0
 or.l 72(%a1),%d0
 moveq #31,%d1
 and.l 12(%a1),%d1
 or.l %d1,%d0
 bne.s 1f
 clr.b br_output_only                   | all br_physical_begin does when idle
 rts
1:                                      | a steady MASHUP voice
 tst.l SREADY(%a0)
 beq.w 9f
 tst.l (%a1)
 beq.w 9f
 move.l 52(%a1),%d0
 or.l 72(%a1),%d0
 moveq #31,%d1
 and.l 12(%a1),%d1
 or.l %d1,%d0
 bne.w 9f
 moveq #2,%d0                           | HALF TIME, or a loop that keeps recording
 cmp.l CUR_TYPE(%a0),%d0                | (REV, HALF): no mu_can_replace, as only
 beq.s 2f                               | a frozen voice can do without the mix
 tst.l CUR_KEEP(%a0)
 bne.s 2f
 tst.l br_replace_output                | a frozen loop: mu_can_replace() when its
 beq.w 9f                               | want() is cached (else the C asks)
 moveq #32,%d0
 cmp.l MU_PH(%a0),%d0
 bgt.w 9f
 move.l MU_KNOBS1(%a0),%d0
 clr.w %d0
 swap %d0
 andi.l #255,%d0
 moveq #100,%d1
 cmp.l %d1,%d0
 bne.w 9f
 tst.l MU_W_OK(%a0)
 beq.w 9f
 move.l (%a0),%d0
 cmp.l MU_W_KEYS(%a0),%d0
 bne.w 9f
 move.l MU_N16(%a0),%d0
 cmp.l MU_W_N16(%a0),%d0
 bne.w 9f
 move.l MU_W_VAL(%a0),%d0
 cmp.l MU_APPLIED(%a0),%d0
 bne.w 9f
 bsr.s 3f
 moveq #1,%d0
 move.b %d0,br_output_only
 movea.l br_replace_output,%a0
 jmp (%a0)
2:
3:
 clr.b br_output_only
 move.b INT_TO_MAIN,%d0
 move.b %d0,br_physical_saved
 moveq #1,%d0
 move.l %d0,br_physical_active
 clr.b INT_TO_MAIN
 rts
9:
 jmp br_physical_begin
.size br_hot_begin,.-br_hot_begin

.globl br_hot_audio
.type br_hot_audio,@function
br_hot_audio:                           | ST_EV_USB_MAIN: br_audio(pcm)
 lea mu_state,%a0
 move.l (%a0),%d0
 or.l 12(%a0),%d0
 or.l 16(%a0),%d0
 or.l 20(%a0),%d0
 or.l 24(%a0),%d0                       | a MASHUP junction blend pending: C
 or.l 28(%a0),%d0
 lea br_engine_state,%a1
 or.l 52(%a1),%d0
 or.l 72(%a1),%d0
 move.l 12(%a1),%d1                     | command
 cmp.l 16(%a1),%d1                      | == applied, as br_engine_process's fast capture
 bne.w 3f
 andi.l #31,%d1
 or.l %d1,%d0
 bne.w 3f
 tst.b br_output_only                   | ColdFire has no byte OR
 bne.w 3f
 tst.b br_history_gap
 bne.w 3f
 tst.b br_recording                     | Performance FX closed: nothing recorded
 beq.w 2f
 tst.l (%a1)                            | no history: nothing to record, no MASHUP count
 beq.w 2f
 tst.l 4(%a1)
 beq.w 3f
 lea -32(%sp),%sp
 movem.l %d2-%d7/%a2-%a3,(%sp)
 movea.l 36(%sp),%a0                    | pcm
 move.l 24(%a1),%d0
 lsl.l #3,%d0
 movea.l (%a1),%a2
 adda.l %d0,%a2
 lea 256(%a0),%a3                       | 8 x 4 frames, as a loop: a few cache lines
6:
 movem.l (%a0),%d0-%d7
 movem.l %d0-%d7,(%a2)
 lea 32(%a0),%a0
 lea 32(%a2),%a2
 cmpa.l %a3,%a0
 bne.s 6b
 move.l %d6,56(%a1)
 move.l %d7,60(%a1)
 movem.l (%sp),%d2-%d7/%a2-%a3
 lea 32(%sp),%sp
 move.l 24(%a1),%d0                     | write
 addi.l #32,%d0
 cmpi.l #BR_CAPACITY,%d0
 bne.s 4f
 clr.l %d0
4:
 move.l %d0,24(%a1)
 move.l 28(%a1),%d0                     | valid
 cmpi.l #BR_CAPACITY,%d0
 bcc.s 5f
 addi.l #32,%d0
 move.l %d0,28(%a1)
5:
 lea mu_state,%a0                       | mu_recorded with no gap or junction
 move.l 32(%a0),%d0
 cmpi.l #BR_CAPACITY,%d0
 bcc.s 2f
 addi.l #32,%d0
 move.l %d0,32(%a0)
2:
 rts
3:                                      | a steady MASHUP block: the grid phase as
 lea mu_state,%a0                       | module.c's grid_phase(), then mu_steady
 tst.l SREADY(%a0)
 beq.w 9f
 lea br_engine_state,%a1
 tst.l (%a1)
 beq.w 9f
 move.l 52(%a1),%d0
 or.l 72(%a1),%d0
 moveq #31,%d1
 and.l 12(%a1),%d1
 or.l %d1,%d0
 bne.w 9f
 subq.l #4,%sp                          | the grid phase, grid_phase() in asm
 pea (%sp)
 jsr br_hot_grid
 addq.l #4,%sp
 move.l %d0,-(%sp)                      | mu_steady(ring, pcm, !output_only, phase, tempo)
 moveq #1,%d0
 tst.b br_output_only
 beq.s 6f
 moveq #0,%d0
6:
 move.l %d0,-(%sp)
 move.l 16(%sp),-(%sp)                  | pcm
 pea br_engine_state
 jsr mu_steady
 lea 20(%sp),%sp
 tst.l %d0
 bmi.s 9f
 bne.s 7f
 moveq #1,%d0                           | a block MASHUP left out of the ring
 move.b %d0,br_history_gap
7:
 rts
9:
 jmp br_audio
.size br_hot_audio,.-br_hot_audio

.globl br_hot_grid
.type br_hot_grid,@function
| br_u32 br_hot_grid(br_u32 *tempo): module.c's grid_phase() with
| control.c's br_grid_phase, in a few lines (tests/st_beat_repeat_grid.c
| compares the two).
br_hot_grid:
 lea -24(%sp),%sp
 movem.l %d2-%d7,(%sp)
 lea 0x43bd83bc,%a0                     | the sequencer's words
 lea 0x800046e8,%a1                     | the audio clock's
 moveq #0,%d3
 moveq #0,%d6
 moveq #0,%d7
 move.w %sr,%d1                         | all at once
 move.w #0x2700,%sr
 move.l (%a0),%d2                       | playing
 move.l (%a1)+,%d4                      | deadline
 sub.l (%a1),%d4                        | remaining = deadline - now
 move.w 4(%a0),%d3                      | step
 move.b 6(%a0),%d6                      | tick
 move.b 0xac(%a0),%d7                   | scale
 move.l 0x402d7360,%d5                  | tempo
 move.w %d1,%sr
 moveq #-1,%d0                          | BR_GRID_FREE unless br_grid_phase says
 subq.l #1,%d2
 bne.s 5f
 moveq #7,%d2
 cmp.l %d2,%d7
 bcc.s 5f
 lsl.l #2,%d7
 lea 0x401dac58,%a0                     | ticks a step, by scale
 move.l (%a0,%d7.l),%d7
 cmpi.l #3600,%d5
 bcs.s 5f
 cmpi.l #36000,%d5
 bhi.s 5f
 cmp.l %d7,%d6
 bcc.s 5f
 move.l %d5,%d2
 add.l %d2,%d2                          | 2 * tempo
 move.l %d2,%d1
 neg.l %d1
 cmp.l %d1,%d4
 blt.s 5f
 addi.l #900000,%d2                     | BR_GRID_TICK
 cmp.l %d2,%d4
 bgt.s 5f
 muls.l %d7,%d3
 add.l %d6,%d3
 moveq #96,%d1
 remu.l %d1,%d0:%d3                     | (step * ticks + tick) % 96
 move.l #900000,%d1
 muls.l %d1,%d0
 sub.l %d4,%d0
 bpl.s 4f
 addi.l #86400000,%d0                   | BR_GRID_BAR
4:
 cmpi.l #86400000,%d0
 blt.s 5f
 subi.l #86400000,%d0
5:
 movea.l 28(%sp),%a0
 move.l %d5,(%a0)
 movem.l (%sp),%d2-%d7
 lea 24(%sp),%sp
 rts
.size br_hot_grid,.-br_hot_grid

.globl br_hot_output
.type br_hot_output,@function
br_hot_output:                          | ST_EV_MAIN_OUT: br_physical_output(codec,pcm)
 tst.l br_physical_active
 bne.s 1f
 rts
1:                                      | br_physical_restore, then the copy
 move.b br_physical_saved,%d0
 move.b %d0,INT_TO_MAIN
 clr.l br_physical_active
 tst.b br_output_only
 bne.s 2f
 jmp br_sink32
2:
 jmp br_publish32
.size br_hot_output,.-br_hot_output

.globl br_hot_restore
.type br_hot_restore,@function
br_hot_restore:                         | ST_EV_RENDER_OUT: br_physical_restore
 tst.l br_physical_active
 bne.s 1f
 rts
1:
 jmp br_physical_restore
.size br_hot_restore,.-br_hot_restore
