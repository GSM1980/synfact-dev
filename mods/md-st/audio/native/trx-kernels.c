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
/* The filter histories are stored as 24-bit words. Shift them into the
 * EMAC operand format once and keep them there for the full block. */
void md_trx_lowpass(uint32_t *buffer, uint32_t h[4], int32_t square, int32_t feedback, int32_t feed)
{
    const int32_t cs = MD_EY(square), cf = MD_EY(feedback), cg = MD_EY(feed);
    int32_t f0 = MD_EX(h[0]), f1 = MD_EX(h[1]);
    int32_t y0 = MD_EX(h[2]), y1 = MD_EX(h[3]);
    for (unsigned i = 0; i < 32; i += 2) {
        f0 = MD_EX(md_trx_sat(md_ar3s(cs, f0, cf, f1, cg, MD_EX(buffer[i])) >> 5));
        y0 = MD_EX(md_trx_sat(md_ar3s(cs, y0, cf, y1, cg, f0) >> 5));
        buffer[i] = (uint32_t)y0 >> 8;
        f1 = MD_EX(md_trx_sat(md_ar3s(cs, f1, cf, f0, cg, MD_EX(buffer[i + 1])) >> 5));
        y1 = MD_EX(md_trx_sat(md_ar3s(cs, y1, cf, y0, cg, f1) >> 5));
        buffer[i + 1] = (uint32_t)y1 >> 8;
    }
    h[0] = (uint32_t)f0 >> 8; h[1] = (uint32_t)f1 >> 8;
    h[2] = (uint32_t)y0 >> 8; h[3] = (uint32_t)y1 >> 8;
}

static inline int32_t md_trx_floor22(int32_t square, int32_t old, int32_t feedback,
                                     int32_t recent, unsigned exact)
{
    const int32_t read = md_ar2s(square,old,feedback,recent);
    if (__builtin_expect(exact && (read & 31) == 31, 0)) {
        const uint32_t low = md_low32(square >> 6,old >> 8) + md_low32(feedback >> 6,recent >> 8);
        return (read + (int32_t)((low - ((uint32_t)read << 17)) >> 17)) >> 5;
    }
    return read >> 5;
}

static void md_trx_cascade_exact(const uint32_t *input, uint32_t *output, uint32_t h[6],
                    int32_t square, int32_t feedback)
{
    const int32_t cs = MD_EY(square), cf = MD_EY(feedback);
    int32_t a1 = md_s(h[4]), delta = a1-md_s(h[5]);
    int32_t f0 = MD_EX(h[1]), f1 = MD_EX(h[0]);
    int32_t y0 = MD_EX(h[3]), y1 = MD_EX(h[2]);
    /* Keep the last first-stage difference just as we keep the input
     * difference. Each second difference then needs two subtractions. */
    int32_t first_delta = (f1 >> 8) - (f0 >> 8);
    const uint32_t *end = output + 32;
    do {
        const int32_t a2 = md_s(*input++), next_delta = a2 - a1;
        const int32_t f = md_trx_sat(md_trx_floor22(cs, f0, cf, f1, 1) + next_delta - delta);
        const int32_t next_first_delta = f - (f1 >> 8);
        const int32_t value = md_trx_sat(md_trx_floor22(cs, y0, cf, y1, 1) + next_first_delta - first_delta);
        f0 = f1; f1 = MD_EX(f);
        y0 = y1; y1 = MD_EX(value);
        *output++ = (uint32_t)y1 >> 8;
        a1 = a2; delta = next_delta; first_delta = next_first_delta;
    } while (output != end);
    h[0]=(uint32_t)f1>>8; h[1]=(uint32_t)f0>>8;
    h[2]=(uint32_t)y1>>8; h[3]=(uint32_t)y0>>8;
    h[4]=md_w24(a1); h[5]=md_w24(a1-delta);
}

void md_trx_cascade(const uint32_t *input, uint32_t *output, uint32_t h[6],
                    int32_t square, int32_t feedback, unsigned exact)
{
    if (exact) {
        md_trx_cascade_exact(input, output, h, square, feedback);
        return;
    }
    const int32_t cs = MD_EY(square), cf = MD_EY(feedback);
    int32_t a1 = md_s(h[4]), delta = a1-md_s(h[5]);
    int32_t f0 = MD_EX(h[1]), f1 = MD_EX(h[0]);
    int32_t y0 = MD_EX(h[3]), y1 = MD_EX(h[2]);
    int32_t first = (md_ar2s(cs,f0,cf,f1) >> 5);
    const int32_t *end = (const int32_t *)(output + 32);
    do {
        const int32_t a2 = md_s(*input++), next_delta = a2-a1;
        const int32_t f = md_trx_sat(first+next_delta-delta), f2 = MD_EX(f);
        const int32_t value = md_trx_sat((md_ar2s(cs,y0,cf,y1) >> 5) + f-2*(f1>>8)+(f0>>8));
        first = (md_ar2s(cs,f1,cf,f2) >> 5);
        f0=f1; f1=f2; y0=y1; y1=MD_EX(value);
        *output++ = md_w24(value);
        a1=a2; delta=next_delta;
    } while ((const int32_t *)output != end);
    h[0]=(uint32_t)f1>>8; h[1]=(uint32_t)f0>>8;
    h[2]=(uint32_t)y1>>8; h[3]=(uint32_t)y0>>8;
    h[4]=md_w24(a1); h[5]=md_w24(a1-delta);
}

void md_trx_difference(const uint32_t *input, uint32_t *output, uint32_t h[4],
                       int32_t square, int32_t feedback)
{
    const int32_t cs = MD_EY(square), cf = MD_EY(feedback);
    int32_t previous=md_s(h[3]), prior=MD_EX(h[2]);
    int32_t x=md_s(h[1]), delta=x-md_s(h[0]);
    for (unsigned i=0; i<32; ++i) {
        const int32_t a=md_s(input[i]), d=a-x;
        const int32_t word=md_trx_sat(previous), q=MD_EX(word);
        previous=(md_ar2s(cs,prior,cf,q)>>5) + d-delta;
        output[i]=md_w24(word);
        prior=q; x=a; delta=d;
    }
    h[0]=md_w24(x-delta); h[1]=md_w24(x);
    h[2]=output[31]; h[3]=md_w24(md_trx_sat(previous));
    output[32]=h[3];
}
#endif
