/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's micro benchmark (a measurement build only: GR_BENCH 1 in
 * grain-test.h, with GR_PROFILE 1; audio.c includes this file). Every fourth
 * block, at the first SP GRAIN render, it times small kernels with the DMA
 * timer System info runs, and the odd tracks' marks show their mean in timer
 * ticks over GB_RUNS runs (page.c). A tick is two cycles; Z, the timing's
 * own cost, is in every value.
 *
 *   A 256 addq (calibration)                Z an empty call
 *   G one grain's job of 32 frames, mono, interpolating (grains.s)
 *   H the same with grains.s's previous order (gb_old_mm below)
 *   F, E the same two with whole-frame steps
 *   D, B the same two for a grain on both sides (PAN), interpolating
 *   O 32 x (muls.l and three independent addq)   L 32 dependent muls.l
 *   U 32 x (load, then add its value)   Y the same with one addq between
 *   T 32 x (addq to an index, then a load through it)   N the same, two addq between
 *   C G's job from a cold sample (a DDR line it has not read for 64 runs)
 *
 * Measured on the unit with the previous kernels (the first bench bank):
 * 1 tick = 2 cycles; empty call 54 cycles; a load from a warm DDR line about
 * 1 cycle, from SRAM about 1; a cold DDR line about 27 cycles in a row, 38
 * apart; add.l to SRAM 2.3; muls.w 3.1, muls.l 3.7 (four chains: no faster);
 * a random branch about 4.5 more than a predicted one; one grain's job of 32
 * frames, interpolating, 880 cycles warm, 1,050 cold; whole-frame 490.
 */
#define GB_MAGIC 0x4245u                 /* "BE": the bench in a track's marks (word 15) */
#define GB_RUNS 256u
#define GB_EVERY 4u
enum {GB_A,GB_Z,GB_G,GB_H,GB_F,GB_E,GB_D,GB_B,GB_O,GB_L,GB_U,GB_Y,GB_T,GB_N,GB_C,GB_COUNT};
void gb_add(const void *),gb_empty(const void *),gb_overlap(const void *),gb_mull(const void *);
void gb_use(const void *),gb_use_gap(const void *),gb_index(const void *),gb_index_gap(const void *);
void gb_old_mm(const grain_s16 *,struct grain_job *,grain_u32),gb_old_ms(const grain_s16 *,struct grain_job *,grain_u32);
__asm__(".text\n"
"\t.even\n\t.globl gb_add\ngb_add:\n\tmoveq #0,%d0\n\t.rept 256\n\taddq.l #1,%d0\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_empty\ngb_empty:\n\trts\n"
"\t.even\n\t.globl gb_overlap\ngb_overlap:\n\tmoveq #3,%d0\n\tmoveq #5,%d1\n\t.rept 32\n\tmuls.l %d1,%d0\n\taddq.l #1,%a1\n\taddq.l #1,%a1\n\taddq.l #1,%a1\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_mull\ngb_mull:\n\tmoveq #3,%d0\n\tmoveq #5,%d1\n\t.rept 32\n\tmuls.l %d1,%d0\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_use\ngb_use:\n\tmovea.l 4(%sp),%a0\n\tmoveq #0,%d1\n\t.rept 32\n\tmvs.w (%a0),%d0\n\tadd.l %d0,%d1\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_use_gap\ngb_use_gap:\n\tmovea.l 4(%sp),%a0\n\tmoveq #0,%d1\n\t.rept 32\n\tmvs.w (%a0),%d0\n\taddq.l #1,%a1\n\tadd.l %d0,%d1\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_index\ngb_index:\n\tmovea.l 4(%sp),%a0\n\tmoveq #0,%d0\n\t.rept 32\n\taddq.l #2,%d0\n\tmvs.w (%a0,%d0.l),%d1\n\t.endr\n\trts\n"
"\t.even\n\t.globl gb_index_gap\ngb_index_gap:\n\tmovea.l 4(%sp),%a0\n\tmoveq #0,%d0\n\t.rept 32\n\taddq.l #2,%d0\n\taddq.l #1,%a1\n\taddq.l #1,%a1\n\tmvs.w (%a0,%d0.l),%d1\n\t.endr\n\trts\n"
/* grains.s's job lists before the frame was reordered (mm and ms) */
".macro gbo_mono\n mvs.w (%a0,%d0.l*2),%d4\n mvs.w 2(%a0,%d0.l*2),%d5\n sub.l %d4,%d5\n move.l %d1,%d2\n swap %d2\n lsr.l #1,%d2\n"
" muls.l %d2,%d5\n asr.l #8,%d5\n asr.l #7,%d5\n add.l %d4,%d5\n.endm\n"
".macro gbo_mono_int\n mvs.w (%a0,%d0.l*2),%d5\n.endm\n"
".macro gbo_one\n muls.w %d6,%d5\n add.l %d5,(%a1)+\n add.l %a5,%d6\n.endm\n"
".macro gbo_both\n move.l %d5,%d4\n muls.w %d6,%d5\n add.l %d5,(%a1)+\n muls.w %d7,%d4\n add.l %d4,(%a2)+\n add.l %a5,%d6\n add.l %a6,%d7\n.endm\n"
".macro gbo_fn name,out\n.balignw 4,0x4e71\n.globl \\name\n\\name:\n lea -44(%sp),%sp\n movem.l %d2-%d7/%a2-%a6,(%sp)\n tst.l 56(%sp)\n beq 9f\n"
"0:\n movea.l 52(%sp),%a1\n movea.l 48(%sp),%a0\n move.l (%a1),%d0\n move.l 4(%a1),%d1\n swap %d1\n move.l 8(%a1),%d3\n move.l %d3,%d2\n"
" swap %d2\n clr.w %d2\n movea.l %d2,%a4\n swap %d3\n ext.l %d3\n move.l 12(%a1),%d4\n movea.l 20(%a1),%a2\n move.l 24(%a1),%d6\n"
" movea.l 28(%a1),%a5\n move.l 32(%a1),%d7\n movea.l 36(%a1),%a6\n movea.l 16(%a1),%a1\n lea (%a1,%d4.l*4),%a3\n move.l %a4,%d5\n or.l %d1,%d5\n bne 3f\n"
" btst #0,%d4\n beq 2f\n gbo_mono_int\n \\out\n add.l %d3,%d0\n2:\n cmpa.l %a3,%a1\n beq 8f\n"
"1:\n gbo_mono_int\n \\out\n add.l %d3,%d0\n gbo_mono_int\n \\out\n add.l %d3,%d0\n cmpa.l %a3,%a1\n bne 1b\n bra 8f\n"
"3:\n btst #0,%d4\n beq 4f\n gbo_mono\n \\out\n add.l %a4,%d1\n addx.l %d3,%d0\n4:\n cmpa.l %a3,%a1\n beq 8f\n"
"5:\n gbo_mono\n \\out\n add.l %a4,%d1\n addx.l %d3,%d0\n gbo_mono\n \\out\n add.l %a4,%d1\n addx.l %d3,%d0\n cmpa.l %a3,%a1\n bne 5b\n"
"8:\n movea.l 52(%sp),%a1\n move.l %d0,(%a1)\n swap %d1\n move.l %d1,4(%a1)\n lea 40(%a1),%a1\n move.l %a1,52(%sp)\n subq.l #1,56(%sp)\n bne 0b\n"
"9:\n movem.l (%sp),%d2-%d7/%a2-%a6\n lea 44(%sp),%sp\n rts\n.endm\n"
" gbo_fn gb_old_mm,gbo_one\n gbo_fn gb_old_ms,gbo_both\n");

