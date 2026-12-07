/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_rs_half_block.c - PI-RS's rs_block at half rate (MD_PI_HALF; as
 * pi_sd_half_block.c does for PI-SD; judged by its spectrum and by ear).
 * Sixteen samples a block, each two of mdkit's: the excitation's phase steps two samples;
 * the feedback's leak (0.1 a sample: a pole of 0.9) takes its pole squared, 0.81, so it
 * leaks 0.19 of the word (0x2c04ea); it stays an md_acc as the full-rate block's.
 * drum_delays and drum_modes are pi_sd_half_delays.c's and pi_sd_half_modes.c's.
 * Included by pi_rs_block.c in place of rs_block.
 */
static void rs_block(mdkit_pi_rs *s)
{
    const uint32_t *p = s->parameters;
    int32_t stimulus[8], drive[8], bus[8], delayed[3][8];
    unsigned i;
    const uint32_t tune = p[0];
    const md_acc pitch = mdkit_from24(tune);
    const md_acc step = mdkit_asr(pitch, 20);                          /* two samples' step */
#ifdef MD_ST_TABLES
    if (s->phase_hi == 0x144efcu && s->phase_lo == 0u &&
        (uint32_t)(MD_T(step) - 1) < 96u) {
        /* The first point is the final sample. The remaining seven points
         * stay in the zero-filled gap before the next ROM region. */
        stimulus[0] = md_sat(md_mul_shift_exact(md_s(p[2]), md_sat(2 * md_s(rs_sample(0x144efcu - 0x144cb2u))), 19));
        for (i = 1; i < 8; ++i) stimulus[i] = 0;
    } else
#endif
    {
        uint32_t index_at[8], fraction_at[8];
        md_acc phase = mdkit_from48(mdkit_pack48(s->phase_hi, s->phase_lo));
        {
            int32_t t = MD_T(phase);
            uint32_t l = MD_L(phase);
            const int32_t st = MD_T(step);
            const uint32_t sl = MD_L(step);
            for (i = 0; i < 8; ++i) {
                if (t < -0x800000) { index_at[i] = 0x800000u; fraction_at[i] = 0; }
                else if (t > 0x7fffff) { index_at[i] = 0x7fffffu; fraction_at[i] = 0xffffffu; }
                else { index_at[i] = (uint32_t)t & 0xffffffu; fraction_at[i] = l; }
                l += sl; t += st + (int32_t)(l >> 24); l &= 0xffffffu;
            }
            phase = md_acc_make(t, l);
        }
        if (mdkit_s56(phase) >= mdkit_s56(mdkit_from24(0x144efc))) phase = mdkit_from24(0x144efc);
        s->phase_hi = mdkit_mid(phase);
        s->phase_lo = mdkit_low(phase);
        const int32_t hard = md_s(p[2]);
        for (i = 0; i < 8; ++i) {
            const uint32_t index = index_at[i];
            const int32_t f = (int32_t)fraction_at[i];
            int32_t x0, x1;
    #ifdef MD_ST_TABLES
            if (index - 0x144cb2u < 0x144efdu - 0x144cb2u - 1u) {
                x0 = md_s(rs_sample(index - 0x144cb2u)); x1 = md_s(rs_sample(index + 1u - 0x144cb2u));
            } else if (index - 0x144efcu < 0x145000u - 0x144efcu - 1u) {
                x0 = index == 0x144efcu ? md_s(rs_sample(0x144efcu - 0x144cb2u)) : 0; x1 = 0;
            } else
    #endif
            { x0 = md_s(drum_excitation_x(s, index)); x1 = md_s(drum_excitation_x(s, index + 1)); }
            const int32_t impulse = md_sat(2 * x0 + ((md_ar1(x1, f) - md_ar1(x0, f)) >> 6));
            stimulus[i] = md_sat(md_mul_shift_exact(hard, impulse, 19));
        }
    }
    s->rattle_tension = mdkit_acc_to_word(mdkit_mpy(0x7f5c29, s->rattle_tension));
    s->rattle_threshold = mdkit_acc_to_word(mdkit_mpy(p[6], s->rattle_threshold));
    const unsigned idx = mdkit_acc_to_word(mdkit_mpy(100, p[1]));
    const uint32_t ring = mdkit_pi_rs_modal_x(&s->body, 0x142b49 + idx);
    const uint32_t cross = mdkit_acc_to_word(mdkit_mpy(ring, 0x5a827a));
    const uint32_t line_gain = mdkit_acc_to_word(mdkit_mac(mdkit_from24(0x400000), 0xd9999a, s->rattle_tension));
    drum_delays(s, 0x7ffcb9, line_gain, stimulus, drive, bus, delayed, md_s(ring), md_s(cross));
#ifdef MD_AP_ACC
    {
        int32_t feedback = md_s(s->feedback), previous = md_s(s->feedback_previous);
        int32_t output = feedback, fraction = 0;
        const int32_t leak = MD_EY(0x2c04ea);
        for (i = 0; i < 8; ++i) {
            const int32_t sum = delayed[0][i] + delayed[1][i] + delayed[2][i];
            const int32_t before = md_sat(feedback);
            const int32_t loss = md_ar1s(MD_EX(before), leak);
            /* The old product kept six fraction bits and half a unit.
             * Borrow on the first sample of each pair to keep both. */
            const int32_t tail = fraction - (loss & 63) - (int32_t)((i & 1u) == 0);
            drive[i] = output;
            output = before;
            feedback += sum - previous - (loss >> 6) + (tail >> 6);
            previous = md_sat(sum);
            fraction = tail & 63;
        }
        s->feedback = md_w24(md_sat(feedback));
        s->feedback_previous = md_w24(previous);
    }
#else
    {
        md_acc feedback = mdkit_from24(s->feedback);
        int32_t previous = md_s(s->feedback_previous);
        uint32_t output = s->feedback;
        for (i = 0; i < 8; ++i) {
            const int32_t sum = delayed[0][i] + delayed[1][i] + delayed[2][i];
            const uint32_t before = mdkit_acc_to_word(feedback);
            drive[i] = md_s(output);
            output = before;
            feedback = md_acc_make(MD_T(feedback) - previous + sum, MD_L(feedback));
            previous = md_sat(sum);
            feedback = md_acc_sub(feedback, md_acc_product(md_s(before), 0x2c04ea, 1));
        }
        s->feedback = mdkit_acc_to_word(feedback);
        s->feedback_previous = md_w24(previous);
    }
#endif
    drum_coefficients(s, tune);
    drum_modes(s, drive, bus);
}
