/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/trx_rs_filter.c - TRX-RS's trx_rs_rs_filter, word for word mdkit's
 * (mdkit/src/trx/rs/mdkit_trx_rs.c). With the EMAC its samples run in
 * trx_rs_filter_run, below; the C form is this. Its two accumulators persist from block to
 * block and are stored whole (store_long), so they stay md_acc values; only their
 * runs of MACs are taken together, the same sums exactly:
 * - mac x,0x400000 adds x * 2^23 and mac x,0x800000 adds -x * 2^24: a run of them
 *   is one integer (md_acc_add_halves);
 * - "mac f,a / mac f,a" is one product of f and 2a (25 bits: md_acc_product takes it);
 *   with the product before it, md_acc_mac2.
 * The workspace's reads, the stores and their order are mdkit's. Included by the
 * generated voice in place of the function (tools/md_port.py, NATIVE).
 */
#include "trx-workspace.h"
#if defined(MD_EMAC) && defined(MD_AP_ACC)
/* The filter's 32 samples, in assembly. Its two accumulators are the EMAC's ACC1 and
 * ACC2, whose 48 bits hold bits 16 to 63 of the DSP's; the 16 bits below never change:
 * - a doubled product's read r with its half unit adds (2 r + 1) 2^17: 2 (2 r + 1) here,
 *   one MAC by 2^24. |r| < 2^30, as |square| + |2 feedback| < 2^24 (they are fixed);
 * - x / 2 adds x 2^23: 128 x here, one MAC by 2^30;
 * - a long read is the DSP's A2:A1.
 * n and m are the second-to-last word less the last one, of the input and of the first
 * stage: the second difference is n less the next n. A stage's word is saturated out of
 * the loop, where the second stage still reads the first one's A1. */