static int gb_ring[8192] __attribute__((aligned(16)));           /* 32 KiB of DDR: the cold lines */
static short gb_warm[256] __attribute__((aligned(16)));
static unsigned gb_sum[GB_COUNT],gb_runs,gb_blocks,gb_chunk;
static unsigned short gb_shown[16];
static unsigned gb_time(void (*k)(const void *),const void *p)
{
    unsigned a=GR_CLOCK;
    k(p);
    return GR_CLOCK-a;
}
/* One grain's job of 32 frames from frame 8 of p, gain 0 (it adds nothing):
 * one side, or both (the stereo engine's scratch, free in a render). */
static unsigned gb_job(void (*f)(const grain_s16 *,struct grain_job *,grain_u32),const short *p,unsigned step,int both)
{
    struct grain_job j;unsigned a;
    j.i=8;j.f=0;j.step=(int)step;j.n=32;j.l=GR_ACC_L;j.r=both?GR_ACC_R:0;j.gl=0;j.dgl=0;j.gr=0;j.dgr=0;
    a=GR_CLOCK;
    f(p,&j,1);
    return GR_CLOCK-a;
}
#define GB_STEP7 0x17f9eu                /* +7 semitones: interpolating */
#define GB_TWICE(k,f) (f,gb_sum[k]+=(f))      /* once untimed (code and a warm buffer in the caches), then timed */
/* At a block's first SP GRAIN render, before its accumulators are cleared. */
static void grain_bench(void)
{
    unsigned k,c,s;
    const char *ring=(const char *)gb_ring;
    if(++gb_blocks<GB_EVERY)return;
    gb_blocks=0;
    c=gb_chunk++;
    GB_TWICE(GB_A,gb_time(gb_add,0));
    GB_TWICE(GB_Z,gb_time(gb_empty,0));
    GB_TWICE(GB_G,gb_job(grain_jobs_mm,gb_warm,GB_STEP7,0));
    GB_TWICE(GB_H,gb_job(gb_old_mm,gb_warm,GB_STEP7,0));
    GB_TWICE(GB_F,gb_job(grain_jobs_mm,gb_warm,0x10000u,0));
    GB_TWICE(GB_E,gb_job(gb_old_mm,gb_warm,0x10000u,0));
    GB_TWICE(GB_D,gb_job(grain_jobs_ms,gb_warm,GB_STEP7,1));
    GB_TWICE(GB_B,gb_job(gb_old_ms,gb_warm,GB_STEP7,1));
    GB_TWICE(GB_O,gb_time(gb_overlap,0));
    GB_TWICE(GB_L,gb_time(gb_mull,0));
    GB_TWICE(GB_U,gb_time(gb_use,gb_warm));
    GB_TWICE(GB_Y,gb_time(gb_use_gap,gb_warm));
    GB_TWICE(GB_T,gb_time(gb_index,gb_warm));
    GB_TWICE(GB_N,gb_time(gb_index_gap,gb_warm));
    /* the code warmed on another chunk; this one's lines came last 32 runs ago */
    gb_job(grain_jobs_mm,(const short *)(ring+((c+16u)&31u)*1024u),GB_STEP7,0);
    gb_sum[GB_C]+=gb_job(grain_jobs_mm,(const short *)(ring+(c&31u)*1024u),GB_STEP7,0);
    if(++gb_runs<GB_RUNS)return;
    for(k=0;k<GB_COUNT;k++){s=gb_sum[k]/GB_RUNS;gb_shown[k]=(unsigned short)(s>32767u?32767u:s);gb_sum[k]=0;}
    gb_shown[15]=GB_MAGIC;
    gb_runs=0;
}
