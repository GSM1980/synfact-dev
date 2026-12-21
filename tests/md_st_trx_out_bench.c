/* SPDX-License-Identifier: GPL-2.0-or-later
 * md_st_trx_out_bench.c - md.c's TRX output stage (md_trx_linear_out: linear
 * resampling, half scale and the native DC blocker) and the PI voices' DC
 * blocker (md_voice_filter_highpass, md_voice_filter_gain), built for the
 * Syntakt's AUDIO CPU with the EMAC. tests/test_md_st.py runs them in analog-emu's
 * cfbench: a sine through each must leave no line at the rate its DC blocker
 * moved at before MD 0.4.2, and the instructions per block are reported.
 */
#include "../mods/md-st/audio/md.c"

int32_t trx_out[32];
short trx_in[4 + 30];
uint32_t trx_filter[4];
static unsigned trx_phase;
static unsigned trx_at;
int32_t trx_capture[32 * 256];
/* one period of the source, poked by the test: 735 words, 60 Hz at 44.1 kHz */
short trx_table[735];

static short trx_next(void)
{
    const short word = trx_table[trx_at];
    trx_at = trx_at == 734u ? 0u : trx_at + 1u;
    return word;
}

static uint32_t trx_weights[32];

void trx_out_init(void)
{
    trx_at = 0; trx_phase = 0;
    for (unsigned k = 0; k < 4; ++k) trx_in[k] = trx_next();
    trx_filter[0] = 0x711be2a8u; trx_filter[1] = 0x000ab845u; trx_filter[2] = trx_filter[3] = 0;
}

/* one block as md_render runs it (44.1 -> 48 kHz: 147/160 of a word an output,
 * the weights as md.c's MD_LIN rows); returns its first output word */
int32_t trx_out_block(void)
{
    uint32_t advance = 0;
    unsigned n, i, at = trx_phase;
    struct md_emac_saved emac;
    for (i = 0; i < 32; ++i) {
        const unsigned w = (unsigned)(((at % 160u) * 256u + 80u) / 160u);
        trx_weights[i] = ((256u - w) << 22) | (w << 6);
        if ((at + 147u) / 160u != at / 160u) advance |= 0x80000000u >> i;
        at += 147u;
    }
    n = at / 160u;
    for (i = 0; i < n; ++i) trx_in[4 + i] = trx_next();
    md_emac_begin(&emac);
    md_trx_linear_out(trx_out, trx_in + 1, trx_weights, advance, trx_filter);
    md_emac_end(&emac);
    for (i = 0; i < 4; ++i) trx_in[i] = trx_in[n + i];
    trx_phase = at % 160u;
    return trx_out[0];
}

/* n blocks; with capture set, they go to trx_capture (at most 256) */
void trx_out_run(unsigned n, unsigned capture)
{
    for (unsigned b = 0; b < n; ++b) {
        trx_out_block();
        if (capture && b < 256) for (unsigned k = 0; k < 32; ++k) trx_capture[b * 32 + k] = trx_out[k];
    }
}
int32_t trx_out_get(unsigned i) { return trx_capture[i]; }

/* The PI voices' stage: 32 words at 48 kHz, as md_render leaves them, through
 * md_voice_filter_highpass (gain 0) or md_voice_filter_gain (gain 1: a voice
 * at unity gain, both ramps flat). */
int32_t pi_buffer[32], pi_out[32];
uint32_t pi_filter[4], pi_voice[0x708 / 4];
static unsigned pi_at;
/* one period of the source, poked by the test: 800 words, 60 Hz at 48 kHz */
short pi_table[800];

void pi_out_run(unsigned n, unsigned capture, unsigned gain)
{
    struct md_emac_saved emac;
    pi_filter[0] = 0x711be2a8u; pi_filter[1] = 0x000ab845u;
    pi_voice[0x3d0 / 4] = pi_voice[0x3d4 / 4] = 0x80000000u;
    pi_voice[2] = pi_voice[6] = 0x7fffffffu;
    for (unsigned b = 0; b < n; ++b) {
        for (unsigned k = 0; k < 32; ++k) {
            pi_buffer[k] = (int32_t)pi_table[pi_at] << 16;
            pi_at = pi_at == 799u ? 0u : pi_at + 1u;
        }
        md_emac_begin(&emac);
        if (!gain) md_voice_filter_highpass(pi_buffer, pi_filter);
        else md_voice_filter_gain(pi_buffer, pi_out, pi_filter, pi_voice);
        md_emac_end(&emac);
        if (capture && b < 256)
            for (unsigned k = 0; k < 32; ++k) trx_capture[b * 32 + k] = gain ? pi_out[k] : pi_buffer[k];
    }
}
