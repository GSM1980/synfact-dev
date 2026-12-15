| SPDX-License-Identifier: GPL-2.0-or-later
| PCM32 copies: no conversion, EMAC or division. Dest/source do not overlap.
| Fixed block: 8 paired MOVEMs, 32 frames. Full spans avoid a sample loop.
.text
.ifndef BR_CAPACITY
.set BR_CAPACITY,1310720
.endif
.balignw 4,0x4e71
.globl br_engine_process
.type br_engine_process,@function
br_engine_process:
 movea.l 4(%sp),%a0
 move.l 12(%a0),%d0
 cmp.l 16(%a0),%d0
 bne.w br_capture_slow
 move.l 52(%a0),%d0
 or.l 72(%a0),%d0
 bne.w br_capture_slow
 tst.l (%a0)
 beq.w br_capture_return
 tst.l 4(%a0)
 beq.w br_capture_return
 lea -28(%sp),%sp
 movem.l %d2-%d7/%a2,(%sp)
 movea.l 36(%sp),%a1
 move.l 24(%a0),%d0
 lsl.l #3,%d0
 movea.l (%a0),%a2
 adda.l %d0,%a2
 .irp offset,0,32,64,96,128,160,192,224
  movem.l \offset(%a1),%d0-%d7
  movem.l %d0-%d7,\offset(%a2)
 .endr
 move.l %d6,56(%a0)
 move.l %d7,60(%a0)
 move.l 24(%a0),%d0
 addi.l #32,%d0
 cmpi.l #BR_CAPACITY,%d0
 bne.s 2f
 clr.l %d0
2:
 move.l %d0,24(%a0)
 move.l 28(%a0),%d0
 cmpi.l #BR_CAPACITY,%d0
 bcc.s 1f
 addi.l #32,%d0
 move.l %d0,28(%a0)
1:
 movem.l (%sp),%d2-%d7/%a2
 lea 28(%sp),%sp
br_capture_return:
 rts
br_capture_slow:
 jmp br_engine_work
.size br_engine_process,.-br_engine_process

.balignw 4,0x4e71
.globl br_copy_block
.type br_copy_block,@function
br_copy_block:
 lea -24(%sp),%sp
 movem.l %d2-%d7,(%sp)
 movea.l 28(%sp),%a1
 movea.l 32(%sp),%a0
 .irp offset,0,32,64,96,128,160,192,224
  movem.l \offset(%a0),%d0-%d7
  movem.l %d0-%d7,\offset(%a1)
 .endr
 movem.l (%sp),%d2-%d7
 lea 24(%sp),%sp
 rts
.size br_copy_block,.-br_copy_block

| Partial span: 0..32 frames, never reads beyond its exact source range.
.globl br_copy_frames
.type br_copy_frames,@function
br_copy_frames:
 movea.l 4(%sp),%a1
 movea.l 8(%sp),%a0
 move.l 12(%sp),%d0
 tst.l %d0
 beq.s 2f
1:
 move.l (%a0)+,(%a1)+
 move.l (%a0)+,(%a1)+
 subq.l #1,%d0
 bne.s 1b
2:
 rts
.size br_copy_frames,.-br_copy_frames

| Inverted USB/main Q31 -> physical signed 24-bit codec, L word 5/R word 3, stride
| eight words. Eight frames per group. Other six codec words are untouched:
| analog voice layers and FX inputs keep running under the native output gate.
.balignw 4,0x4e71
.globl br_sink32
.type br_sink32,@function
br_sink32:                              | two frames a turn: few cache lines
 move.l %d2,-(%sp)
 movea.l 8(%sp),%a1
 movea.l 12(%sp),%a0
 moveq #16,%d2
1:
 .irp offset,0,32
  move.l (%a0)+,%d0
  neg.l %d0
  sats.l %d0
  asr.l #8,%d0
  move.l %d0,\offset+20(%a1)
  move.l (%a0)+,%d1
  neg.l %d1
  sats.l %d1
  asr.l #8,%d1
  move.l %d1,\offset+12(%a1)
 .endr
 lea 64(%a1),%a1
 subq.l #1,%d2
 bne.s 1b
 move.l (%sp)+,%d2
 rts
.size br_sink32,.-br_sink32

| Final replacement owns USB MAIN word 0/1 and codec MAIN word 5/3.
| Publish both while each stereo frame is in registers.
.balignw 4,0x4e71
.globl br_publish32
.type br_publish32,@function
br_publish32:                           | two frames a turn
 lea -8(%sp),%sp
 movem.l %d2/%a2,(%sp)
 movea.l 12(%sp),%a1
 movea.l 16(%sp),%a0
 lea 0x80004760,%a2
 moveq #16,%d2
1:
 .set frame,0
 .rept 2
  move.l (%a0)+,%d0
  move.l %d0,frame*80(%a2)
  neg.l %d0
  sats.l %d0
  asr.l #8,%d0
  move.l %d0,frame*32+20(%a1)
  move.l (%a0)+,%d1
  move.l %d1,frame*80+4(%a2)
  neg.l %d1
  sats.l %d1
  asr.l #8,%d1
  move.l %d1,frame*32+12(%a1)
  .set frame,frame+1
 .endr
 lea 64(%a1),%a1
 lea 160(%a2),%a2
 subq.l #1,%d2
 bne.s 1b
 movem.l (%sp),%d2/%a2
 lea 8(%sp),%sp
 rts
.size br_publish32,.-br_publish32

| Task-only publication: mask the control stores, never PCM/heap.
.globl br_irq_lock,br_irq_unlock
br_irq_lock:
 moveq #0,%d0
 move.w %sr,%d0
 move.w #0x2700,%sr
 rts
br_irq_unlock:
 move.l 4(%sp),%d0
 move.w %d0,%sr
 rts
