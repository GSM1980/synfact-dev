/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's voice (engine.h). The oscillator works in Q14 (16384 = 1.0);
 * the filter and the high-passes in Q22, multiplied by Q15 coefficients in
 * two halves (mul15), so every product stays under 2^31.
 */
#include "engine.h"
#include "tables.h"

#define ONE14 16384
#define VCA_ATTACK_BLOCKS 5u          /* 3.3 ms */

static acid_s32 clamp(acid_s32 x, acid_s32 lo, acid_s32 hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

static acid_u32 knob(acid_u32 x)
{
    return x > 127u ? 127u : x;
}

/* x * c / 2^15 for |x| < 2^25 and 0 <= c < 2^15, keeping the low bits. */
static acid_s32 mul15(acid_s32 x, acid_s32 c)
{
    return (((x >> 10) * c) >> 5) + (((x & 1023) * c) >> 15);
}

/* x * c / 2^15 to 2^-17 of full scale, in one multiply, for |x| < 2^25 and
 * 0 <= c < 2^15 (0.4.0): where the result is not integrated by a filter
 * state, the low bits that mul15 keeps are far below the output's LSB. */
static acid_s32 mul15f(acid_s32 x, acid_s32 c)
{
    return ((x >> 8) * c) >> 7;
}

acid_u32 acid_increment(acid_s32 pitch8)
{
    acid_s32 fine, octave;
    /* MIDI 0 .. 131.9 (the table's top octave starts at 120). */
    pitch8 = clamp(pitch8, 0, 132 * 256 - 1);
    fine = pitch8 >> 4;                    /* 1/16 semitones */
    octave = 0;
    while (fine < 120 * 16) {
        fine += 12 * 16;
        octave++;
    }
    return acid_pitch_top[fine - 120 * 16] >> octave;
}

void acid_init(struct acid_voice *v)
{
    unsigned i;
    v->phase = 0;
    v->pitch = 60 << 8;
    v->meg = 0;
    v->vca = 0;
    v->attack = 0;
    v->cap = 0;
    v->accented = 0;
    v->sounding = 0;
    for (i = 0; i < 4; i++)
        v->s[i] = 0;
    v->fb = v->hin = v->hout = v->osc = v->tone = 0;
    v->gain = 0;
}

/* The polyBLEP residual for a phase t (Q16) within one increment dt (Q16) of
 * a step, with inv = 0xffffffff / dt. Returns Q14, in [-ONE14, ONE14]. */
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

/* Cubic soft clip on [-2, 2] (Q14 = +-32768): slope 1 at 0, flat at the ends. */
static acid_s32 soft(acid_s32 u)
{
    acid_s32 c;
    u = clamp(u, -32768, 32768);
    c = (((u * u) >> 15) * u) >> 15;      /* u^3 / 4 in Q14 terms */
    return u - ((c * 21845) >> 16);       /* u - u^3 / 12 */
}

/* The output's soft limiter (0.7.0), Q28 (2^29 is full scale once doubled):
 * straight up to K = 0.75 x 2^29 (-2.5 dB), then 2^29 - 2^54 / (|p| - 2^28),
 * which leaves the knee with slope 1 and never reaches 2^29. One divide,
 * only above the knee. */
static acid_s32 limit(acid_s32 p)
{
    acid_u32 a = p < 0 ? 0u - (acid_u32)p : (acid_u32)p;
    if (a <= 3u << 27)
        return p;
    a = (1u << 29) - (((1u << 31) / ((a - (1u << 28)) >> 12)) << 11);
    return p < 0 ? -(acid_s32)a : (acid_s32)a;
}

/* A trapezoidal one-pole low-pass step (Q22): returns the low-pass of x. */
static acid_s32 tpt(acid_s32 *s, acid_s32 x, acid_s32 g)
{
    acid_s32 v = mul15(x - *s, g), y = v + *s;
    *s = y + v;
    return y;
}

/* The distortions (0.6.0), on the filter's output in Q16 (65536 = 1.0)
 * after the drive gain: bounded (|y| < 2^17), silent in silence (no DC at
 * rest), no division. soft4 is soft() in Q16: flat beyond +-2. */
static acid_s32 soft4(acid_s32 u)
{
    return soft(clamp(u, -131072, 131072) >> 2) << 2;
}

static acid_s32 distort(acid_u32 type, acid_s32 u)
{
    acid_s32 v, m;
    switch (type) {
    case ACID_OVERDRIVE:          /* soft, asymmetric: even harmonics, like a tube */
        return soft4(u + 16384) - soft4(16384);
    case ACID_DISTORTION:         /* the same curve, symmetric, hit much harder */
        return soft4(u);
    case ACID_FUZZ:               /* clipped, with a crossover gap: spitting, broken */
        v = soft4(u);
        v = v > 13107 ? v - 13107 : v < -13107 ? v + 13107 : 0;
        return v + (v >> 2);
    case ACID_FOLD:               /* a triangle fold at +-1: overtones that move with DRIV */
        m = (u + 65536) & 262143;  /* period 4.0 */
        return (m < 131072 ? m : 262144 - m) - 65536;
    default:
        return u;
    }
}

/* DRIV's gain into each distortion, Q8 per knob step (1x at 0): up to
 * 12x, 32x, 40x and 8x. */
static const unsigned short acid_dist_gain[ACID_DISTS] = {0, 22, 62, 78, 14};

/* floor(sqrt(x)), for the distortion's make-up once a block. */
static acid_u32 isqrt(acid_u32 x)
{
    acid_u32 r = 0, b = 1u << 30;
    while (b > x)
        b >>= 2;
    while (b) {
        if (x >= r + b) {
            x -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
        b >>= 2;
    }
    return r;
}

void acid_block(struct acid_voice *v, const struct acid_in *in, acid_s32 *acc)
{
    acid_u32 inc, dt, inv, gain0, gain1, i, wave, drive, coef, charge, dist, dgain, tone, makeup;
    acid_s32 note, a, g, g2, g4, c1, c2, c3, c4, k, kh, d, meg14;

    /* A new note: the pitch jumps and both envelopes restart, unless it
     * slides in from a sounding note (legato: glide, nothing restarts). */
    if (in->trig) {
        if (!(in->slide && v->sounding)) {
            v->pitch = in->pitch;
            v->meg = 1u << 30;
            v->attack = VCA_ATTACK_BLOCKS;
            v->accented = in->accented;
        } else if (in->accented) {
            v->accented = 1;
        }
        v->sounding = 1;
    }
    if (!v->sounding)
        return;

    /* Glide: an RC towards the target, per block (the 303's is about 60 ms). */
    if (in->slide) {
        coef = acid_slide[knob(in->slide_time)];
        v->pitch = in->pitch + (((v->pitch - in->pitch) * (acid_s32)(coef >> 1)) >> 15);
    } else {
        v->pitch = in->pitch;
    }

    /* The MEG decays; an accented note uses the short decay. */
    coef = v->accented ? ACID_ACCENT_DECAY : acid_decay[knob(in->decay)];
    v->meg = (v->meg >> 16) * coef;                         /* Q14 x Q16 = Q30 */
    meg14 = (acid_s32)(v->meg >> 16);

    /* The VCA: a short linear attack, then a slow decay. */
    if (v->attack) {
        v->vca += ((1u << 30) - v->vca) / v->attack;
        v->attack--;
    } else {
        v->vca = (v->vca >> 16) * ACID_VCA_DECAY;              /* Q14 x Q16 = Q30 */
    }

    /* The accent capacitor follows MEG x ACC; the resonance slows it. */
    a = v->accented ? (meg14 * (acid_s32)knob(in->accent)) >> 7 : 0;
    charge = 4u + knob(in->reso) * 3u / 127u;
    if (a > v->cap)
        v->cap += (a - v->cap) >> charge;
    else
        v->cap += (a - v->cap) >> (charge + 2u);

    /* Cutoff as a note number. CUT sets the base (G3 .. C#7); ENV MOD
     * lowers it by up to 10 semitones and sweeps up to 50 above it with the
     * MEG; the accent capacitor adds up to 30 more. */
    note = (55 << 8) + (acid_s32)knob(in->cutoff) * 85;
    note -= (acid_s32)knob(in->envmod) * 20;
    note += ((meg14 * (acid_s32)knob(in->envmod)) >> 7) * 50 >> 6;
    note += v->cap * 30 >> 6;
    note = clamp(note, 0, 135 * 256 - 1);
    {
        acid_u32 n = (acid_u32)note >> 8, f = (acid_u32)note & 255u;
        acid_u32 n1 = n + 1 > 135u ? 135u : n + 1;
        g = (acid_s32)acid_cutoff_g[n] + ((((acid_s32)acid_cutoff_g[n1] - (acid_s32)acid_cutoff_g[n]) * (acid_s32)f) >> 8);
    }
    /* The four stages' coefficients, and the loop solved for its input:
     * y4 = G^4 u + S;  u = (x - k H (S - fb)) / (1 + k H G^4). */
    g2 = (g * g) >> 15;
    g4 = (g2 * g2) >> 15;
    c4 = 32768 - g;
    c3 = (g * c4) >> 15;
    c2 = (g * c3) >> 15;
    c1 = (g * c2) >> 15;
    k = (acid_s32)knob(in->reso) * 126;                       /* Q12, 0 .. 3.9 */
    kh = (k * (32768 - (acid_s32)ACID_G_FEEDBACK_HP)) >> 15;   /* Q12 */
    d = (acid_s32)((4096u << 15) / (acid_u32)(4096 + ((kh * g4) >> 15)));   /* Q15 */
    if (d > 32767)
        d = 32767;

    /* Output gain, Q12: LEV x VCA, up to +9.5 dB from the accent capacitor,
     * and up to +3.5 dB to make up what the resonance takes. */
    gain1 = (knob(in->level) * 4096u) / 127u;
    gain1 = (gain1 * (v->vca >> 16)) >> 14;
    gain1 += (gain1 * (acid_u32)v->cap) >> 13;
    gain1 += (gain1 * (acid_u32)k) >> 15;
    if (gain1 > 16383u)         /* 0.7.0: |out x gain| stays < 2^31 */
        gain1 = 16383u;
    gain0 = v->gain ? v->gain : gain1;
    v->gain = gain1;

    inc = acid_increment(v->pitch);
    dt = inc >> 16;
    if (dt == 0)
        dt = 1;
    inv = 0xffffffffu / dt;
    wave = in->wave < ACID_WAVES ? in->wave : ACID_SAW;
    dist = in->dist < ACID_DISTS ? in->dist : ACID_PRE;
    /* PRE: DRIV into the filter, 1 .. 8 (0.6; 1 .. 4 before). The post
     * types keep a fixed, light input drive and work after the filter. */
    drive = dist == ACID_PRE ? 4096u + knob(in->drive) * 225u : 4096u + 20u * 96u;   /* Q12 */
    dgain = 256u + knob(in->drive) * acid_dist_gain[dist];   /* Q8 */
    /* Make-up 1 / sqrt(gain), Q12: DRIV changes the character more than
     * the level (about +3 dB at most instead of +14). */
    makeup = 65536u / isqrt(dgain);
    /* DTON: a one-pole low-pass after the distortion, from about 470 Hz
     * (0) to open (127, bypassed). */
    tone = knob(in->tone) >= 127u ? 0u : acid_cutoff_g[70u + (knob(in->tone) * 65u) / 127u];

    for (i = 0; i < ACID_BLOCK; i++) {
        acid_u32 t = v->phase >> 16;
        acid_s32 x, u, s, y, out, gain;
        if (wave == ACID_SAW) {
            x = ((acid_s32)t - 32768) >> 1;
            x -= blep(t, dt, inv);
        } else if (wave == ACID_SQUARE) {
            x = t < 32768u ? ONE14 : -ONE14;
            x += blep(t, dt, inv);
            x -= blep((t + 32768u) & 65535u, dt, inv);
        } else {
            /* 0.6.0: three times as hot (+-3.0), so the input drive rounds it into
             * a soft trapezoid whose overtones the filter can sweep; a plain
             * triangle has almost none, and sounded dull and quiet. */
            x = (acid_s32)t - 32768;
            x = ((x < 0 ? -x : x) - ONE14) * 3;
        }
        v->phase += inc;
        /* Drive (soft-clipped), rounded edges, then the input coupling's high-pass. */
        x = soft((x * (acid_s32)drive) >> 12) << 8;            /* Q22 */
        {   /* the edge rounding (g 0.25): one multiply is enough */
            acid_s32 w = mul15f(x - v->osc, ACID_G_OSC_LP);
            x = w + v->osc;
            v->osc = x + w;
        }
        x -= tpt(&v->hin, x, ACID_G_INPUT_HP);
        /* The filter: solve for the stages' input, clip it softly, run the
         * stages, then the feedback path's high-pass. */
        s = mul15f(v->s[0], c1) + mul15f(v->s[1], c2) + mul15f(v->s[2], c3) + mul15f(v->s[3], c4);
        /* 0.7.0: bounded to +-4.0 (the soft clip after it ends at +-2.0), so
         * mul15f cannot wrap at RES 127 while the cutoff falls fast. */
        u = mul15f(clamp(x - ((((s - v->fb) >> 8) * kh) >> 4), -(1 << 24), 1 << 24), d);
        u = soft(u >> 8) << 8;
        y = tpt(&v->s[0], u, g);
        y = tpt(&v->s[1], y, g);
        y = tpt(&v->s[2], y, g);
        y = tpt(&v->s[3], y, g);
        tpt(&v->fb, y, ACID_G_FEEDBACK_HP);
        /* The distortion after the filter (Q16), its tone, then the output
         * coupling's high-pass (which also takes any DC it made), then the gain. */
        if (dist != ACID_PRE) {
            acid_s32 d = clamp(y >> 6, -131071, 131071);
            d = distort(dist, (d * (acid_s32)dgain) >> 8);   /* |d x dgain| < 2^31 */
            if (tone)
                d = tpt(&v->tone, d, (acid_s32)tone);
            y = ((d * (acid_s32)makeup) >> 12) * 48;            /* x 0.75, back to Q22 */
        }
        y -= tpt(&v->hout, y, ACID_G_OUTPUT_HP);
        out = clamp(y >> 6, -131071, 131071);                   /* Q16 */
        gain = (acid_s32)(gain0 + (((acid_s32)(gain1 - gain0) * (acid_s32)i) >> 5));
        /* Q16 x Q12 = Q28, doubled (0.5.0): 1.0 sits 6 dB below the Q30
         * full scale (12 dB in 0.4, quieter than the other machines). */
        acc[i] += limit(out * gain) * 2;
    }
}
