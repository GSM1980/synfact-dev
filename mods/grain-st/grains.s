| SPDX-License-Identifier: GPL-2.0-or-later
| SP GRAIN's four runs (engine.h): n frames of one grain, every read inside
| the sample (engine.c's fast_count). The same arithmetic as engine.c's C
| runs (grain_run_*_c), word for word (tests/test_grain_st_cfbench.py
| --check compares them on the target):
|   mono    s = a + ((b - a) x (f >> 1) >> 15)
|   stereo  A = L + R, B the next frame's; s = (A + ((B - A) x (f >> 3) >> 13)) >> 1
|   l += s x gl (muls.w, 16 x 16 bits), gl += dgl; r likewise
|   f + step: the fraction kept in the high half of d1, its carry (X) and the
|   step's integer part added to i in one addx.
| void grain_run_xx(const short *p, struct grain_cursor *c, int *l, int *r,
|                   unsigned n, int gl, int dgl, int gr, int dgr)   (n > 0)
| Registers: d0 i, d1 f << 16, d2 scratch, d3 the step's integer part,
| d4 d5 the sample, d6 gl, d7 gr; a0 p, a1 l, a2 r, a3 l's end, a4 the step's
| fraction << 16, a5 dgl, a6 dgr. No EMAC: the caller's MACSR and accumulators
| are left as they are.
.text
.macro grain_enter
 lea -44(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 movea.l 48(%sp),%a0
 movea.l 52(%sp),%a1
 move.l (%a1),%d0
 move.l 4(%a1),%d1
 swap %d1
 move.l 8(%a1),%d3
 move.l %d3,%d2
 swap %d2
 clr.w %d2
 movea.l %d2,%a4
 swap %d3
 ext.l %d3
 movea.l 56(%sp),%a1
 movea.l 60(%sp),%a2
 move.l 64(%sp),%d4
 lea (%a1,%d4.l*4),%a3
 move.l 68(%sp),%d6
 movea.l 72(%sp),%a5
 move.l 76(%sp),%d7
 movea.l 80(%sp),%a6
.endm
.macro grain_leave
 movea.l 52(%sp),%a1
 move.l %d0,(%a1)
 swap %d1
 move.l %d1,4(%a1)
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 44(%sp),%sp
 rts
.endm
| The order inside a frame is the unit's (bench.c, a bench build): the cursor
| moves on as soon as the frame's reads are issued, so that the next frame's
| index is ready when its loads need it, and a gain's slope is added while the
| multiply that reads it runs. Every value is the one the plain order gives.
| s in d5 from a mono sample; the cursor moved on
.macro grain_mono
 mvs.w (%a0,%d0.l*2),%d4
 mvs.w 2(%a0,%d0.l*2),%d5
 move.l %d1,%d2
 add.l %a4,%d1
 addx.l %d3,%d0
 sub.l %d4,%d5
 swap %d2
 lsr.l #1,%d2
 muls.l %d2,%d5
 asr.l #8,%d5
 asr.l #7,%d5
 add.l %d4,%d5
.endm
| One side only (mm, sm): d7, free there, holds the product's shift (15 mono,
| 13 stereo) and one asr by it replaces the two by constants (at most 8 each).
.macro grain_mono1
 mvs.w (%a0,%d0.l*2),%d4
 mvs.w 2(%a0,%d0.l*2),%d5
 move.l %d1,%d2
 add.l %a4,%d1
 addx.l %d3,%d0
 sub.l %d4,%d5
 swap %d2
 lsr.l #1,%d2
 muls.l %d2,%d5
 asr.l %d7,%d5
 add.l %d4,%d5
.endm
.macro grain_stereo1
 mvs.w (%a0,%d0.l*4),%d4
 mvs.w 4(%a0,%d0.l*4),%d5
 mvs.w 2(%a0,%d0.l*4),%d2
 add.l %d2,%d4
 mvs.w 6(%a0,%d0.l*4),%d2
 add.l %d2,%d5
 move.l %d1,%d2
 add.l %a4,%d1
 addx.l %d3,%d0
 sub.l %d4,%d5
 swap %d2
 lsr.l #3,%d2
 muls.l %d2,%d5
 asr.l %d7,%d5
 add.l %d4,%d5
 asr.l #1,%d5
.endm
| s in d5 from a stereo sample (L + R, interpolated, halved); the cursor moved on
.macro grain_stereo
 mvs.w (%a0,%d0.l*4),%d4
 mvs.w 4(%a0,%d0.l*4),%d5
 mvs.w 2(%a0,%d0.l*4),%d2
 add.l %d2,%d4
 mvs.w 6(%a0,%d0.l*4),%d2
 add.l %d2,%d5
 move.l %d1,%d2
 add.l %a4,%d1
 addx.l %d3,%d0
 sub.l %d4,%d5
 swap %d2
 lsr.l #3,%d2
 muls.l %d2,%d5
 asr.l #8,%d5
 asr.l #5,%d5
 add.l %d4,%d5
 asr.l #1,%d5
.endm
.macro grain_one
 muls.w %d6,%d5
 add.l %a5,%d6
 add.l %d5,(%a1)+
.endm
.macro grain_both
 move.l %d5,%d4
 muls.w %d6,%d5
 add.l %a5,%d6
 muls.w %d7,%d4
 add.l %d5,(%a1)+
 add.l %a6,%d7
 add.l %d4,(%a2)+
.endm
.macro grain_next
 cmpa.l %a3,%a1
.endm

| Whole-frame steps (unity pitch, octaves) from a whole frame: the fraction
| stays 0, so s is the frame itself (mono a; stereo A >> 1), which is what
| the interpolating runs give there, word for word; the cursor adds the
| integer step alone. The engine takes these when f and the step's fraction
| are both 0.
.macro grain_mono_int
 mvs.w (%a0,%d0.l*2),%d5
 add.l %d3,%d0
.endm
.macro grain_stereo_int
 mvs.w (%a0,%d0.l*4),%d5
 mvs.w 2(%a0,%d0.l*4),%d2
 add.l %d3,%d0
 add.l %d2,%d5
 asr.l #1,%d5
.endm
.macro grain_next_int
 cmpa.l %a3,%a1
.endm

.balignw 4,0x4e71
.globl grain_whole_mm
grain_whole_mm:
 grain_enter
1:
 grain_mono_int
 grain_one
 grain_next_int
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_whole_ms
grain_whole_ms:
 grain_enter
1:
 grain_mono_int
 grain_both
 grain_next_int
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_whole_sm
grain_whole_sm:
 grain_enter
1:
 grain_stereo_int
 grain_one
 grain_next_int
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_whole_ss
grain_whole_ss:
 grain_enter
1:
 grain_stereo_int
 grain_both
 grain_next_int
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_run_mm
grain_run_mm:
 grain_enter
 moveq #15,%d7
1:
 grain_mono1
 grain_one
 grain_next
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_run_ms
grain_run_ms:
 grain_enter
1:
 grain_mono
 grain_both
 grain_next
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_run_sm
grain_run_sm:
 grain_enter
 moveq #13,%d7
1:
 grain_stereo1
 grain_one
 grain_next
 bne.s 1b
 grain_leave

.balignw 4,0x4e71
.globl grain_run_ss
grain_run_ss:
 grain_enter
1:
 grain_stereo
 grain_both
 grain_next
 bne.s 1b
 grain_leave

| ---------------------------------------------------------------------------
| The block's jobs (engine.h struct grain_job, 40 bytes: i, f, step, n, l, r,
| gl, dgl, gr, dgr): every grain whose block stays inside the sample, in one
| call, registers saved once. Each job takes the whole-frame loop when f and
| the step's fraction are 0, else the interpolating one, both unrolled by
| two (an odd n takes one frame first). The same words as the runs above and
| as engine.c's grain_jobs_c (tests/test_grain_st_cfbench.py checks it on the
| target). i and f go back into the job.
| void grain_jobs_xx(const short *p, struct grain_job *jobs, unsigned count)
| Stack after the saves: 48 p, 52 jobs (the current one), 56 jobs left.
.macro grain_job_fn name,fetch,fetch_int,out,shift
.balignw 4,0x4e71
.globl \name
\name:
 lea -44(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 tst.l 56(%sp)
 beq 9f
0:
 movea.l 52(%sp),%a1
 movea.l 48(%sp),%a0
 move.l (%a1),%d0
 move.l 4(%a1),%d1
 swap %d1
 move.l 8(%a1),%d3
 move.l %d3,%d2
 swap %d2
 clr.w %d2
 movea.l %d2,%a4
 swap %d3
 ext.l %d3
 move.l 12(%a1),%d4
 movea.l 20(%a1),%a2
 move.l 24(%a1),%d6
 movea.l 28(%a1),%a5
 move.l 32(%a1),%d7
 movea.l 36(%a1),%a6
 .if \shift
 moveq #\shift,%d7
 .endif
 movea.l 16(%a1),%a1
 lea (%a1,%d4.l*4),%a3
 move.l %a4,%d5
 or.l %d1,%d5
 bne 3f
| whole-frame steps
 btst #0,%d4
 beq 2f
 \fetch_int
 \out
2:
 cmpa.l %a3,%a1
 beq 8f
1:
 \fetch_int
 \out
 \fetch_int
 \out
 cmpa.l %a3,%a1
 bne 1b
 bra 8f
| interpolating
3:
 btst #0,%d4
 beq 4f
 \fetch
 \out
4:
 cmpa.l %a3,%a1
 beq 8f
5:
 \fetch
 \out
 \fetch
 \out
 cmpa.l %a3,%a1
 bne 5b
8:
 movea.l 52(%sp),%a1
 move.l %d0,(%a1)
 swap %d1
 move.l %d1,4(%a1)
 lea 40(%a1),%a1
 move.l %a1,52(%sp)
 subq.l #1,56(%sp)
 bne 0b
9:
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 44(%sp),%sp
 rts
.endm
 grain_job_fn grain_jobs_mm,grain_mono1,grain_mono_int,grain_one,15
 grain_job_fn grain_jobs_ms,grain_mono,grain_mono_int,grain_both,0
 grain_job_fn grain_jobs_sm,grain_stereo1,grain_stereo_int,grain_one,13
 grain_job_fn grain_jobs_ss,grain_stereo,grain_stereo_int,grain_both,0
