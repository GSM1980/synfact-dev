| SPDX-License-Identifier: GPL-2.0-or-later
| MASHUP's steady block in one short run of code: mashup.c's steady(), the
| same checks and the same frames, so that a block in which a voice plays
| straight on loads few cache lines. mashup.c calls it on ColdFire, steady()
| itself elsewhere (the host tests); tests/st_perffx_mashup_steady.c runs both
| on ColdFire and requires the same output and state.
|
|   br_s32 mu_steady(struct br_engine *ring, br_s32 *pcm, int native,
|                    br_u32 phase, br_u32 tempo)
|
| Returns -1 when the block is not a steady one (nothing changed), else
| whether it recorded pcm in the ring (0 or 1). The offsets below are
| struct mu_engine's, struct mu_voice's and struct br_engine's; mashup.c
| checks them.
.text
.ifndef BR_CAPACITY
.set BR_CAPACITY,1310720
.endif
.set U16TH,5400000
.set V_LOOP,1
.set V_TAPE,2
| struct mu_engine
.set KNOBS0,4
.set KNOBS1,8
.set APPLIED,12
.set GAP,24
.set JLEFT,28
.set RECORDED,32
.set CUR,36
.set L16,252
.set T,256
.set PH,260
.set N16,264
.set G16,272
.set GNEXT,276
.set LAST_L,356
.set LAST_R,360
.set OUT_L,380
.set OUT_R,384
.set K_SEEN0,388
.set K_SEEN1,392
.set W_KEYS,396
.set W_N16,400
.set W_VAL,404
.set W_OK,408
.set SREADY,412
| struct mu_voice
.set V_TYPE,0
.set V_S,4
.set V_L,8
.set V_PLEN,16
.set V_O,20
.set V_REV,28
.set V_HALF,32
.set V_PI,52
.set V_RATE,60
.set V_PF,64
.set V_POS,68
.set V_FRAC,72
.set V_SPEED,76
.set V_KEEP,92
| struct br_engine
.set R_HISTORY,0
.set R_WRITE,24
.set R_VALID,28
| the stack: the 11 saved registers, writes, then the arguments
.set S_WRITES,44
.set A_RING,52
.set A_PCM,56
.set A_NATIVE,60
.set A_PHASE,64
.set A_TEMPO,68

.balignw 16,0x4e71
.globl mu_steady
.type mu_steady,@function
mu_steady:
 lea mu_state,%a0
 tst.l SREADY(%a0)                      | mashup.c's steady_ready() after the last full
 bne.s 1f                               | block: a plain voice, no blend, no knob effect
 moveq #-1,%d0
 rts
