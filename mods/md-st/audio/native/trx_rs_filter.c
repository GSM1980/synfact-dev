/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/trx_rs_filter.c - TRX-RS's trx_rs_rs_filter, word for word mdkit's
 * (mdkit/src/trx/rs/mdkit_trx_rs.c). Its two accumulators persist from block to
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
    int32_t x0 = md_s(s->input_b), x1 = md_s(s->input_a);
    int32_t f0 = md_s(s->first_delay), f1 = md_s(s->first_hi);
    int32_t y0 = md_s(s->second_delay), y1 = md_s(s->second_hi);
    md_acc first = md_acc_from48(md_acc_pack48(s->first_hi, s->first_low));
    md_acc second = md_acc_from48(md_acc_pack48(s->second_hi, s->second_low));
    md_acc first_output = first;
    first = md_acc_add(first, md_acc_from_read(md_ar2s(cs, MD_EX(f0), cf, MD_EX(f1)), 1));
    w[32] = s->second_delay; w[33] = s->second_hi;
    for (unsigned i = 0; i < 32; ++i) {
        const int32_t x2 = md_s(w[96+i]);
        first = md_acc_add_halves(first, x0 - 2*x1 + x2);
        first_output = first;
        second = md_acc_add(second, md_acc_from_read(md_ar2s(cs, MD_EX(y0), cf, MD_EX(y1)), 1));
        second = md_acc_add_halves(second, md_s(md_acc_mid(first)) - 2*f1 + f0);
        f0 = f1; f1 = md_trx_sat(MD_T(first));
        first = md_acc_add(first, md_acc_from_read(md_ar2s(cs, MD_EX(f0), cf, MD_EX(f1)), 1));
        y0 = y1; y1 = md_trx_sat(MD_T(second));
        w[34+i] = md_w24(y1);
        x0 = x1; x1 = x2;
    }
    first_output = md_acc_to48(first_output); second = md_acc_to48(second);
    s->first_hi = md_acc_mid(first_output); s->first_low = MD_L(first_output);
    s->first_delay = md_w24(f0);
    s->second_hi = md_acc_mid(second); s->second_low = MD_L(second);
    s->second_delay = md_w24(y0); s->input_a = md_w24(x1); s->input_b = md_w24(x0);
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
