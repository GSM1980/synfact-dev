/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "trx-kernels.h"
#include "../voices/md-native.h"

#if defined(MD_ST_TARGET) && defined(MD_EMAC) && !defined(MD_ST_NO_NATIVE) && !defined(MD_ST_EXACT)
uint32_t md_trx_workspace[128] __attribute__((aligned(16)));
uint32_t md_trx_auxiliary[128] __attribute__((aligned(16)));
#endif

static inline void md_trx_metal_edge(uint32_t *mask, int32_t events[32], unsigned at, int32_t change)
{
    const uint32_t bit = 0x80000000u >> at;
    if (*mask & bit) events[at] += change;
    else events[at] = change;
    *mask |= bit;
}

/* A square changes at most twice in this block. Sum only at the edges.
 * The caller supplies signed changes for its current control values. */
void md_trx_metal_prepare(struct md_trx_edges *edges, uint32_t cursors[6],
                         int32_t value, const int32_t rises[6])
{
    static const unsigned periods[6] = {114, 102, 86, 80, 58, 52};
    static const unsigned transitions[6] = {72, 51, 43, 40, 29, 26};
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const unsigned cursor = cursors[i], period = periods[i], edge = transitions[i];
        const int32_t rise = rises[i];
        const unsigned starts_high = cursor < edge;
        if (starts_high) value += rise;
        const unsigned first = (starts_high ? edge : period) - cursor;
        if (first < 32u) {
            const int32_t change = starts_high ? -rise : rise;
            md_trx_metal_edge(&mask, edges->changes, first, change);
            const unsigned second = first + (starts_high ? period - edge : edge);
            if (second < 32u) md_trx_metal_edge(&mask, edges->changes, second, -change);
        }
        const unsigned next = cursor + 32u;
        cursors[i] = next >= period ? next - period : next;
    }
    edges->value = value;
    edges->mask = mask;
}

#ifdef MD_EMAC
/* The three filters' loops, in assembly: their constants stay in registers and
 * two samples are unrolled, so that the histories change names and are not moved.
 * The histories are 24-bit words in the upper bits, the EMAC's operand format. A
 * word is saturated only if it changes when it is shifted up and back (.Lsat*, out
 * of the loop). A difference is kept negated, so that one subtraction makes it in
 * the register of the older word. tests/test_md_st_same.py compares the result. */