struct trx_rs_run {
    uint32_t *input;                /* the output goes 62 words below it */
    int32_t square, feedback2;
    int32_t f0, f1, y0, y1;         /* the words in the upper bits */
    int32_t x, n;
    int32_t first, first_low, second, second_low;   /* A2:A1, A0's top 8 bits */
};
void trx_rs_filter_run(struct trx_rs_run *s);
__asm__ (
"    .text\n"
"    .macro trx_rs_step f0,f1,y0,y1,p,n,g,m,k\n"
"    mac.l %a2,\\y0,(%a0)+,%d0,%acc0\n    mac.l %a3,\\y1,%acc0\n"
"    lsl.l #8,%d0\n    asr.l #8,%d0\n    sub.l %d0,\\p\n    sub.l \\p,\\n\n"
"    mac.l \\n,%d6,%acc1\n    move.l %d0,\\n\n"
"    movclr.l %acc0,%d1\n    add.l %d1,%d1\n    addq.l #1,%d1\n    mac.l %d1,%a1,%acc2\n"
"    move.l %acc1,%d0\n    move.l %d0,\\f0\n    lsl.l #8,\\f0\n    move.l \\f0,%d1\n    asr.l #8,%d1\n"
"    sub.l %d1,\\g\n    sub.l \\g,\\m\n    mac.l \\m,%d6,%acc2\n"
"    cmp.l %d0,%d1\n    bne.w .Lrsf\\k\n"
".Lrsg\\k: move.l %d1,\\m\n"
"    mac.l %a2,\\f1,%acc0\n    mac.l %a3,\\f0,%acc0\n"
"    move.l %acc2,%d0\n    move.l %d0,\\y0\n    lsl.l #8,\\y0\n    move.l \\y0,%d1\n    asr.l #8,%d1\n"
"    cmp.l %d0,%d1\n    bne.w .Lrsy\\k\n"
".Lrsz\\k: move.l \\y0,%d1\n    lsr.l #8,%d1\n    move.l %d1,-252(%a0)\n"
"    movclr.l %acc0,%d0\n    add.l %d0,%d0\n    addq.l #1,%d0\n    mac.l %d0,%a1,%acc1\n"
"    .endm\n"
"    .macro trx_rs_limit f0,y0,g,k\n"
".Lrsf\\k: add.l %d1,\\g\n    add.l %d0,%d0\n    subx.l %d0,%d0\n    eori.l #0x7fffff,%d0\n"
"    sub.l %d0,\\g\n    move.l %d0,\\f0\n    lsl.l #8,\\f0\n    move.l %d0,%d1\n    bra.w .Lrsg\\k\n"
".Lrsy\\k: add.l %d0,%d0\n    subx.l %d0,%d0\n    eori.l #0x7fffff,%d0\n"
"    move.l %d0,\\y0\n    lsl.l #8,\\y0\n    bra.w .Lrsz\\k\n"
"    .endm\n"
"    .balignw 16,0x4e71\n    .globl trx_rs_filter_run\n    .type trx_rs_filter_run,@function\n"
"trx_rs_filter_run:\n"
"    lea -64(%sp),%sp\n    movem.l %d2-%d7/%a2-%a6,(%sp)\n"
"    move.l %acc1,%d0\n    move.l %acc2,%d1\n    move.l %accext01,%d2\n    move.l %accext23,%d3\n"
"    movem.l %d0-%d3,44(%sp)\n"
"    movea.l 68(%sp),%a6\n"
"    movem.l 36(%a6),%d0-%d3\n    move.l #0x800000,%d6\n"
"    move.l %d0,%acc1\n    mac.l %d1,%d6,%acc1\n    move.l %d2,%acc2\n    mac.l %d3,%d6,%acc2\n"
"    movem.l (%a6),%a0/%a2-%a3\n    movem.l 12(%a6),%d2-%d5\n    movem.l 28(%a6),%a4-%a5\n"
"    move.l %d3,%d0\n    asr.l #8,%d0\n    move.l %d2,%d7\n    asr.l #8,%d7\n    sub.l %d0,%d7\n    movea.l %d0,%a6\n"
"    move.l #0x40000000,%d6\n    movea.l #0x1000000,%a1\n"
"    lea 128(%a0),%a0\n    move.l %a0,60(%sp)\n    lea -128(%a0),%a0\n"
"1: trx_rs_step %d2,%d3,%d4,%d5,%a4,%a5,%a6,%d7,0\n"
"    trx_rs_step %d3,%d2,%d5,%d4,%a5,%a4,%d7,%a6,1\n"
"    cmpa.l 60(%sp),%a0\n    bne.w 1b\n"
/* the last product belongs to the next block, which makes it again */
"    msac.l %d0,%a1,%acc1\n"
"    movea.l 68(%sp),%a6\n"
"    movem.l %d2-%d5,12(%a6)\n    movem.l %a4-%a5,28(%a6)\n"
/* ACC0 and ACC1 hold the same value when their extension word is read: its low
 * byte is then that value's, whichever of the two is there */
"    move.l %acc1,%d0\n    move.l %acc1,%acc0\n    move.l %accext01,%d1\n"
"    move.l %acc2,%d2\n    move.l %acc2,%acc0\n    move.l %acc2,%acc1\n    move.l %accext01,%d3\n"
"    mvz.b %d1,%d1\n    mvz.b %d3,%d3\n    movclr.l %acc0,%d4\n"
"    movem.l %d0-%d3,36(%a6)\n"
"    movem.l 44(%sp),%d0-%d3\n    move.l %d0,%acc1\n    move.l %d1,%acc2\n    move.l %d2,%accext01\n    move.l %d3,%accext23\n"
"    movem.l (%sp),%d2-%d7/%a2-%a6\n    lea 64(%sp),%sp\n    rts\n"
"    trx_rs_limit %d2,%d4,%a6,0\n"
"    trx_rs_limit %d3,%d5,%d7,1\n"
"    .size trx_rs_filter_run,.-trx_rs_filter_run\n"
);
#endif
static void trx_rs_rs_filter(mdkit_trx_rs *s)
{
    uint32_t *w = MD_TRX_WORK(s);
#if defined(MD_ST_TARGET) && !defined(MD_ST_EXACT)
    static uint32_t feedback_cached, square_cached;
    static unsigned ready;
    if (!ready) {
        const uint32_t norm_index = (0x200 + trx_rs_trx_filter_memory(0)) & 0xffffffu;
        const uint32_t coef_index = (0x200 + trx_rs_trx_filter_memory(0x80)) & 0xffffffu;
        const uint32_t resonance = trx_rs_trx_filter_memory(0x1900 + coef_index);
        const md_acc coupling = md_acc_asl(md_acc_mpy_x(resonance, trx_rs_trx_filter_memory(0x900 + norm_index)), 1);
        const uint32_t feedback = md_acc_acc_to_word(md_acc_add(coupling, md_acc_from24(0xc00000)));
        const uint32_t square = md_acc_acc_to_word(md_acc_asl(md_acc_sub(md_acc_make(0, 0), md_acc_mpy_x(resonance, resonance)), 1));
        feedback_cached=feedback;
        square_cached=square;
        ready=1;
    }
    const uint32_t feedback=feedback_cached, square=square_cached;
#else
    const uint32_t norm_index = (0x200 + trx_rs_trx_filter_memory(0)) & 0xffffffu;
    const uint32_t coef_index = (0x200 + trx_rs_trx_filter_memory(0x80)) & 0xffffffu;
    const uint32_t resonance = trx_rs_trx_filter_memory(0x1900 + coef_index);
    const md_acc coupling = md_acc_asl(md_acc_mpy_x(resonance, trx_rs_trx_filter_memory(0x900 + norm_index)), 1);
    const uint32_t feedback = md_acc_acc_to_word(md_acc_add(coupling, md_acc_from24(0xc00000)));
    const uint32_t square = md_acc_acc_to_word(md_acc_asl(md_acc_sub(md_acc_make(0, 0), md_acc_mpy_x(resonance, resonance)), 1));
#endif
    const int32_t sq = md_s(square), fb = md_s(feedback);
#if defined(MD_EMAC) && defined(MD_AP_ACC)
    const int32_t cs = MD_EY(sq), cf = MD_EY(2 * fb);
    const int32_t x0 = md_s(s->input_b), x1 = md_s(s->input_a);
    const md_acc first = md_acc_add(md_acc_from48(md_acc_pack48(s->first_hi, s->first_low)),
        md_acc_from_read(md_ar2s(cs, MD_EX(s->first_delay), cf, MD_EX(s->first_hi)), 1));
    const uint32_t first_rest = s->first_low & 0xffffu, second_rest = s->second_low & 0xffffu;
    struct trx_rs_run run = {w + 96, cs, cf, MD_EX(s->first_delay), MD_EX(s->first_hi),
                             MD_EX(s->second_delay), MD_EX(s->second_hi), x1, x0 - x1,
                             MD_T(first), (int32_t)(MD_L(first) >> 16),
                             md_s(s->second_hi), (int32_t)((s->second_low & 0xffffffu) >> 16)};
    w[32] = s->second_delay; w[33] = s->second_hi;
    trx_rs_filter_run(&run);
    const md_acc first_output = md_acc_to48(md_acc_make(run.first, (uint32_t)run.first_low << 16 | first_rest));
    const md_acc second = md_acc_to48(md_acc_make(run.second, (uint32_t)run.second_low << 16 | second_rest));
    s->first_hi = md_acc_mid(first_output); s->first_low = MD_L(first_output);
    s->first_delay = (uint32_t)run.f0 >> 8;
    s->second_hi = md_acc_mid(second); s->second_low = MD_L(second);
    s->second_delay = (uint32_t)run.y0 >> 8; s->input_a = md_w24(run.x); s->input_b = md_w24(run.x + run.n);
#else
    w[66] = s->first_delay; w[67] = s->first_hi;
    w[32] = s->second_delay; w[33] = s->second_hi;
    w[94] = s->input_b; w[95] = s->input_a;
    md_acc first = md_acc_from48(md_acc_pack48(s->first_hi, s->first_low));
    md_acc second = md_acc_from48(md_acc_pack48(s->second_hi, s->second_low));
    first = md_acc_mac2(first, sq, md_s(w[66]), md_s(w[67]), 2 * fb);
    unsigned history = 67, input = 95, output = 33;
    uint32_t source = w[94];
    for (unsigned i = 0; i < 32; ++i) {
        first = md_acc_add_halves(first, md_s(source) - 2 * md_s(w[input]) + md_s(w[input + 1]));   /* 1/2, -1, 1/2 */
        const int32_t delayed = md_s(w[output - 1]), adjacent = md_s(w[output]);
        ++output;
        const uint32_t first_word = md_acc_mid(first);
        second = md_acc_mac2(second, sq, delayed, fb, 2 * adjacent);
        second = md_acc_add_halves(second, md_s(first_word) - 2 * md_s(w[history]) + md_s(w[history ^ 1]));
        history ^= 1;
        trx_rs_rs_store_long(s, history, first);
        const int32_t old = md_s(w[history ^ 1]), new_history = md_s(w[history]);
        first = md_acc_mac2(first, sq, old, new_history, 2 * fb);
        trx_rs_rs_store_long(s, output, second);
        source = w[input++];
    }
    s->first_hi = w[history]; s->first_low = s->fraction[history]; history ^= 1;
    s->first_delay = w[history];
    s->second_hi = w[output]; s->second_low = s->fraction[output]; --output;
    s->second_delay = w[output]; s->input_a = w[input]; s->input_b = w[input - 1];
#endif
}
