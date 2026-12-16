/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's voice (engine.h). Signals inside are Q14 (16384 = 1.0) held in
 * 32-bit integers, so every product below stays under 2^31.
 */
#include "engine.h"
#include "tables.h"

#define ONE 16384
/* The accent's fixed short decay (the 303 forces the MEG to its minimum). */
#define ACID_ACCENT_DECAY 24u
/* Accent capacitor: charges faster than it leaks, per block, as shifts. */
#define ACID_CAP_CHARGE 5
#define ACID_CAP_LEAK 9

static acid_s32 clamp(acid_s32 x, acid_s32 lo, acid_s32 hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

acid_u32 acid_increment(acid_s32 pitch8)
{
    acid_s32 fine, octave;
    acid_u32 index;
    /* MIDI 0 .. 131.9 (the table's top octave starts at 120). */
    pitch8 = clamp(pitch8, 0, 132 * 256 - 1);
    fine = pitch8 >> 4;                    /* 1/16 semitones */
    octave = 0;
    while (fine < 120 * 16) {
        fine += 12 * 16;
        octave++;
    }
    index = (acid_u32)(fine - 120 * 16);
    return acid_pitch_top[index] >> octave;
}

void acid_init(struct acid_voice *v)
{
    unsigned i;
    v->phase = 0;
    v->pitch = 60 << 8;
    v->meg = 0;
    v->cap = 0;
    v->accented = 0;
    v->sounding = 0;
    for (i = 0; i < 4; i++)
        v->y[i] = 0;
    v->g = 0;
    v->gain = 0;
}

/* The polyBLEP residual for a phase t (Q16) within one increment dt (Q16) of
 * a step, with inv = 0xffffffff / dt. Returns Q14, in [-ONE, ONE]. */
static acid_s32 blep(acid_u32 t, acid_u32 dt, acid_u32 inv)
{
    acid_s32 x;
    if (t < dt) {
        x = (acid_s32)((t * inv) >> 16);  /* t / dt, Q16; t * inv < 2^32 */
        return (2 * x - (((x >> 1) * (x >> 1)) >> 14) - 65536) >> 2;
    }
    if (t > 65535u - dt) {
        x = (acid_s32)(((65536u - t) * inv) >> 16);
        return (65536 - 2 * x + (((x >> 1) * (x >> 1)) >> 14)) >> 2;
    }
    return 0;
}

/* diff x g / 2^15 for a Q22 difference (|diff| < 2^25) and g < 2^15,
 * split so that no product passes 2^31 and the low bits are kept. */
static acid_s32 stage(acid_s32 diff, acid_s32 g)
{
    return (((diff >> 10) * g) >> 5) + (((diff & 1023) * g) >> 15);
}

/* Cubic soft clip on [-2, 2] (Q14 = +-32768): slope 1 at 0, flat at the ends. */
static acid_s32 soft(acid_s32 u)
{
    acid_s32 c;
    u = clamp(u, -32768, 32768);
    c = (((u * u) >> 15) * u) >> 15;      /* u^3 / 4 in Q14 terms */
    return u - ((c * 21845) >> 16);       /* u - u^3 / 12 */
}

void acid_block(struct acid_voice *v, const struct acid_in *in, acid_s32 *acc)
{
    acid_u32 inc, dt, inv, g0, g1, gain0, gain1, i, wave, k, drive, decay;
    acid_s32 note, target, a;

    /* A new note: the pitch jumps and the envelope restarts, unless it
     * slides in from a sounding note (legato: glide, no restart). */
    if (in->trig) {
        if (!(in->slide && v->sounding)) {
            v->pitch = in->pitch;
            v->meg = 1u << 30;
            v->accented = in->accented;
        } else if (in->accented && !v->accented) {
            v->accented = 1;
        }
        v->sounding = 1;
    }
    /* Glide: a one-pole move towards the target, per block. SLD 0 is
     * instant; 127 takes about 400 ms. */
    target = in->pitch;
    if (in->slide && in->slide_time) {
        acid_s32 shift = 1 + (acid_s32)(in->slide_time >> 4);   /* 1..8 */
        acid_s32 step = (target - v->pitch) >> shift;
        if (step == 0)
            v->pitch = target;
        else
            v->pitch += step;
    } else {
        v->pitch = target;
    }

    /* The MEG: exponential decay per block; an accented note uses the short one. */
    decay = v->accented ? ACID_ACCENT_DECAY : (in->decay > 127u ? 127u : in->decay);
    v->meg = (v->meg >> 14) * acid_decay[decay];             /* Q16 x Q16 -> Q32 >> 2 = Q30 */

    /* The accent capacitor follows MEG x ACC: quick to charge, slow to leak,
     * so a run of accents climbs. */
    a = v->accented ? (acid_s32)(((v->meg >> 16) * (in->accent > 127u ? 127u : in->accent)) >> 7) : 0;
    if (a > v->cap)
        v->cap += (a - v->cap) >> ACID_CAP_CHARGE;
    else
        v->cap += (a - v->cap) >> ACID_CAP_LEAK;

    /* Cutoff as a note number: CUT spans note 24..120, ENV MOD adds up to
     * 60 semitones of MEG, the accent capacitor up to 24 more. */
    note = (24 << 8) + (acid_s32)(in->cutoff > 127u ? 127u : in->cutoff) * 192;
    note += (acid_s32)(((v->meg >> 16) * (in->envmod > 127u ? 127u : in->envmod)) >> 7) * 60 >> 6;
    note += v->cap * 24 >> 6;
    note = clamp(note, 0, 135 * 256 - 1);
    {
        acid_u32 n = (acid_u32)note >> 8, f = (acid_u32)note & 255u;
        g1 = acid_cutoff_g[n] + (((acid_cutoff_g[n + 1 > 135u ? 135u : n + 1] - acid_cutoff_g[n]) * f) >> 8);
    }
    g0 = v->g ? v->g : g1;
    v->g = g1;
    /* Resonance: feedback 0 .. 3.9 (Q12). */
    k = (in->reso > 127u ? 127u : in->reso) * 126u;
    /* Output gain, Q12: LEV, then up to +3.5 dB from the accent capacitor. */
    gain1 = ((in->level > 127u ? 127u : in->level) * 4096u) / 127u;
    gain1 += (gain1 * (acid_u32)v->cap) >> 15;
    /* Make up some of the level the resonance takes (up to +3.5 dB). */
    gain1 += (gain1 * k) >> 15;
    gain0 = v->sounding && v->gain ? v->gain : gain1;
    v->gain = gain1;
    if (!v->sounding)
        return;

    inc = acid_increment(v->pitch);
    dt = inc >> 16;
    if (dt == 0)
        dt = 1;
    inv = 0xffffffffu / dt;
    wave = in->wave < ACID_WAVES ? in->wave : ACID_SAW;
    drive = 4096u + (in->drive > 127u ? 127u : in->drive) * 96u;  /* Q12: 1 .. 4 */

    for (i = 0; i < ACID_BLOCK; i++) {
        acid_u32 t = v->phase >> 16;
        acid_s32 x, u, g, out, gain;
        if (wave == ACID_SAW) {
            x = (acid_s32)t - 32768;          /* -1 .. 1 in Q15, as Q14 x2 */
            x >>= 1;
            x -= blep(t, dt, inv);
        } else if (wave == ACID_SQUARE) {
            x = t < 32768u ? ONE : -ONE;
            x += blep(t, dt, inv);
            x -= blep((t + 32768u) & 65535u, dt, inv);
        } else {
            x = (acid_s32)t - 32768;
            x = (x < 0 ? -x : x) - 16384;      /* triangle, Q14 */
        }
        v->phase += inc;
        /* Drive into the filter (soft-clipped), then four one-pole stages
         * with the fourth's output fed back through the soft clip. */
        x = soft((x * (acid_s32)drive) >> 12);
        g = (acid_s32)(g0 + (((acid_s32)(g1 - g0) * (acid_s32)i) >> 5));
        u = soft(x - (((v->y[3] >> 8) * (acid_s32)k) >> 12)) << 8;
        v->y[0] += stage(u - v->y[0], g);
        v->y[1] += stage(v->y[0] - v->y[1], g);
        v->y[2] += stage(v->y[1] - v->y[2], g);
        v->y[3] += stage(v->y[2] - v->y[3], g);
        out = clamp(v->y[3] >> 6, -131071, 131071);                 /* Q16 */
        gain = (acid_s32)(gain0 + (((acid_s32)(gain1 - gain0) * (acid_s32)i) >> 5));
        /* Q16 x Q12 = Q28: 1.0 sits at -12 dB below the Q30 full scale. */
        acc[i] += clamp(out * gain, 1 - (1 << 30), (1 << 30) - 1);
    }
}