void md_trx_cascade_run(const uint32_t *input, uint32_t *output, uint32_t h[6], int32_t cs, int32_t cf);
void md_trx_cascade_exact_run(const uint32_t *input, uint32_t *output, uint32_t h[6], int32_t cs, int32_t cf);
void md_trx_difference_run(const uint32_t *input, uint32_t *output, uint32_t h[4], int32_t cs, int32_t cf);
__asm__ (
"    .text\n"
/* \v: the word; \x: gets it in the upper bits; \t: gets the word, saturated */
"    .macro md_trx_fit v,x,t,name\n"
"    move.l \\v,\\x\n    lsl.l #8,\\x\n    move.l \\x,\\t\n    asr.l #8,\\t\n"
"    cmp.l \\v,\\t\n    bne.w .Lsat\\name\n"
".Lfit\\name:\n"
"    .endm\n"
"    .macro md_trx_unfit v,x,t,name\n"
".Lsat\\name: add.l \\v,\\v\n    subx.l \\v,\\v\n    eori.l #0x7fffff,\\v\n"
"    move.l \\v,\\t\n    move.l \\v,\\x\n    lsl.l #8,\\x\n    bra.w .Lfit\\name\n"
"    .endm\n"

"    .macro md_trx_lowpass_step f0,f1,y0,y1,n\n"
"    mac.l %a2,\\f0,(%a0),%d0,%acc0\n    mac.l %a3,\\f1,%acc0\n"
"    lsl.l #8,%d0\n    mac.l %a4,%d0,%acc0\n"
"    movclr.l %acc0,%d1\n    asr.l #5,%d1\n"
"    md_trx_fit %d1,\\f0,%d0,lf\\n\n"
"    mac.l %a2,\\y0,%acc0\n    mac.l %a3,\\y1,%acc0\n    mac.l %a4,\\f0,%acc0\n"
"    movclr.l %acc0,%d1\n    asr.l #5,%d1\n"
"    md_trx_fit %d1,\\y0,%d0,ly\\n\n"
"    and.l %d6,%d0\n    move.l %d0,(%a0)+\n"
"    .endm\n"
"    .balignw 16,0x4e71\n    .globl md_trx_lowpass_run\n    .type md_trx_lowpass_run,@function\n"
"md_trx_lowpass_run:\n"
"    lea -32(%sp),%sp\n    movem.l %d2-%d6/%a2-%a4,(%sp)\n"
"    movea.l 36(%sp),%a0\n    movea.l 40(%sp),%a1\n    movem.l 44(%sp),%a2-%a4\n"
"    movem.l (%a1),%d2-%d5\n    lsl.l #8,%d2\n    lsl.l #8,%d3\n    lsl.l #8,%d4\n    lsl.l #8,%d5\n"
"    move.l #0xffffff,%d6\n    movea.l 56(%sp),%a1\n"
"1: md_trx_lowpass_step %d2,%d3,%d4,%d5,0\n"
"    md_trx_lowpass_step %d3,%d2,%d5,%d4,1\n"
"    cmpa.l %a1,%a0\n    bne.w 1b\n"
"    movea.l 40(%sp),%a1\n    lsr.l #8,%d2\n    lsr.l #8,%d3\n    lsr.l #8,%d4\n    lsr.l #8,%d5\n"
"    movem.l %d2-%d5,(%a1)\n    movem.l (%sp),%d2-%d6/%a2-%a4\n    lea 32(%sp),%sp\n    rts\n"
"    md_trx_unfit %d1,%d2,%d0,lf0\n"
"    md_trx_unfit %d1,%d4,%d0,ly0\n"
"    md_trx_unfit %d1,%d3,%d0,lf1\n"
"    md_trx_unfit %d1,%d5,%d0,ly1\n"
"    .size md_trx_lowpass_run,.-md_trx_lowpass_run\n"

/* \p: the last input, \n: the one before it less that; \g, \m: the same of the
 * first stage. After a step each pair has changed names. */
"    .macro md_trx_cascade_step f0,f1,y0,y1,p,n,g,m,k\n"
"    mac.l %a2,\\f0,(%a0)+,%d0,%acc0\n    lsl.l #8,%d0\n    asr.l #8,%d0\n"
"    mac.l %a3,\\f1,%acc0\n    sub.l %d0,\\p\n    movclr.l %acc0,%d1\n    asr.l #5,%d1\n"
"    add.l \\n,%d1\n    move.l %d0,\\n\n    sub.l \\p,%d1\n"
"    md_trx_fit %d1,\\f0,%d0,cf\\k\n"
"    mac.l %a2,\\y0,%acc0\n    mac.l %a3,\\y1,%acc0\n    sub.l %d1,\\g\n"
"    movclr.l %acc0,%d0\n    asr.l #5,%d0\n"
"    add.l \\m,%d0\n    move.l %d1,\\m\n    sub.l \\g,%d0\n"
"    md_trx_fit %d0,\\y0,%d1,cy\\k\n"
"    and.l %d6,%d1\n    move.l %d1,(%a1)+\n"
"    .endm\n"
"    .balignw 16,0x4e71\n    .globl md_trx_cascade_run\n    .type md_trx_cascade_run,@function\n"
"md_trx_cascade_run:\n"
"    lea -48(%sp),%sp\n    movem.l %d2-%d7/%a2-%a6,4(%sp)\n"
"    movem.l 52(%sp),%a0-%a4\n"
"    movem.l (%a2),%d2-%d7\n    lsl.l #8,%d2\n    lsl.l #8,%d3\n    lsl.l #8,%d4\n    lsl.l #8,%d5\n"
"    lsl.l #8,%d6\n    asr.l #8,%d6\n    lsl.l #8,%d7\n    asr.l #8,%d7\n"
"    movea.l %a3,%a2\n    movea.l %a4,%a3\n"
"    movea.l %d6,%a4\n    movea.l %d7,%a5\n    suba.l %a4,%a5\n"
"    move.l %d2,%d0\n    asr.l #8,%d0\n    movea.l %d0,%a6\n"
"    move.l %d3,%d7\n    asr.l #8,%d7\n    sub.l %a6,%d7\n"
"    move.l #0xffffff,%d6\n    lea 128(%a1),%a1\n    move.l %a1,(%sp)\n    lea -128(%a1),%a1\n"
"1: md_trx_cascade_step %d3,%d2,%d5,%d4,%a4,%a5,%a6,%d7,0\n"
"    md_trx_cascade_step %d2,%d3,%d4,%d5,%a5,%a4,%d7,%a6,1\n"
"    cmpa.l (%sp),%a1\n    bne.w 1b\n"
"    movea.l 60(%sp),%a2\n    lsr.l #8,%d2\n    lsr.l #8,%d3\n    lsr.l #8,%d4\n    lsr.l #8,%d5\n"
"    move.l %a4,%d0\n    move.l %a5,%d7\n    add.l %d0,%d7\n    and.l %d6,%d0\n    and.l %d6,%d7\n    move.l %d0,%d6\n"
"    movem.l %d2-%d7,(%a2)\n    movem.l 4(%sp),%d2-%d7/%a2-%a6\n    lea 48(%sp),%sp\n    rts\n"
"    md_trx_unfit %d1,%d3,%d0,cf0\n"
"    md_trx_unfit %d0,%d5,%d1,cy0\n"
"    md_trx_unfit %d1,%d2,%d0,cf1\n"
"    md_trx_unfit %d0,%d4,%d1,cy1\n"
"    .size md_trx_cascade_run,.-md_trx_cascade_run\n"

/* The same with floor((sum of the two products) / 2^22) itself: a read is short only
 * where its low five bits are ones, and then the products' own low words tell (.Lcu*). */
"    .macro md_trx_floor22 v,name\n"
"    moveq #-32,%d6\n    or.l \\v,%d6\n    addq.l #1,%d6\n    beq.w .Lcu\\name\n"
".Lcv\\name: asr.l #5,\\v\n"
"    .endm\n"
"    .macro md_trx_floor22_low v,t,old,recent,name\n"
".Lcu\\name: move.l \\t,56(%sp)\n"
"    move.l \\old,%d6\n    asr.l #8,%d6\n    muls.l 48(%sp),%d6\n"
"    move.l \\recent,\\t\n    asr.l #8,\\t\n    muls.l 52(%sp),\\t\n    add.l \\t,%d6\n"
"    move.l \\v,\\t\n    lsl.l #8,\\t\n    lsl.l #8,\\t\n    lsl.l #1,\\t\n    sub.l \\t,%d6\n"
"    clr.w %d6\n    swap %d6\n    lsr.l #1,%d6\n    add.l %d6,\\v\n"
"    move.l 56(%sp),\\t\n    bra.w .Lcv\\name\n"
"    .endm\n"
"    .macro md_trx_cascade_exact_step f0,f1,y0,y1,p,n,g,m,k\n"
"    mac.l %a2,\\f0,(%a0)+,%d0,%acc0\n    lsl.l #8,%d0\n    asr.l #8,%d0\n"
"    mac.l %a3,\\f1,%acc0\n    sub.l %d0,\\p\n    movclr.l %acc0,%d1\n"
"    md_trx_floor22 %d1,f\\k\n"
"    add.l \\n,%d1\n    move.l %d0,\\n\n    sub.l \\p,%d1\n"
"    md_trx_fit %d1,\\f0,%d0,ef\\k\n"
"    mac.l %a2,\\y0,%acc0\n    mac.l %a3,\\y1,%acc0\n    sub.l %d1,\\g\n"
"    movclr.l %acc0,%d0\n"
"    md_trx_floor22 %d0,y\\k\n"
"    add.l \\m,%d0\n    move.l %d1,\\m\n    sub.l \\g,%d0\n"
"    md_trx_fit %d0,\\y0,%d1,ey\\k\n"
"    move.l \\y0,%d1\n    lsr.l #8,%d1\n    move.l %d1,(%a1)+\n"
"    .endm\n"
"    .balignw 16,0x4e71\n    .globl md_trx_cascade_exact_run\n    .type md_trx_cascade_exact_run,@function\n"
"md_trx_cascade_exact_run:\n"
"    lea -60(%sp),%sp\n    movem.l %d2-%d7/%a2-%a6,4(%sp)\n"
"    movem.l 64(%sp),%a0-%a4\n"
"    movem.l (%a2),%d2-%d7\n    lsl.l #8,%d2\n    lsl.l #8,%d3\n    lsl.l #8,%d4\n    lsl.l #8,%d5\n"
"    lsl.l #8,%d6\n    asr.l #8,%d6\n    lsl.l #8,%d7\n    asr.l #8,%d7\n"
"    movea.l %a3,%a2\n    movea.l %a4,%a3\n"
"    move.l %a2,%d0\n    asr.l #6,%d0\n    move.l %d0,48(%sp)\n    move.l %a3,%d0\n    asr.l #6,%d0\n    move.l %d0,52(%sp)\n"
"    movea.l %d6,%a4\n    movea.l %d7,%a5\n    suba.l %a4,%a5\n"
"    move.l %d2,%d0\n    asr.l #8,%d0\n    movea.l %d0,%a6\n"
"    move.l %d3,%d7\n    asr.l #8,%d7\n    sub.l %a6,%d7\n"
"    lea 128(%a1),%a1\n    move.l %a1,(%sp)\n    lea -128(%a1),%a1\n"
"1: md_trx_cascade_exact_step %d3,%d2,%d5,%d4,%a4,%a5,%a6,%d7,0\n"
"    md_trx_cascade_exact_step %d2,%d3,%d4,%d5,%a5,%a4,%d7,%a6,1\n"
"    cmpa.l (%sp),%a1\n    bne.w 1b\n"
"    movea.l 72(%sp),%a2\n    lsr.l #8,%d2\n    lsr.l #8,%d3\n    lsr.l #8,%d4\n    lsr.l #8,%d5\n"
"    move.l %a4,%d6\n    move.l %a5,%d7\n    add.l %d6,%d7\n    and.l #0xffffff,%d6\n    and.l #0xffffff,%d7\n"
"    movem.l %d2-%d7,(%a2)\n    movem.l 4(%sp),%d2-%d7/%a2-%a6\n    lea 60(%sp),%sp\n    rts\n"
"    md_trx_floor22_low %d1,%d0,%d3,%d2,f0\n"
"    md_trx_floor22_low %d0,%d1,%d5,%d4,y0\n"
"    md_trx_floor22_low %d1,%d0,%d2,%d3,f1\n"
"    md_trx_floor22_low %d0,%d1,%d4,%d5,y1\n"
"    md_trx_unfit %d1,%d3,%d0,ef0\n"
"    md_trx_unfit %d0,%d5,%d1,ey0\n"
"    md_trx_unfit %d1,%d2,%d0,ef1\n"
"    md_trx_unfit %d0,%d4,%d1,ey1\n"
"    .size md_trx_cascade_exact_run,.-md_trx_cascade_exact_run\n"

/* The input is read before the output is written: they may be the same words. */
"    .macro md_trx_difference_step r,q,p,n,k\n"
"    md_trx_fit %d1,\\q,%d0,d\\k\n"
"    and.l %d6,%d0\n"
"    mac.l %a2,\\r,(%a0)+,%d1,%acc0\n    move.l %d0,(%a1)+\n    lsl.l #8,%d1\n    asr.l #8,%d1\n"
"    mac.l %a3,\\q,%acc0\n    sub.l %d1,\\p\n    movclr.l %acc0,%d0\n    asr.l #5,%d0\n"
"    add.l \\n,%d0\n    move.l %d1,\\n\n    sub.l \\p,%d0\n    move.l %d0,%d1\n"
"    .endm\n"
"    .balignw 16,0x4e71\n    .globl md_trx_difference_run\n    .type md_trx_difference_run,@function\n"
"md_trx_difference_run:\n"
"    lea -32(%sp),%sp\n    movem.l %d2-%d6/%a2-%a4,(%sp)\n"
"    movem.l 36(%sp),%a0-%a4\n"
"    movem.l (%a2),%d2-%d5\n"
"    lsl.l #8,%d2\n    asr.l #8,%d2\n    lsl.l #8,%d3\n    asr.l #8,%d3\n    sub.l %d3,%d2\n"
"    lsl.l #8,%d4\n    lsl.l #8,%d5\n    asr.l #8,%d5\n    move.l %d5,%d1\n"
"    movea.l %a3,%a2\n    movea.l %a4,%a3\n    lea 128(%a1),%a4\n    move.l #0xffffff,%d6\n"
"1: md_trx_difference_step %d4,%d5,%d3,%d2,0\n"
"    md_trx_difference_step %d5,%d4,%d2,%d3,1\n"
"    cmpa.l %a4,%a1\n    bne.w 1b\n"
"    md_trx_fit %d1,%d5,%d0,d2\n"
"    and.l %d6,%d0\n    movea.l 44(%sp),%a2\n"
"    add.l %d3,%d2\n    and.l %d6,%d2\n    and.l %d6,%d3\n    move.l -4(%a1),%d4\n    move.l %d0,%d5\n"
"    move.l %d0,(%a1)\n    movem.l %d2-%d5,(%a2)\n"
"    movem.l (%sp),%d2-%d6/%a2-%a4\n    lea 32(%sp),%sp\n    rts\n"
"    md_trx_unfit %d1,%d5,%d0,d0\n"
"    md_trx_unfit %d1,%d4,%d0,d1\n"
"    md_trx_unfit %d1,%d5,%d0,d2\n"
"    .size md_trx_difference_run,.-md_trx_difference_run\n"
);

void md_trx_lowpass(uint32_t *buffer, uint32_t h[4], int32_t square, int32_t feedback, int32_t feed)
{
    md_trx_lowpass_run(buffer, h, MD_EY(square), MD_EY(feedback), MD_EY(feed), buffer + 32);
}

void md_trx_cascade(const uint32_t *input, uint32_t *output, uint32_t h[6],
                    int32_t square, int32_t feedback, unsigned exact)
{
    if (exact) {
        md_trx_cascade_exact_run(input, output, h, MD_EY(square), MD_EY(feedback));
        return;
    }
    md_trx_cascade_run(input, output, h, MD_EY(square), MD_EY(feedback));
}

void md_trx_difference(const uint32_t *input, uint32_t *output, uint32_t h[4],
                       int32_t square, int32_t feedback)
{
    md_trx_difference_run(input, output, h, MD_EY(square), MD_EY(feedback));
}
#endif
