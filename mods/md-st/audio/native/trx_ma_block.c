/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/trx_ma_block.c - TRX-MA's ma_block, word for word mdkit's
 * (mdkit/src/trx/ma/mdkit_trx_ma.c), its loops on signed words.
 *
 * - The rattle: the floor and the noise come from from24 and sub (A0 = 0), so they
 *   are one signed word each; mpy(rate, growth) has the high word floor(r g / 2^23)
 *   and A0 = 2 r g mod 2^24, which only "value <= floor" reads (equal high words: A0
 *   must be 0), so it is made only then.
 * - acc_to_word(asr(from24(w), 3)) is w >> 3; from24(w) + mpy(x, y) has the high
 *   word w + floor(x y / 2^23); asr(mpy(w, e), 2) the high word floor(x y / 2^23) >> 2.
 * - The envelope adds and subtracts from24 words: one signed integer (A0 = 0).
 * The three filters and their order are mdkit's. Included by the generated voice in
 * place of the function (tools/md_port.py, NATIVE). tests/test_md_st.py compares every
 * word with mdkit's.
 */
#include "trx-workspace.h"
#ifdef MD_EMAC
/* The room source is an auxiliary branch. Keep its controlled second
 * order HP and approximate the following section by a normalized
 * first difference. The rattle and main tone filters keep both poles. */