1:
 lea -48(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 movea.l %a0,%a5
 lea CUR(%a5),%a4
 move.l KNOBS0(%a5),%d0                 | and no knob turned since
 cmp.l K_SEEN0(%a5),%d0
 bne.w .Lnot
 move.l KNOBS1(%a5),%d0
 cmp.l K_SEEN1(%a5),%d0
 bne.w .Lnot
 move.l A_TEMPO(%sp),%d7
 cmp.l T(%a5),%d7
 bne.w .Lnot
 move.l A_PHASE(%sp),%d0
 moveq #-1,%d1
 cmp.l %d1,%d0
 beq.s .Lfree
 move.l #U16TH,%d1                      | playing: the next 16th from the grid
 remu.l %d1,%d2:%d0                     | d2 = phase % U16TH
 tst.l %d2
 beq.w .Lnot                            | a 16th at the block's start
 divu.l %d1,%d0
 addq.l #1,%d0
 move.l %d0,%d6                         | gnext
 sub.l %d2,%d1
 lsl.l #5,%d1                           | (U16TH - p) * BR_BLOCK
 add.l %d7,%d7                          | delta
 add.l %d7,%d1
 subq.l #1,%d1
 divu.l %d7,%d1
 move.l %d1,%d4                         | ph
 bra.s .Lph
.Lfree:                                 | stopped: the keys must want what plays
 move.l PH(%a5),%d4
 move.l L16(%a5),%d0
 cmp.l %d0,%d4
 blt.s 1f
 move.l %d0,%d4
 subq.l #1,%d4
1:
 move.l G16(%a5),%d6
 addq.l #1,%d6
 tst.l W_OK(%a5)
 beq.w .Lnot
 move.l (%a5),%d0
 cmp.l W_KEYS(%a5),%d0
 bne.w .Lnot
 move.l N16(%a5),%d0
 cmp.l W_N16(%a5),%d0
 bne.w .Lnot
 move.l W_VAL(%a5),%d0
 cmp.l APPLIED(%a5),%d0
 bne.w .Lnot
.Lph:
 moveq #32,%d0
 cmp.l %d0,%d4
 blt.w .Lnot                            | a 16th in the block
 moveq #0,%d3                           | writes
 move.l V_TYPE(%a4),%d0
 moveq #V_LOOP,%d1
 cmp.l %d1,%d0
 bne.s 2f
 tst.l V_KEEP(%a4)                      | a loop is frozen unless it keeps
 beq.s 3f                               | recording (REV)
 bra.s 4f
2:
 moveq #V_TAPE,%d1
 cmp.l %d1,%d0
 bne.w .Lnot
4:
 tst.l A_NATIVE(%sp)
 beq.s 3f
 moveq #1,%d3
 move.l GAP(%a5),%d0
 or.l JLEFT(%a5),%d0
 bne.w .Lnot
3:
 move.l %d3,S_WRITES(%sp)
 movea.l A_RING(%sp),%a3
 move.l R_WRITE(%a3),%d5                | w0
 move.l V_TYPE(%a4),%d0
 moveq #V_LOOP,%d1
 cmp.l %d1,%d0
 bne.s .Ltape_check
 move.l V_O(%a4),%d0                    | a loop: its end not in the block
 moveq #32,%d1
 add.l %d0,%d1
 cmp.l V_L(%a4),%d1
 bge.w .Lnot
 move.l V_REV(%a4),%d1
 or.l V_HALF(%a4),%d1
 bne.s .Lcommit
 add.l V_S(%a4),%d0                     | forwards: one span, not across the ring's end
 cmpi.l #BR_CAPACITY,%d0
 bcs.s 5f
 subi.l #BR_CAPACITY,%d0
5:
 move.l #BR_CAPACITY-32,%d1
 cmp.l %d1,%d0
 bhi.w .Lnot
 bra.s .Lcommit
.Ltape_check:                           | HALF TIME: the writes stay ahead
 move.l %d5,%d0
 sub.l V_POS(%a4),%d0
 bcc.s 6f
 addi.l #BR_CAPACITY,%d0
6:
 addi.l #32,%d0
 cmpi.l #BR_CAPACITY-4096,%d0
 bhi.w .Lnot
.Lcommit:                               | from here on, what mu_block would do
 movea.l R_HISTORY(%a3),%a2
 move.l %a2,mu_ring_h
 move.l %d5,mu_wp
 move.l %d4,PH(%a5)
 move.l %d6,GNEXT(%a5)
 movea.l A_PCM(%sp),%a6
 tst.l %d3
 beq.s .Lunrecorded
 move.l %d5,%d0                         | the block into the ring
 lsl.l #3,%d0
 lea (%a2,%d0.l),%a1
 movea.l %a6,%a0
 moveq #15,%d0
7:
 movem.l (%a0),%d4-%d7
 movem.l %d4-%d7,(%a1)
 lea 16(%a0),%a0
 lea 16(%a1),%a1
 subq.l #1,%d0
 bpl.s 7b
 moveq #32,%d0                          | (movem used d5: w0 again from the ring)
 add.l R_WRITE(%a3),%d0
 cmpi.l #BR_CAPACITY,%d0
 bne.s 8f
 moveq #0,%d0
8:
 move.l %d0,R_WRITE(%a3)
 move.l %d0,mu_wp
 move.l #BR_CAPACITY,%d1
 move.l R_VALID(%a3),%d0
 cmp.l %d1,%d0
 bcc.s 9f
 addi.l #32,%d0
 move.l %d0,R_VALID(%a3)
9:
 move.l RECORDED(%a5),%d0
 cmp.l %d1,%d0
 bcc.s .Lvalid
 addi.l #32,%d0
 move.l %d0,RECORDED(%a5)
 bra.s .Lvalid
.Lunrecorded:
 moveq #1,%d0
 move.l %d0,GAP(%a5)
.Lvalid:
 move.l RECORDED(%a5),%d0
 move.l %d0,mu_valid
 move.l V_TYPE(%a4),%d0
 moveq #V_LOOP,%d1
 cmp.l %d1,%d0
 bne.w .Ltape
 move.l #65536,%d0                      | the loop's rate, as loop_rate() sets it
 move.l V_HALF(%a4),%d2
 beq.s 1f
 lsr.l #1,%d0
1:
 move.l %d0,V_RATE(%a4)
 move.l V_O(%a4),%d7                    | oo
 move.l V_S(%a4),%d6                    | s
 move.l V_REV(%a4),%d1
 or.l %d2,%d1
 bne.s .Lbent
 add.l %d7,%d6                          | forwards: a straight copy
 cmpi.l #BR_CAPACITY,%d6
 bcs.s 2f
 subi.l #BR_CAPACITY,%d6
2:
 lsl.l #3,%d6
 lea (%a2,%d6.l),%a0
 movea.l %a6,%a1
 moveq #15,%d0
3:
 movem.l (%a0),%d2-%d5
 movem.l %d2-%d5,(%a1)
 lea 16(%a0),%a0
 lea 16(%a1),%a1
 subq.l #1,%d0
 bpl.s 3b
 moveq #32,%d0
 add.l %d0,%d7
 bra.w .Lloop_end
.Lbent:                                 | backwards and/or at half speed, a frame at a time
 move.l V_REV(%a4),%d3                  | (writes is on the stack)
 move.l V_L(%a4),%d5
 subq.l #1,%d5                          | l - 1
 movea.l %a6,%a1
 moveq #31,%d4
.Lbent_frame:
 move.l %d7,%d0                         | step
 tst.l %d2
 beq.s 1f
 asr.l #1,%d0
1:
 tst.l %d3
 beq.s 2f
 neg.l %d0
 add.l %d5,%d0                          | l - 1 - step
2:
 add.l %d6,%d0                          | at = move(s, ...), never negative here
 cmpi.l #BR_CAPACITY,%d0
 bcs.s 3f
 subi.l #BR_CAPACITY,%d0
3:
 move.l %d0,%d1
 lsl.l #3,%d1
 lea (%a2,%d1.l),%a0
 tst.l %d2
 beq.s .Lbent_copy
 btst #0,%d7
 beq.s .Lbent_copy
 tst.l %d3                              | half way to the next frame read
 beq.s 4f
 subq.l #1,%d0                          | backwards: back(at, 1)
 bcc.s 5f
 move.l #BR_CAPACITY-1,%d0
 bra.s 5f
4:
 addq.l #1,%d0                          | forwards: wrap(at + 1)
 cmpi.l #BR_CAPACITY,%d0
 bne.s 5f
 moveq #0,%d0
5:
 lsl.l #3,%d0
 lea (%a2,%d0.l),%a3
 move.l (%a0)+,%d0
 asr.l #8,%d0
 asr.l #2,%d0
 move.l (%a3)+,%d1
 asr.l #8,%d1
 asr.l #2,%d1
 sub.l %d0,%d1
 asr.l #1,%d1
 add.l %d1,%d0
 lsl.l #8,%d0
 lsl.l #2,%d0
 move.l %d0,(%a1)+
 move.l (%a0),%d0
 asr.l #8,%d0
 asr.l #2,%d0
 move.l (%a3),%d1
 asr.l #8,%d1
 asr.l #2,%d1
 sub.l %d0,%d1
 asr.l #1,%d1
 add.l %d1,%d0
 lsl.l #8,%d0
 lsl.l #2,%d0
 move.l %d0,(%a1)+
 bra.s 6f
.Lbent_copy:
 move.l (%a0)+,(%a1)+
 move.l (%a0),(%a1)+
6:
 addq.l #1,%d7
 subq.l #1,%d4
 bpl.w .Lbent_frame
.Lloop_end:
 move.l %d7,V_O(%a4)
 move.l %d7,V_PI(%a4)
 clr.l V_PF(%a4)
 move.l V_L(%a4),%d0
 move.l %d0,V_PLEN(%a4)
 bra.w .Ltail
.Ltape:                                 | HALF TIME: the ring from pos at a constant speed
 move.l V_POS(%a4),%d5
 move.l V_FRAC(%a4),%d6
 move.l V_SPEED(%a4),%d7
 movea.l %a6,%a1
 moveq #31,%d4
.Ltape_frame:
 move.l %d5,%d0
 lsl.l #3,%d0
 lea (%a2,%d0.l),%a0
 move.l %d6,%d2
 lsr.l #7,%d2                           | f
 beq.s 3f
 move.l %d5,%d0                         | the next frame: wrap(pos + 1)
 addq.l #1,%d0
 cmpi.l #BR_CAPACITY,%d0
 bne.s 1f
 moveq #0,%d0
1:
 lsl.l #3,%d0
 lea (%a2,%d0.l),%a3
 moveq #1,%d3
2:
 move.l (%a0)+,%d0
 asr.l #8,%d0
 asr.l #2,%d0
 move.l (%a3)+,%d1
 asr.l #8,%d1
 asr.l #2,%d1
 sub.l %d0,%d1
 muls.l %d2,%d1
 asr.l #8,%d1
 asr.l #1,%d1
 add.l %d1,%d0
 lsl.l #8,%d0
 lsl.l #2,%d0
 move.l %d0,(%a1)+
 subq.l #1,%d3
 bpl.s 2b
 bra.s 4f
3:
 move.l (%a0)+,(%a1)+
 move.l (%a0),(%a1)+
4:
 add.l %d7,%d6                          | frac += speed; pos = wrap(pos + frac >> 16)
 move.l %d6,%d0
 clr.w %d0
 swap %d0
 add.l %d0,%d5
 cmpi.l #BR_CAPACITY,%d5
 bcs.s 5f
 subi.l #BR_CAPACITY,%d5
5:
 andi.l #0xffff,%d6
 subq.l #1,%d4
 bpl.s .Ltape_frame
 move.l %d5,V_POS(%a4)
 move.l %d6,V_FRAC(%a4)
.Ltail:
 move.l 248(%a6),%d0
 move.l %d0,LAST_L(%a5)
 move.l %d0,OUT_L(%a5)
 move.l 252(%a6),%d0
 move.l %d0,LAST_R(%a5)
 move.l %d0,OUT_R(%a5)
 move.l PH(%a5),%d0
 moveq #32,%d1
 sub.l %d1,%d0
 move.l %d0,PH(%a5)
 move.l S_WRITES(%sp),%d0
 bra.s .Lout
.Lnot:
 moveq #-1,%d0
.Lout:
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 48(%sp),%sp
 rts
.size mu_steady,.-mu_steady
