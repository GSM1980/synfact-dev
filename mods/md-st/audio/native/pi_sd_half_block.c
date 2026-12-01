/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_sd_half_block.c - PI-SD's sd_block at half rate (MD_PI_HALF, tools/md_port.py
 * PI_STRUCT_DEFINES; judged by its spectrum and by ear, not mdkit's word for word).
 *
 * The voice runs at 22.05 kHz: a block is 16 samples, each two of mdkit's, and
 * pi_sd_half_modes.c makes the block's 32 output words from them. The block's other
 * stages (pi_sd_half_delays.c, pi_sd_half_modes.c) take 16 samples too. Here:
 * - the excitation's phase steps two samples' step (the sample plays at its pitch);
 * - the feedback's one-pole (0.3 a sample: feedback - 0.7 old) takes its pole squared,
 *   0.09, so 0.91 of the old word; the last sample's next input is X 0x60, as mdkit's
 *   last reads X 0x60 past its 32-word bus;
 * - the once-a-block parts (envelopes, rattle, the ring word) are unchanged.
 * Included by pi_sd_block.c in place of sd_block.
 */
static void sd_block(mdkit_pi_sd *s)
{
    const uint32_t *p = s->parameters;
    int32_t stimulus[8], drive[8], bus[8], delayed[3][8];
    md_acc pitch;
    unsigned i;
    s->excitation_slow = mdkit_acc_to_word(mdkit_mpy(s->excitation_slow, 0x7f7cee));
    s->excitation_fast = mdkit_acc_to_word(mdkit_mpy(s->excitation_fast, 0x7c28f6));
    {
        md_acc tension = mdkit_add(mdkit_add(mdkit_mpy(p[2], s->excitation_fast), mdkit_mpy(p[4], s->excitation_slow)),
                                   mdkit_from24(0x400000));
        pitch = mdkit_asl(mdkit_mpy(mdkit_acc_to_word(tension), p[0]), 1);
    }
    const uint32_t tune = mdkit_acc_to_word(pitch);
    const md_acc step = mdkit_asr(pitch, 20);                          /* two samples' step */
#ifdef MD_ST_TABLES
    if (s->phase_hi == 0x1433b6u && s->phase_lo == 0u &&
        (uint32_t)(MD_T(step) - 1) < 96u) {
        /* The first point is the final sample. The remaining seven points
         * stay in the zero-filled gap before the next ROM region. */
        stimulus[0] = md_s(md_acc_word2(-0x7fffff, md_s(md_pi_sd_rom[0x1433b6u - 0x142949u]), 0, 0));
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
        if (mdkit_s56(phase) >= mdkit_s56(mdkit_from24(0x1433b6))) phase = mdkit_from24(0x1433b6);
        s->phase_hi = mdkit_mid(phase);
        s->phase_lo = mdkit_low(phase);
        const md_acc second = mdkit_add(phase, step);
        fraction_at[0] |= ((uint32_t)MD_T(phase) & 1u) << 24;
        fraction_at[1] |= ((uint32_t)MD_T(second) & 1u) << 24;
        for (i = 0; i < 8; ++i) {
            const uint32_t index = index_at[i], f = fraction_at[i] >> 1;
            int32_t x0, x1;
    #ifdef MD_ST_TABLES
            if (index - 0x142949u < 0x1433b7u - 0x142949u - 1u) {
                x0 = md_s(md_pi_sd_rom[index - 0x142949u]); x1 = md_s(md_pi_sd_rom[index + 1u - 0x142949u]);
            } else if (index - 0x1433b6u < 0x145000u - 0x1433b6u - 1u) {
                x0 = index == 0x1433b6u ? md_s(md_pi_sd_rom[0x1433b6u - 0x142949u]) : 0; x1 = 0;
            } else
    #endif
            { x0 = md_s(drum_excitation_x(s, index)); x1 = md_s(drum_excitation_x(s, index + 1)); }
            stimulus[i] = md_s(md_acc_word2(md_s(f - 0x7fffffu), x0, x1, -md_s(f)));
        }
    }
    s->rattle_tension = mdkit_acc_to_word(mdkit_mpy(0x7f5c29, s->rattle_tension));
    s->rattle_threshold = mdkit_acc_to_word(mdkit_mpy(p[6], s->rattle_threshold));
    const unsigned idx = mdkit_acc_to_word(mdkit_mpy(30, p[1]));
    const uint32_t ring = mdkit_pi_sd_modal_x(&s->body, 0x142b49 + idx);
    const uint32_t cross = mdkit_acc_to_word(mdkit_mpy(ring, 0x5a827a));
    const uint32_t line_gain = mdkit_acc_to_word(mdkit_mac(mdkit_from24(0x333333), 0xd9999a, s->rattle_tension));
    drum_delays(s, p[3], line_gain, stimulus, drive, bus, delayed, md_s(ring), md_s(cross));
    {
        int32_t feedback = (int32_t)((uint32_t)md_s(s->feedback) << 6), h = 0;
        int32_t input = bus[0] + md_s(s->feedback);
        int32_t previous = md_s(s->feedback_previous);
        for (i = 0; i < 8; ++i) {
            const int32_t sum = delayed[0][i] + delayed[1][i] + delayed[2][i];
            const int32_t old = md_q6_double_twice(feedback) >> 8;
            bus[i] = md_sat(input);
            feedback += (sum - previous) * 64;
            previous = md_sat(sum);
            if (i < 7u) input = bus[i + 1] + old;
            feedback -= md_ar1(old, 0x7ef694) + (h ^ 1); h ^= 1;   /* 0.91: the pole 0.3 squared */
        }
        s->feedback = (uint32_t)md_q6_double_twice(feedback) >> 8;
        s->feedback_previous = md_w24(previous);
    }
    drum_coefficients(s, tune);
    drum_modes(s, drive, bus);
}