static void md_trx_ma_room(mdkit_trx_ma *s, uint32_t *buffer, uint32_t *room)
{
    uint32_t *h=s->source_filter;
    uint32_t feedback,square;
    trx_ma_cp_coefficients(s->parameters[MA_SOURCE_FREQUENCY],127,&feedback,&square);
    const int32_t c=md_s(feedback), b=md_s(square);
    const int32_t denominator=0x400000+c-b;
    if (denominator < 0x80000) {
        trx_ma_cp_filter6(buffer,MD_TRX_AUX(s),0,70,112,h,s->parameters[MA_SOURCE_FREQUENCY],127);
        for (unsigned i = 0; i < 32; ++i) room[i] = buffer[70 + i];
        return;
    }
    const int32_t gain=(int32_t)(0x20000000u / ((uint32_t)denominator >> 10));
    const int32_t cs=MD_EY(b), cf=MD_EY(c), cg=MD_EY(4 * gain);
    int32_t x=md_s(h[4]), delta=x-md_s(h[5]);
    int32_t prior=MD_EX(h[1]), recent=MD_EX(h[0]);
    room[0] = h[3]; room[1] = h[2];
    for (unsigned i=0; i<32; ++i) {
        const int32_t input=md_s(buffer[i+2]), next_delta=input-x;
        const int32_t f=md_trx_sat((md_ar2s(cs,prior,cf,recent)>>5)+next_delta-delta);
        const int32_t value=md_trx_sat(md_ar1s(cg,MD_EX((f-(recent>>8))>>1)));
        room[2 + i] = md_w24(value);
        prior=recent; recent=MD_EX(f);
        x=input; delta=next_delta;
    }
    h[0]=(uint32_t)recent>>8; h[1]=(uint32_t)prior>>8;
    h[2] = room[33]; h[3] = room[32]; h[4]=md_w24(x); h[5]=md_w24(x-delta);
}
#endif
static void trx_ma_ma_block(mdkit_trx_ma *s)
{
    uint32_t *w = MD_TRX_WORK(s), *p = s->parameters;
    unsigned i;
    trx_ma_ma_noise(s, w + 2);
    uint32_t *room_source = MD_TRX_AUX(s) + 32;
#ifdef MD_EMAC
    md_trx_ma_room(s, w, room_source);
#else
    trx_ma_cp_filter6(w, MD_TRX_AUX(s), 0, 70, 112, s->source_filter, p[MA_SOURCE_FREQUENCY], 127);
    for (i = 0; i < 32; ++i) room_source[i] = w[70 + i];
#endif
    {
        int32_t growth = md_s(s->rattle_growth), rate = md_s(s->rattle_rate), floor = md_s(s->rattle_floor);
        const int32_t threshold = md_s(p[MA_RATTLE_THRESHOLD]), decay = md_s(s->rattle_decay), attack = md_s(s->rattle_attack);
        for (i = 0; i < 32; ++i) {
            const int32_t noise = md_s(w[33 - i]);
            int32_t value;
            if (noise >= threshold) {
                growth = md_s(0xfffcb9u);
                floor = noise < 0 ? noise : -noise;     /* -|noise|, as sub(0, |noise|) */
                rate = decay;
            }
            value = md_mul_shift_exact(rate, growth, 23);
            if (floor) {
                const int32_t g = growth;
                value += g;
                growth = md_trx_sat(value);
                if (value < floor || (value == floor && !(((uint32_t)rate * (uint32_t)g << 1) & 0xffffffu))) {
                    floor = -floor; rate = attack; growth = md_trx_sat(floor); floor = 0;
                }
            } else growth = md_trx_sat(value);
            w[34 + i] = md_w24(md_trx_sat(value));
        }
        s->rattle_growth = md_w24(growth); s->rattle_floor = md_w24(md_trx_sat(floor)); s->rattle_rate = md_w24(rate);
    }
    /* The cascade's source is shifted by two cells. The private
     * workspace's two trailing cells were always zero. */
    w[66]=0; w[67]=0;
    trx_ma_cp_filter6(w, MD_TRX_AUX(s), 34, 70, 112, s->rattle_filter, p[MA_RATTLE_FREQUENCY], p[MA_RATTLE_WIDTH]);
    for (i = 0; i < 32; ++i) w[70 + i] = md_w24(md_s(w[70 + i]) >> 3);
    trx_ma_cp_filter6(w, MD_TRX_AUX(s), 68, 2, 112, s->tone_filter, p[MA_TONE_FREQUENCY], 0);
    {
        const int32_t room = md_trx_sat(md_s(s->room_amplitude) + md_s(p[MA_ROOM_STEP]));
        s->room_amplitude = md_w24(room);
        for (i = 0; i < 32; ++i)
            w[2 + i] = md_w24(md_trx_sat(md_s(w[2 + i]) + md_mul_shift_exact(md_s(room_source[i]), room, 23)));
    }
    {
        unsigned stage = 3;
        int32_t envelope = md_s(s->envelope);
        const int32_t up = md_s(p[MA_ATTACK_STEP]), down = md_s(p[MA_RELEASE_STEP]);
        if (s->attack_blocks) { stage = 0; --s->attack_blocks; }
        else if (s->sustain_blocks) { stage = 1; --s->sustain_blocks; }
        else if (s->release_blocks) { stage = 2; --s->release_blocks; }
#if defined(MD_EMAC) && !defined(MD_ST_EXACT)
        if (stage == 3) {
            for (i=0; i<32; ++i) s->block[i] = 0;
        } else if (stage == 1) {
            for (i=0; i<32; ++i) s->block[i] = md_w24(md_s(w[2+i]) >> 2);
        } else {
            const int32_t step = stage == 0 ? up : -down;
            for (i=0; i<32; ++i) {
                envelope += step;
                s->block[i] = md_w24(md_ar1s(MD_EX(w[2+i]), MD_EY(md_trx_sat(envelope))) >> 8);
            }
            s->envelope = md_w24(md_trx_sat(envelope));
        }
#else
        for (i = 0; i < 32; ++i) {
            int32_t output;
            if (stage == 0) envelope += up;
            if (stage == 2) envelope -= down;
            output = stage == 3 ? 0 : stage == 1 ? md_s(w[2 + i]) : md_mul_shift_exact(md_s(w[2 + i]), md_trx_sat(envelope), 23);
            s->block[i] = md_w24(md_trx_sat(output >> 2));
        }
        if (stage == 0 || stage == 2) s->envelope = md_w24(md_trx_sat(envelope));
#endif
    }
}
