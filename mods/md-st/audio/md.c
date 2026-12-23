/* SPDX-License-Identifier: GPL-2.0-or-later
 * md.c - the MD machine's AUDIO: one Machinedrum voice per track, chosen by
 * TYPE, at the Machinedrum's 44.1 kHz and resampled to the Syntakt's 48 kHz,
 * then through the track's stock chain as the sample machines are.
 *
 * Controls 0..7 are the voice's eight knobs (0..127 in the Sound word's high
 * byte); control 8 is TYPE, which a note latches, as on the Machinedrum: a
 * p-locked TYPE changes the voice step by step. The knobs reach the voice
 * through its own control clock (mdkit), which applies them at its blocks: a
 * turned knob glides there, a note takes them at once (md_snap).
 *
 * A loaded voice renders every block, including before the first note and
 * after its tail. This keeps the synthesis state advancing during transport
 * stops and quiet passages.
 */
#include <syntakt/audio-hot.h>
#include <syntakt/machines.h>
#include "md-voices.h"
#include "voices/md-native.h"
#include "native/efm-rate.h"
#include "native/md_note.h"

/* The stock routines and memory this file uses; tests/md_st_glue_check.c
 * defines its own before including it. */
#ifndef MD_STOCK
#define MD_EXTENDED st_machine_extended
#define MD_TRACK_BASE 0x80000000u
#define MD_SCRATCH_A ((int32_t *)0x80008c60u)
#define MD_TWINSHOT_UPDATE(pitch, voice, native) md_voice_update_native(pitch, voice, native)

/* The two TwinShot sources always receive centre pitch, no slice, equal
 * levels and a centred source filter. Set the same source fields and
 * reset both native readers when a note arrives. The remaining pitch
 * calculation takes the MAC state on entry exactly
 * as the first source does in the full native update. */
ST_AUDIO_HOT(20,md_voice_update_native)
static __attribute__((noinline)) void md_voice_update_native(uint32_t pitch, uint32_t *v,
                                                            const unsigned short *native)
{
    uint32_t mac, pending;
    __asm__ volatile ("move.l %%macsr,%0\n\tmove.l %%acc0,%1" : "=r" (mac), "=r" (pending));
    if ((mac & 0x70u) != 0x20u) {
        ((void (*)(uint32_t, void *, const void *))0x400097dcu)(pitch, v, native);
        return;
    }

    const uint32_t increment = (uint32_t)(*(const int32_t *)0x8000a888u >> 18);
    if (pending)
        ((void (*)(uint32_t, int32_t, void *))0x40006704u)(pitch, 0x4000, v + 0x6b0 / 4);
    else
        v[0x6c8 / 4] = increment;
    v[0x6ec / 4] = increment;
    v[0x3e8 / 4] = 0x80000000u;
    v[0x3f0 / 4] = 0x80000000u;
    v[0x6f8 / 4] = *(const uint32_t *)0x40014b7cu;
    v[0x6fc / 4] = *(const uint32_t *)0x40014980u;
    v[0x6f4 / 4] = v[0x3ec / 4];
    v[0x3ec / 4] = 0;

    const uint32_t *const sample_zero = (const uint32_t *)0x4404f754u;
    const uint32_t len = sample_zero[0];
    const uint32_t frames = (len > 524287u ? 524287u : len) << 12;
    const uint32_t sample = sample_zero[1];
    if (len || v[0x38 / 4]) {
        v[0x6b4 / 4] = v[0x6d8 / 4] = sample;
        v[0x6c0 / 4] = v[0x6e4 / 4] = frames;
    }
    if (v[0x38 / 4]) {
        v[0x700 / 4] = v[0x704 / 4] = 0;
        v[0x6b0 / 4] = v[0x6d4 / 4] = sample;
        v[0x6bc / 4] = v[0x6e0 / 4] = frames;
        v[0x6b8 / 4] = v[0x6dc / 4] = 0;
        v[0x6c4 / 4] = v[0x6e8 / 4] = !!len;
        /* md_update sets both channel targets and their history after us. */
    }
    v[0x6cc / 4] = 0;
    v[0x6f0 / 4] = 0;
    /* md_update sets both channel targets immediately after this call.
     * Set the MAC flags as the last product in the native update does. */
    uint32_t unused;
    __asm__ volatile ("mac.l %1,%2,%%acc0\n\tmovclr.l %%acc0,%0"
                      : "=d" (unused) : "r" (0u), "r" (0u));
}
#define MD_TWINSHOT_CHAIN(a, b, out, locals, voice) do { \
    uint32_t *const filter = (uint32_t *)((unsigned char *)(voice) + 0x6f8); \
    const uint32_t dc_only = (1u << s->loaded) & 0x7bc03ffeu; \
    if (dc_only && filter[0] == 0x711be2a8u && filter[1] == 0x000ab845u) { \
        ((void (*)(void *))0x40003d42u)(voice); \
        if (!md_voice_filter_gain(a, out, filter, voice)) { \
            md_voice_filter_highpass(a, filter); \
            md_voice_gain(a, out, voice); \
        } \
    } else { \
        md_voice_filter(a, filter); \
        ((void (*)(void *))0x40003d42u)(voice); \
        md_voice_gain(a, out, voice); \
    } \
} while (0)

/* The stock TwinShot filter's DC tracker (c2 = 0x000ab845, about 5 Hz, stepped
 * twice a sample), as one step a sample: TRX's output stage and the PI voices
 * (MD 0.4.2). A tracker stepped once in eight samples left a staircase of its
 * own: lines at 6 kHz plus and minus the voice's partials, about 60 dB under it. */
#define MD_TRX_DC_COEFFICIENT (2 * 0x000ab845)

/* PI voices synthesized from a reduced-rate block already interpolate
 * before output. Test the response with the native DC blocker alone. */
static __attribute__((noinline)) void md_voice_filter_highpass(int32_t *buffer, uint32_t *state)
{
    const int32_t *end = buffer + 32;
    int32_t history = (int32_t)state[3], word, delta;
    const int32_t coefficient = MD_TRX_DC_COEFFICIENT;
    state[2] = (uint32_t)buffer[31];
    __asm__ volatile (
        "1:\n\t"
        ".rept 2\n\t"
        "move.l (%[p]),%[word]\n\tsub.l %[history],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c],%[word],%%acc0\n\tmove.l %[word],(%[p])+\n\t"
        "movclr.l %%acc0,%[delta]\n\tadd.l %[delta],%[history]\n\t"
        ".endr\n\t"
        "cmpa.l %[end],%[p]\n\tbne.s 1b"
        : [p] "+&a" (buffer), [history] "+&d" (history), [word] "=&d" (word), [delta] "=&d" (delta)
        : [c] "a" (coefficient), [end] "a" (end)
        : "cc", "memory");
    state[3] = (uint32_t)history;
}

/* The stock declick stage updates only gain state. When the first gain
 * is exact unity and the second ramp is flat, apply it while the DC-
 * corrected sample is in a register. Other voice states use both ramps. */
static __attribute__((noinline)) int md_voice_filter_gain(int32_t *buffer, int32_t *out,
                                                          uint32_t *state, uint32_t *voice)
{
    const uint32_t unity = 0x80000000u;
    if (voice[0x34 / 4] || voice[0x3d0 / 4] != unity ||
        (!(voice[0x38 / 4] && voice[0x3e8 / 4] == unity) && voice[0x3d4 / 4] != unity) ||
        voice[2] != voice[6]) return 0;
    uint32_t mode;
    __asm__ volatile ("move.l %%macsr,%0" : "=d" (mode));
    if ((mode & 0x70u) != 0x20u) return 0;
    const int32_t ramp = (int32_t)voice[6];
    const int32_t *end = buffer + 32;
    int32_t history = (int32_t)state[3], word, delta;
    const int32_t coefficient = MD_TRX_DC_COEFFICIENT;
    state[2] = (uint32_t)buffer[31];
    __asm__ volatile (
        "1:\n\t"
        ".rept 2\n\t"
        "move.l (%[p])+,%[word]\n\tsub.l %[history],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c],%[word],%%acc0\n\tmovclr.l %%acc0,%[delta]\n\t"
        "mac.l %[ramp],%[word],%%acc0\n\tadd.l %[delta],%[history]\n\t"
        "movclr.l %%acc0,%[word]\n\tmove.l %[word],(%[out])+\n\t"
        ".endr\n\t"
        "cmpa.l %[end],%[p]\n\tbne.s 1b"
        : [p] "+&a" (buffer), [history] "+&d" (history), [word] "=&d" (word), [delta] "=&d" (delta),
          [out] "+&a" (out)
        : [c] "a" (coefficient), [end] "a" (end), [ramp] "d" (ramp)
        : "cc", "memory");
    state[3] = (uint32_t)history;
    voice[0x3d4 / 4] = unity;
    voice[7] = voice[3];
    return 1;
}

/* The same two saturated one-poles as the native in-place sample
 * filter. Keep the coefficients and history in registers for the block. */
static __attribute__((noinline)) void md_voice_filter(int32_t *buffer, uint32_t *state)
{
    const int32_t c1 = (int32_t)state[0], c2 = (int32_t)state[1];
    int32_t first = (int32_t)state[2], second = (int32_t)state[3];
    int32_t word, a, b;
    const int32_t *end = buffer + 32;
    uint32_t mac, pending;
    __asm__ volatile ("move.l %%macsr,%0\n\tmove.l %%acc0,%1" : "=r" (mac), "=r" (pending));
    if (c1 >= 0 && c2 >= 0 && (mac & 0x70u) == 0x20u && !pending) {
        /* With positive fractional coefficients, each midpoint lies
         * between its input and prior state. The midpoint adds cannot
         * saturate. The end-of-sample extrapolation still saturates. */
        __asm__ volatile (
            "1:\n\t"
        "move.l (%[p]),%[word]\n\tsub.l %[first],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c1],%[word],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "add.l %[a],%[first]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c2],%[word],%%acc0\n\tmovclr.l %%acc0,%[b]\n\t"
        "add.l %[b],%[second]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "move.l %[word],(%[p])+\n\t"
        "add.l %[a],%[first]\n\tsats.l %[first]\n\t"
        "add.l %[b],%[second]\n\tsats.l %[second]\n\t"
        "move.l (%[p]),%[word]\n\tsub.l %[first],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c1],%[word],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "add.l %[a],%[first]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c2],%[word],%%acc0\n\tmovclr.l %%acc0,%[b]\n\t"
        "add.l %[b],%[second]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "move.l %[word],(%[p])+\n\t"
        "add.l %[a],%[first]\n\tsats.l %[first]\n\t"
        "add.l %[b],%[second]\n\tsats.l %[second]\n\t"
        "cmpa.l %[end],%[p]\n\tbne.w 1b"
        : [p] "+&a" (buffer), [first] "+&d" (first), [second] "+&d" (second),
          [word] "=&d" (word), [a] "=&d" (a), [b] "=&d" (b)
        : [c1] "a" (c1), [c2] "a" (c2), [end] "a" (end)
        : "cc","memory");
    } else {
    __asm__ volatile (
        "1: move.l (%[p]),%[word]\n\tsub.l %[first],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c1],%[word],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "add.l %[a],%[first]\n\tsats.l %[first]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c2],%[word],%%acc0\n\tmovclr.l %%acc0,%[b]\n\t"
        "add.l %[b],%[second]\n\tsats.l %[second]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "move.l %[word],(%[p])+\n\t"
        "add.l %[a],%[first]\n\tsats.l %[first]\n\t"
        "add.l %[b],%[second]\n\tsats.l %[second]\n\t"
        "cmpa.l %[end],%[p]\n\tbne.s 1b"
        : [p] "+&a" (buffer), [first] "+&d" (first), [second] "+&d" (second),
          [word] "=&d" (word), [a] "=&d" (a), [b] "=&d" (b)
        : [c1] "a" (c1), [c2] "a" (c2), [end] "a" (end)
        : "cc","memory");
    }
    state[2] = (uint32_t)first;
    state[3] = (uint32_t)second;
}

/* The regular two-pole filter and the flat native gain share the same
 * sample register. This path keeps the original fixed-point operations. */
ST_AUDIO_HOT(20,md_efm_filter_gain)
static __attribute__((noinline)) int md_efm_filter_gain(const int32_t *buffer, int32_t *out,
                                                       uint32_t *state, uint32_t *voice)
{
    const uint32_t unity = 0x80000000u;
    if (voice[0x34 / 4] || voice[0x3d0 / 4] != unity ||
        (!(voice[0x38 / 4] && voice[0x3e8 / 4] == unity) && voice[0x3d4 / 4] != unity) ||
        voice[2] != voice[6]) return 0;
    const int32_t c1 = (int32_t)state[0], c2 = (int32_t)state[1];
    if (c1 < 0 || c2 < 0) return 0;

    uint32_t mode, pending;
    __asm__ volatile ("move.l %%macsr,%0\n\tmove.l %%acc0,%1" : "=r" (mode), "=r" (pending));
    if ((mode & 0x70u) != 0x20u || pending) return 0;

    int32_t first = (int32_t)state[2], second = (int32_t)state[3];
    int32_t word, a, b;
    const int32_t *end = buffer + 32;
    const int32_t ramp = (int32_t)voice[6];
    __asm__ volatile (
        "1:\n\t.rept 4\n\t"
        "move.l (%[p])+,%[word]\n\tsub.l %[first],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c1],%[word],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "add.l %[a],%[first]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[c2],%[word],%%acc0\n\tmovclr.l %%acc0,%[b]\n\t"
        "add.l %[b],%[second]\n\t"
        "move.l %[first],%[word]\n\tsub.l %[second],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
        "move.l %[word],(%[out])+\n\t"
        "add.l %[a],%[first]\n\tsats.l %[first]\n\t"
        "add.l %[b],%[second]\n\tsats.l %[second]\n\t"
        ".endr\n\tcmpa.l %[end],%[p]\n\tbne.w 1b"
        : [p] "+&a" (buffer), [out] "+&a" (out), [first] "+&d" (first), [second] "+&d" (second),
          [word] "=&d" (word), [a] "=&d" (a), [b] "=&d" (b)
        : [c1] "a" (c1), [c2] "a" (c2), [end] "a" (end), [ramp] "r" (ramp)
        : "cc", "memory");
    state[2] = (uint32_t)first;
    state[3] = (uint32_t)second;
    voice[0x3d4 / 4] = unity;
    voice[7] = voice[3];
    return 1;
}

/* The mono form of the native sample gains (samplers-st/audio/voice-stereo.c).
 * MD renders only the first buffer. Keep the two native gain steps, their
 * saturation, and the final voice state under the caller's MACSR. */
static __attribute__((noinline)) void md_voice_gain(int32_t *buffer, int32_t *out, uint32_t *v)
{
    if (v[0x34 / 4]) v[0x3d0 / 4] = 0;
    else if (v[0x38 / 4] && v[0x3e8 / 4] == 0x80000000u)
        v[0x3d4 / 4] = v[0x3d0 / 4];
    const int32_t target = (int32_t)v[0x3d0 / 4];
    int32_t gain = (int32_t)v[0x3d4 / 4];
    int32_t delta = target;
    __asm__ ("sub.l %[start],%[delta]\n\tsats.l %[delta]"
              : [delta] "+d" (delta) : [start] "d" (gain) : "cc");
    const int32_t step = delta >> 5;
    const uint32_t stop = v[2];
    int32_t ramp = (int32_t)v[6];
    const int32_t slope = (int32_t)(stop - (uint32_t)ramp) >> 5;
    const int32_t *end = buffer + 32;
    int32_t word;
    uint32_t mac_mode = 0;
    if (!step && !slope && gain == (-2147483647 - 1))
        __asm__ volatile ("move.l %%macsr,%0" : "=d" (mac_mode));
    if ((mac_mode & 0x70u) == 0x20u) {
        /* The filter and declick leave ACC0 clear. Signed fractional
         * MSAC at negative full scale then gives its input exactly. */
        __asm__ volatile (
            "1: move.l (%[buffer])+,%[word]\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\t"
            "move.l (%[buffer])+,%[word]\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\tcmpa.l %[end],%[buffer]\n\tbne.s 1b"
            : [buffer] "+&a" (buffer), [out] "+&a" (out), [word] "=&d" (word)
            : [end] "a" (end), [ramp] "r" (ramp)
            : "cc", "memory");
    } else if (!step && !slope) {
        /* Substitute a single fixed-gain loop when both native ramps are flat. */
        __asm__ volatile (
            "1: move.l (%[buffer]),%[word]\n\t"
            "msac.l %[gain],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[buffer])+\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\t"
            "move.l (%[buffer]),%[word]\n\t"
            "msac.l %[gain],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[buffer])+\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\t"
            "cmpa.l %[end],%[buffer]\n\tbne.s 1b"
            : [buffer] "+&a" (buffer), [out] "+&a" (out), [word] "=&d" (word)
            : [end] "a" (end), [gain] "r" (gain), [ramp] "r" (ramp)
            : "cc", "memory");
    } else {
        __asm__ volatile (
            "1: move.l (%[buffer]),%[word]\n\t"
            "msac.l %[gain],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[buffer])+\n\t"
            "add.l %[step],%[gain]\n\tsats.l %[gain]\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\t"
            "add.l %[slope],%[ramp]\n\tcmpa.l %[end],%[buffer]\n\tbne.s 1b"
            : [buffer] "+&a" (buffer), [out] "+&a" (out), [gain] "+&d" (gain),
              [ramp] "+&d" (ramp), [word] "=&d" (word)
            : [end] "a" (end), [step] "d" (step), [slope] "d" (slope)
            : "cc", "memory");
    }
    v[0x3d4 / 4] = (uint32_t)target;
    v[6] = stop;
    v[7] = v[3];
}

#endif

#define MD_TRACKS 8u
/* 44100 / 48000 = 147 / 160: the voice advances 147/160 of a sample per output */
#define MD_STEP 147u
#define MD_UNIT 160u
#define MD_TRX_TYPES 0x00003ffeu
/* MD 0.4.2: PI-MT and ML (24, 25) give words at 22,050 Hz too (native/pi_quarter_out.h). */
#define MD_RATE_HALF (0x7bc00000u | MD_EFM_RATE_HALF)
#define MD_RATE_QUARTER 0x00000000u

struct md_track {
    uint32_t loaded;                      /* voice index + 1; 0: none yet */
    uint32_t knob[8];                     /* the values the voice has been given */
    uint32_t type;                        /* TYPE as last read */
    uint32_t phase;                       /* 0..159, in 1/160 of a voice sample */
    short near[4];                        /* the last four words read, rounded to 16 bits */
    int32_t block[32];                    /* the voice's current block */
    uint32_t at;                          /* next sample of block; 32: render one */
    uint32_t pitch;                       /* the pitch these were made from (native/md_note.h) */
    uint32_t ratio;
    int32_t octaves;
    uint32_t tuned;                       /* the ratio the voice's pitch words have */
    union md_voice_state state __attribute__((aligned(4)));
};
static struct md_track md_tracks[MD_TRACKS];

/* 4-point, third-order Hermite weights for each of the 160 phases, Q14:
 * w[p] = {w(-1), w(0), w(1), w(2)} at f = p / 160 (tools/md_port.py). */
#include "md-weights.h"

/* The EMAC. The first update tests it against the C forms of the same
 * arithmetic (md-native.h, md-acc.h) on fixed and random words; if any differs,
 * the machine stays silent (a unit whose EMAC is not what analog-emu models
 * would play wrong words). md_emac_status: 0 not tested, 1 used, 2 failed. */
unsigned md_emac_status;
#ifdef MD_EMAC
#include "voices/md-acc.h"
#define MD_VOICE(i) (md_voice[i])
#define MD_WORDS(i) (md_voice_words[i])
static uint32_t md_test_seed = 0x2545f491u;
static int32_t md_test_word(void)
{
    md_test_seed = md_test_seed * 1664525u + 1013904223u;
    return md_s(md_test_seed >> 8);
}
static __attribute__((noinline)) int md_emac_selftest(void)
{
    static const int32_t edge[10] = {0, 1, -1, 0x7fffff, -0x800000, 0x400000, -0x400000, 0x1ff, -0x200, 0x123456};
    struct md_emac_saved e;
    unsigned i;
    int ok = 1;
    md_emac_begin(&e);
    for (i = 0; i < 400 && ok; ++i) {
        int32_t x = i < 100 ? edge[i % 10] : md_test_word(), y = i < 100 ? edge[i / 10] : md_test_word();
        int32_t u = md_test_word(), v = i < 100 ? edge[i % 10] : md_test_word(), f, h1, h2;
        ok &= md_mul_shift_exact(x, y, 23) == md_mul_shift_c(x, y, 23);
        ok &= md_mul_shift_exact(x, y, 27) == md_mul_shift_c(x, y, 27);
        ok &= md_mid_mpy_sum(x, y, u) == md_mid_mpy2_c(x, y, u, x);
        ok &= md_mul_floor48(x, y, 7, &h1) == md_mul_floor48_c(x, y, 7, &h2) && h1 == h2;
        ok &= md_mul_floor48(x, y, 4, &h1) == md_mul_floor48_c(x, y, 4, &h2) && h1 == h2;
        /* the reads the approximate forms are made of (MD_ST_APPROX), against their C forms */
        ok &= md_mpyr_approx(x, y) == md_mpyr_c_approx(x, y);
        ok &= md_ar2_first(x, y, u, v, &f) == md_ar2_c(x, y, u, v) && f == md_ar1_c(x, y);
        ok &= md_ar3(x, y, u, v, v, x) == md_ar3_c(x, y, u, v, v, x);
        ok &= md_ar3s(MD_EX(x), MD_EY(y), MD_EX(u), MD_EY(v), MD_EX(v), MD_EY(x)) == md_ar3_c(x, y, u, v, v, x);
        ok &= md_ar1(x, u + v) == md_ar1_c(x, u + v);     /* MD_AP_ACC's products (md_acc_from_read) */
        /* the exact ones (md.c sets no MD_AP_*) */
        ok &= md_mpyr(x, y) == md_mpyr_c(x, y);
        ok &= md_mid_mpy2_first(x, y, u, v, &f) == md_mid_mpy2_c(x, y, u, v) && f == md_mul_shift_c(x, y, 23);
        ok &= md_acc_product(x, y, 1) == md_acc_product_c(x, y, 1) && md_acc_product(x, y, 0) == md_acc_product_c(x, y, 0);
    }
    md_emac_end(&e);
    return ok;
}
static void md_pick_voices(void)
{
    if (md_emac_status) return;
    if (md_emac_selftest()) md_emac_status = 1;
    else md_emac_status = 2;
}
#else
#define MD_VOICE(i) (md_voice[i])
#define MD_WORDS(i) (md_voice_words[i])
static void md_pick_voices(void) {}
#endif

static int md_track_of(const void *voice)
{
    const uint32_t at = (uint32_t)(uintptr_t)voice - MD_TRACK_BASE;
    if (at > (MD_TRACKS - 1u) * 0x708u) return -1;
    /* For the eight valid starts, (37 * 0x708 * t) >> 16 is exactly t. */
    const uint32_t t = (at * 37u) >> 16;
    return at == t * 0x708u ? (int)t : -1;
}

static void md_load(struct md_track *s, uint32_t type)
{
    const mdkit_voice *v = MD_VOICE(type);
    uint32_t i;
    v->init(&s->state);
    s->loaded = type + 1u;
    for (i = 0; i < 8; ++i) s->knob[i] = 0xffffffffu;   /* every knob is sent again */
    for (i = 0; i < 4; ++i) s->near[i] = 0;
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
    s->phase = (MD_RATE_QUARTER & (1u << s->loaded)) ? 320u : 0u;
#else
    s->phase = 0;
#endif
    s->at = 32u;
}

/* A note plays its knobs as they are: a p-lock, or a Sound that a note brings, is
 * the voice's from that note's first block, as the Machinedrum's sequencer gives
 * them. mdkit's control clock moves its values a quarter of the way to the knobs
 * every 12 blocks, the way a turned knob glides; at a note that would be a slide
 * from the last note's values, or from a voice's defaults just after it is
 * loaded. So the note sets the knobs in the clock itself: target the knob, raw,
 * pending and current the same, and pending published at the voice's next block,
 * so the voice works its coefficients out again from them. Every voice's state
 * begins with the clock; it keeps floats or integers (MD_FLOAT_CLOCKS, md-voices.h:
 * the integers are the knob, and 128 times it for raw, pending and current). */
typedef uint32_t __attribute__((may_alias)) md_clock_word;
static uint32_t md_float_bits(uint32_t k)
{
    static const uint32_t values[128] = {
        0x00000000u, 0x3f800000u, 0x40000000u, 0x40400000u, 0x40800000u, 0x40a00000u, 0x40c00000u, 0x40e00000u,
        0x41000000u, 0x41100000u, 0x41200000u, 0x41300000u, 0x41400000u, 0x41500000u, 0x41600000u, 0x41700000u,
        0x41800000u, 0x41880000u, 0x41900000u, 0x41980000u, 0x41a00000u, 0x41a80000u, 0x41b00000u, 0x41b80000u,
        0x41c00000u, 0x41c80000u, 0x41d00000u, 0x41d80000u, 0x41e00000u, 0x41e80000u, 0x41f00000u, 0x41f80000u,
        0x42000000u, 0x42040000u, 0x42080000u, 0x420c0000u, 0x42100000u, 0x42140000u, 0x42180000u, 0x421c0000u,
        0x42200000u, 0x42240000u, 0x42280000u, 0x422c0000u, 0x42300000u, 0x42340000u, 0x42380000u, 0x423c0000u,
        0x42400000u, 0x42440000u, 0x42480000u, 0x424c0000u, 0x42500000u, 0x42540000u, 0x42580000u, 0x425c0000u,
        0x42600000u, 0x42640000u, 0x42680000u, 0x426c0000u, 0x42700000u, 0x42740000u, 0x42780000u, 0x427c0000u,
        0x42800000u, 0x42820000u, 0x42840000u, 0x42860000u, 0x42880000u, 0x428a0000u, 0x428c0000u, 0x428e0000u,
        0x42900000u, 0x42920000u, 0x42940000u, 0x42960000u, 0x42980000u, 0x429a0000u, 0x429c0000u, 0x429e0000u,
        0x42a00000u, 0x42a20000u, 0x42a40000u, 0x42a60000u, 0x42a80000u, 0x42aa0000u, 0x42ac0000u, 0x42ae0000u,
        0x42b00000u, 0x42b20000u, 0x42b40000u, 0x42b60000u, 0x42b80000u, 0x42ba0000u, 0x42bc0000u, 0x42be0000u,
        0x42c00000u, 0x42c20000u, 0x42c40000u, 0x42c60000u, 0x42c80000u, 0x42ca0000u, 0x42cc0000u, 0x42ce0000u,
        0x42d00000u, 0x42d20000u, 0x42d40000u, 0x42d60000u, 0x42d80000u, 0x42da0000u, 0x42dc0000u, 0x42de0000u,
        0x42e00000u, 0x42e20000u, 0x42e40000u, 0x42e60000u, 0x42e80000u, 0x42ea0000u, 0x42ec0000u, 0x42ee0000u,
        0x42f00000u, 0x42f20000u, 0x42f40000u, 0x42f60000u, 0x42f80000u, 0x42fa0000u, 0x42fc0000u, 0x42fe0000u,
    };
    return values[k];
}
static void md_snap(struct md_track *s, uint32_t controls)
{
    mdkit_control_clock *c = (mdkit_control_clock *)(void *)&s->state;
    md_clock_word *target = (md_clock_word *)(void *)c->target, *raw = (md_clock_word *)(void *)c->raw,
                  *pending = (md_clock_word *)(void *)c->pending, *current = (md_clock_word *)(void *)c->current;
    const uint32_t floats = (MD_FLOAT_CLOCKS >> (s->loaded - 1u)) & 1u;
    uint32_t i;
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
    if (s->loaded > 21u) {
        /* The PI boundary compares against current to see if the note's
         * controls have changed. Leave it intact until that boundary. */
        for (i = 0; i < controls; ++i) {
            target[i] = s->knob[i];
            raw[i] = pending[i] = s->knob[i] * 128u;
        }
        c->pending_valid = 1;
        c->publish_block = c->block;
        return;
    }
#endif
    if (s->loaded >= 14u && s->loaded <= 21u) {
        /* A note can arrive before the preceding snap reaches the renderer. */
        uint32_t rebuild = c->pending_valid == 2;
        for (i = 0; i < controls; ++i) {
            const uint32_t word = md_float_bits(s->knob[i]);
            rebuild |= current[i] ^ word;
            target[i] = raw[i] = pending[i] = current[i] = word;
        }
        c->pending_valid = rebuild ? 2 : 1;
    } else {
        for (i = 0; i < controls && i < MDKIT_MAX_CONTROLS; ++i) {
            const uint32_t k = s->knob[i], t = floats ? md_float_bits(k) : k, r = floats ? t : k * 128u;
            target[i] = t; raw[i] = pending[i] = current[i] = r;
        }
        c->pending_valid = 1;
    }
    c->publish_block = c->block;
}

#if defined(__mcoldfire__) && !defined(MD_STOCK)
/* The synthesizers return signed 24-bit words. Its top endpoint is the only
 * possible overflow when adding half a 16-bit step. SATS takes care of it. */
static void md_round_pcm(short *out, const int32_t *source, unsigned count)
{
    const short *end = out + count;
    int32_t word;
    const int32_t half = 0x8000;
    __asm__ volatile (
        "1: move.l (%[source])+,%[word]\n\tlsl.l #8,%[word]\n\t"
        "add.l %[half],%[word]\n\tsats.l %[word]\n\tswap %[word]\n\t"
        "move.w %[word],(%[out])+\n\tcmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [source] "+&a" (source), [word] "=&d" (word)
        : [end] "a" (end), [half] "d" (half)
        : "cc", "memory");
}

#ifdef MD_EMAC
/* The fractional word MAC reads twice the sum of signed 16-bit products. */
static __attribute__((noinline)) void md_resample_linear(int32_t *out, const short *input,
                                                        const uint32_t *weights, uint32_t advance)
{
    const int32_t *end = out + 32;
    int32_t word, weight;
    __asm__ volatile (
        "movclr.l %%acc0,%[word]\n\t"
        "1: move.l (%[weights])+,%[weight]\n\tmove.w (%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]u,%%acc0\n\tmove.w 2(%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]l,%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
        "add.l %[word],%[word]\n\tmove.l %[word],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2: cmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [word] "=&d" (word), [weight] "=&d" (weight)
        : [end] "a" (end)
        : "cc", "memory");
}

/* TRX's fixed unity and half-scale gains can be applied while writing
 * the resampled PCM, with the native DC blocker: the stock filter's
 * second one-pole (coefficient 0x000ab845 a half sample, so twice that a
 * sample) follows the PCM at every sample. MD 0.4 moved it once a block:
 * a 1.5 kHz staircase that modulated the voice ~44 dB under its level,
 * heard as high artifacts on BD, SD, XT, XC and B2 (MD 0.4.2). The
 * standard two-ramp chain stays in use while a gain changes. */
ST_AUDIO_HOT(50,md_trx_linear_out)
static __attribute__((noinline)) void md_trx_linear_out(int32_t *out, const short *input,
                                                        const uint32_t *weights, uint32_t advance,
                                                        uint32_t *filter)
{
    const int32_t *end = out + 32;
    const int32_t coefficient = MD_TRX_DC_COEFFICIENT;
    int32_t history = (int32_t)filter[3];
    int32_t word, weight, raw, delta;
    /* ACC0 is clear between samples: the DC product is read back before
     * the next sample's interpolation. */
    __asm__ volatile (
        "1: move.l (%[weights])+,%[weight]\n\tmove.w (%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]u,%%acc0\n\tmove.w 2(%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]l,%%acc0\n\tmovclr.l %%acc0,%[raw]\n\t"
        "add.l %[raw],%[raw]\n\tmove.l %[raw],%[word]\n\t"
        "sub.l %[history],%[word]\n\tsats.l %[word]\n\t"
        "mac.l %[coefficient],%[word],%%acc0\n\t"
        "asr.l #1,%[word]\n\tmove.l %[word],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2: movclr.l %%acc0,%[delta]\n\tadd.l %[delta],%[history]\n\t"
        "cmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [word] "=&d" (word), [weight] "=&d" (weight), [raw] "=&d" (raw),
          [delta] "=&d" (delta), [history] "+&d" (history)
        : [end] "a" (end), [coefficient] "a" (coefficient) : "cc", "memory");
    filter[2] = (uint32_t)raw; filter[3] = (uint32_t)history;
}

static __attribute__((noinline)) void md_resample_hermite(int32_t *out, const short *input,
                                                         const short *weights, uint32_t advance)
{
    const int32_t *end = out + 32;
    int32_t word, weight;
    const uint32_t mask = 0xffffff00u;
    __asm__ volatile (
        "movclr.l %%acc0,%[word]\n\t"
        "1: move.l (%[weights])+,%[weight]\n\tmove.w (%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]u,%%acc0\n\tmove.w 2(%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]l,%%acc0\n\t"
        "move.l (%[weights])+,%[weight]\n\tmove.w 4(%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]u,%%acc0\n\tmove.w 6(%[input]),%[word]\n\t"
        "mac.w %[word]l,%[weight]l,%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
        "add.l %[word],%[word]\n\tsats.l %[word]\n\tand.l %[mask],%[word]\n\t"
        "move.l %[word],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2: cmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [word] "=&d" (word), [weight] "=&d" (weight)
        : [end] "a" (end), [mask] "d" (mask)
        : "cc", "memory");
}

/* The four input words form two big-endian pairs. The ColdFire accepts
 * word-aligned longword reads, so either input parity uses the same taps. */
ST_AUDIO_HOT(30,md_efm_resample_hermite)
static __attribute__((noinline)) void md_efm_resample_hermite(int32_t *out, const short *input,
                                                            const short *weights, uint32_t advance)
{
    const int32_t *end = out + 32;
    const uint32_t mask = 0xffffff00u;
    int32_t sample, weight;
    __asm__ volatile (
        "movclr.l %%acc0,%[sample]\n\t"
        "1: .rept 4\n\t"
        "move.l (%[input]),%[sample]\n\tmove.l (%[weights])+,%[weight]\n\t"
        "mac.w %[sample]u,%[weight]u,%%acc0\n\tmac.w %[sample]l,%[weight]l,%%acc0\n\t"
        "move.l 4(%[input]),%[sample]\n\tmove.l (%[weights])+,%[weight]\n\t"
        "mac.w %[sample]u,%[weight]u,%%acc0\n\tmac.w %[sample]l,%[weight]l,%%acc0\n\t"
        "movclr.l %%acc0,%[sample]\n\t"
        "add.l %[sample],%[sample]\n\tsats.l %[sample]\n\tand.l %[mask],%[sample]\n\t"
        "move.l %[sample],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2:\n\t.endr\n\tcmpa.l %[end],%[out]\n\tbne.w 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [sample] "=&d" (sample), [weight] "=&d" (weight)
        : [end] "a" (end), [mask] "d" (mask)
        : "cc", "memory");
}

#else
static __attribute__((noinline)) void md_resample_linear(int32_t *out, const short *input,
                                                        const uint8_t *weights, uint32_t advance)
{
    const int32_t *end = out + 32;
    int32_t left, right, weight;
    __asm__ volatile (
        "1: mvs.w (%[input]),%[left]\n\tmvs.w 2(%[input]),%[right]\n\t"
        "mvz.b (%[weights])+,%[weight]\n\tsub.l %[left],%[right]\n\t"
        "lsl.l #8,%[left]\n\tmuls.l %[weight],%[right]\n\t"
        "add.l %[left],%[right]\n\tlsl.l #8,%[right]\n\t"
        "move.l %[right],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2: cmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [left] "=&d" (left), [right] "=&d" (right),
          [weight] "=&d" (weight)
        : [end] "a" (end)
        : "cc", "memory");
}

static __attribute__((noinline)) void md_resample_hermite(int32_t *out, const short *input,
                                                         const short *weights, uint32_t advance)
{
    const int32_t *end = out + 32;
    int32_t sum, term;
    const uint32_t mask = 0xffffff00u;
    __asm__ volatile (
        "1: move.w (%[input]),%[sum]\n\tmuls.w (%[weights])+,%[sum]\n\t"
        "move.w 2(%[input]),%[term]\n\tmuls.w (%[weights])+,%[term]\n\tadd.l %[term],%[sum]\n\t"
        "move.w 4(%[input]),%[term]\n\tmuls.w (%[weights])+,%[term]\n\tadd.l %[term],%[sum]\n\t"
        "move.w 6(%[input]),%[term]\n\tmuls.w (%[weights])+,%[term]\n\tadd.l %[term],%[sum]\n\t"
        "add.l %[sum],%[sum]\n\tsats.l %[sum]\n\t"
        "add.l %[sum],%[sum]\n\tsats.l %[sum]\n\tand.l %[mask],%[sum]\n\t"
        "move.l %[sum],(%[out])+\n\t"
        "add.l %[advance],%[advance]\n\tbcc.s 2f\n\taddq.l #2,%[input]\n\t"
        "2: cmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [input] "+&a" (input), [weights] "+&a" (weights),
          [advance] "+&d" (advance), [sum] "=&d" (sum), [term] "=&d" (term)
        : [end] "a" (end), [mask] "d" (mask)
        : "cc", "memory");
}
#endif
#endif

#if defined(__mcoldfire__) && defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
static inline void md_round_endpoints(short *out, const int32_t *source,
                                      unsigned count, unsigned stride)
{
    const short *end = out + count;
    int32_t word;
    const int32_t half = 128;
    __asm__ volatile (
        "1: move.l (%[source]),%[word]\n\tadd.l %[stride],%[source]\n\t"
        "add.l %[half],%[word]\n\tasr.l #8,%[word]\n\t"
        "cmp.l %[clip],%[word]\n\tble.s 2f\n\tmove.l %[clip],%[word]\n\t"
        "2: move.w %[word],(%[out])+\n\tcmpa.l %[end],%[out]\n\tbne.s 1b"
        : [out] "+&a" (out), [source] "+&a" (source), [word] "=&d" (word)
        : [end] "a" (end), [stride] "d" (stride * sizeof *source), [half] "d" (half), [clip] "d" (32767)
        : "cc", "memory");
}
#endif

/* the voice's next n words at 44.1 kHz, rounded to 16 bits (|error| <= 1/2;
 * 0x7fff80 and up kept at 32767), into x */
static void md_pull(struct md_track *s, short *x, uint32_t n, unsigned stride)
{
#if !defined(MD_ST_NO_NATIVE)
    static const uint16_t offsets[MD_VOICES + 1u] = {
#if defined(MD_ST_TARGET)
        [1u] = __builtin_offsetof(mdkit_trx_bd, block),
        [2u] = __builtin_offsetof(mdkit_trx_sd, block),
        [3u] = __builtin_offsetof(mdkit_trx_xt, block),
        [4u] = __builtin_offsetof(mdkit_trx_cp, block),
        [5u] = __builtin_offsetof(mdkit_trx_rs, block),
        [6u] = __builtin_offsetof(mdkit_trx_cb, block),
        [7u] = __builtin_offsetof(mdkit_trx_ch, block),
        [8u] = __builtin_offsetof(mdkit_trx_oh, block),
        [9u] = __builtin_offsetof(mdkit_trx_cy, block),
        [10u] = __builtin_offsetof(mdkit_trx_ma, block),
        [11u] = __builtin_offsetof(mdkit_trx_cl, block),
        [12u] = __builtin_offsetof(mdkit_trx_xc, block),
        [13u] = __builtin_offsetof(mdkit_trx_b2, block),
#ifndef MD_STOCK
        /* The native PCM packer reads the signed low 24 bits directly. */
        [15u] = __builtin_offsetof(mdkit_efm_sd, block),
        [16u] = __builtin_offsetof(mdkit_efm_xt, block),
        [17u] = __builtin_offsetof(mdkit_efm_cp, block),
        [18u] = __builtin_offsetof(mdkit_efm_rs, block),
        [19u] = __builtin_offsetof(mdkit_efm_cb, block),
        [20u] = __builtin_offsetof(mdkit_efm_hh, block),
        [21u] = __builtin_offsetof(mdkit_efm_cy, block),
#endif
#endif
#if defined(MD_ST_TARGET) && defined(MD_PI_AIR)
        [22u] = __builtin_offsetof(mdkit_pi_bd, block),
#endif
        [23u] = __builtin_offsetof(mdkit_pi_sd, block),
        [24u] = __builtin_offsetof(mdkit_pi_mt, block),
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        [25u] = __builtin_offsetof(mdkit_pi_ml, block),
#endif
#ifdef MD_EMAC
        [26u] = __builtin_offsetof(mdkit_pi_ma, block),
#endif
        [27u] = __builtin_offsetof(mdkit_pi_rs, block),
        [28u] = __builtin_offsetof(mdkit_pi_rc, block),
        [29u] = __builtin_offsetof(mdkit_pi_cc, block),
        [30u] = __builtin_offsetof(mdkit_pi_hh, block),
    };
    const uint16_t offset = offsets[s->loaded];
    int32_t *const block = offset ? (int32_t *)(void *)((unsigned char *)&s->state + offset)
                                  : s->block;
#else
    int32_t *const block = s->block;
#endif
    uint32_t i, k;
    while (n) {
        if (s->at >= 32u) {
            md_note_ratio = s->ratio; md_note_octaves = s->octaves;
            if (s->ratio != s->tuned) {
                void (*const retune)(void *) = md_voice_retune[s->loaded - 1u];
                if (retune) retune(&s->state);
                s->tuned = s->ratio;
            }
            if (md_emac_status == 2) {
                for (i = 0; i < 32; ++i) block[i] = 0;
            } else {
                MD_WORDS(s->loaded - 1u)(&s->state, block, 32);
            }
            s->at = 0;
        }
        k = 32u - s->at;
        if (stride != 1u) k >>= stride == 2u ? 1u : 2u;
        if (k > n) k = n;
#if defined(__mcoldfire__) && !defined(MD_STOCK)
        if (stride == 1u) {
            if (k) md_round_pcm(x, block + s->at, k);
        } else
#endif
        {
            const int32_t *read = block + s->at + stride - 1u;
#if defined(__mcoldfire__) && defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
            if (k) md_round_endpoints(x, read, k, stride);
#else
            for (i = 0; i < k; ++i, read += stride) {
                int32_t word = *read;
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
                if (s->loaded <= 21u) word = md_s((uint32_t)word);
#endif
                int32_t v = (word + 128) >> 8;
                x[i] = (short)(v > 32767 ? 32767 : v);
            }
#endif
        }
        s->at += k * stride; x += k; n -= k;
    }
}

void md_update(uint32_t pitch, void *voice, const unsigned short *params)
{
    static const unsigned char slots[8] = {0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19};
    /* OS 1.42's TwinShot source update reads only slots 0x12..0x19.
     * MD supplies its own PCM and has always given those slots these values. */
    static const unsigned short native[71] = {
        [0x12] = 0x4000, [0x13] = 0x4000, [0x14] = 0x4000,
        [0x16] = 0x4000, [0x17] = 0x4000, [0x19] = 0x7f00,
    };
    uint32_t *v = voice, i, trigger, type;
    const unsigned short *ext;
    struct md_track *s;
    int t = md_track_of(voice);
    if (t < 0) return;
    md_pick_voices();
    s = md_tracks + t;
    /* C4 is the voice's own PTCH; another pitch moves it (native/md_note.h) */
    if (pitch != s->pitch || !s->ratio) { s->pitch = pitch; md_note_make(pitch, &s->ratio, &s->octaves); }
    trigger = v[0x38 / 4] != 0;
    ext = MD_EXTENDED(params);
    /* TYPE is a configuration control (main.c); past the last voice (an older Sound's "none
     * chosen yet") it is the first voice, as the page shows it */
    if (ext) { type = ext[0] >> 8; s->type = type < MD_VOICES ? type : 0; }
    else if (!s->loaded) s->type = 0;       /* not arrived yet */
    uint32_t changed = !s->loaded || trigger;
    /* The picker sends the next voice's defaults with TYPE. Keep the
     * current voice on its own controls until the note that latches TYPE. */
    if (!changed && s->loaded == s->type + 1u) {
        const mdkit_voice *d = MD_VOICE(s->loaded - 1u);
        for (i = 0; i < d->control_count; ++i) {
            uint32_t k = params[slots[i]] >> 8;
            if (k > 127u) k = 127u;
            if (k != s->knob[i]) { changed = 1; break; }
        }
    }
    if (changed) {
#ifdef MD_EMAC
        struct md_emac_saved emac;
        /* Loaded PI voices only queue integer knobs and the trigger.
         * Initialization and other voice families can use the EMAC. */
        const unsigned save_emac = (s->loaded > 13u && s->loaded <= 21u) ||
                                   s->loaded != s->type + 1u;
        if (save_emac) md_emac_begin(&emac);
#endif
        const mdkit_voice *d;
        md_note_ratio = s->ratio; md_note_octaves = s->octaves;     /* an init or a trigger can make controls */
        if (!s->loaded || (trigger && s->loaded != s->type + 1u)) md_load(s, s->type);
        d = MD_VOICE(s->loaded - 1u);
        const uint32_t snap_efm = trigger && s->loaded >= 14u && s->loaded <= 21u;
        for (i = 0; i < d->control_count; ++i) {
            uint32_t k = params[slots[i]] >> 8;
            if (k > 127u) k = 127u;
            if (k != s->knob[i]) {
                if (!snap_efm) d->set_control(&s->state, i, k);
                s->knob[i] = k;
            }
        }
        if (trigger) { md_snap(s, d->control_count); d->trigger(&s->state); }
#ifdef MD_EMAC
        if (save_emac) md_emac_end(&emac);
#endif
    }
    /* The stock TwinShot update sets up the track's gain and AMP as for a
     * sample; its reader stays off (md_render writes the PCM). As the sample
     * machines do (mods/samplers-st/audio/sampler.c). */
    MD_TWINSHOT_UPDATE(60u << 16, voice, native);
    /* params is the track's native parameter row (+1Ch); its word 1a, where
     * control 6 is stored, is row word 28: the native drive's dry/wet mix,
     * which the track's chain reads after the render. Control 6 is read
     * above; the row word is kept at 0 (dry) every block, as SP GRAIN and the
     * SP samplers do, so that the voice never goes through the native
     * clipper (docs/MACHINE-REFERENCE.md, control 6). The stock IRQ copies
     * it from MAIN's frame again at the next block's start. */
    ((unsigned short *)params)[0x1a] = 0;
    v[2] = 0x3fffffffu; v[3] = 0; v[0x6e8 / 4] = 0;
    if (trigger) { v[6] = 0x3fffffffu; v[7] = 0; }
    v[0x6d4 / 4] = 0; v[0x6d8 / 4] = 0;
    v[0x6c4 / 4] = 1u;
}

#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
#include "md-direct-rate.h"
ST_AUDIO_HOT(40,md_render_endpoints)
static __attribute__((noinline)) void md_render_endpoints(struct md_track *s, int32_t *out, unsigned stride)
{
    const struct md_rate_step *row = (stride == 2u ? md_rate_2 : md_rate_4) + (s->phase >> 5);
    const unsigned n = row->count;
    short x[17];
    x[0] = s->near[0]; x[1] = s->near[1];
#ifdef MD_EMAC
    struct md_emac_saved emac;
    md_emac_begin(&emac);
#endif
    md_pull(s, x + 2, n, stride);
#ifdef MD_EMAC
    md_emac_end(&emac);
#endif
    const int32_t pitch = stride == 2u ? 30104 : 15052;
    const struct md_rate_span *span = row->spans;
    const int32_t *end = out + 32;
    const short *input = x;
    do {
        const int32_t initial = *input++;
        const int32_t difference = *input - initial;
        const int32_t slope = difference * pitch;
        uint32_t value = ((uint32_t)initial << 16) + (uint32_t)difference * (span->weight * 4u);
        unsigned frames = span->frames;
        const int32_t *stop = out + frames;
        do {
            *out++ = (int32_t)value;
            value += (uint32_t)slope;
        } while (out != stop);
        ++span;
    } while (out != end);
    s->phase = row->next;
    s->near[0] = x[n]; s->near[1] = x[n+1];
}
#endif

ST_AUDIO_HOT(42,md_render)
void md_render(void *out, void *voice)
{
    /* Each 32-frame callback adds 64/160 to the fractional phase.
     * Reset starts at zero, so only these five phase schedules can occur. */
    static const struct {
        uint32_t advance;
        uint16_t next;
        uint16_t count;
    } schedules[5] = {
        {0x7ff7ff7fu, 64, 29},
        {0xdffdffefu, 96, 29},
        {0xf7ffbffbu, 128, 29},
        {0xfeffefffu, 0, 30},
        {0xffbffdffu, 32, 30},
    };
    static const uint8_t linear_start[5] = {0, 96, 32, 128, 64};
#if defined(MD_EMAC) && !defined(MD_STOCK)
    /* Two signed Q14 coefficients with a sum of 16384. */
#define MD_LIN(w) (((256u - (w)) << 22) | ((w) << 6))
    static const uint32_t linear[192] = {
        MD_LIN(0), MD_LIN(235), MD_LIN(214), MD_LIN(194), MD_LIN(173), MD_LIN(152), MD_LIN(131), MD_LIN(110), MD_LIN(90), MD_LIN(69), MD_LIN(48), MD_LIN(27),
        MD_LIN(6), MD_LIN(242), MD_LIN(221), MD_LIN(200), MD_LIN(179), MD_LIN(158), MD_LIN(138), MD_LIN(117), MD_LIN(96), MD_LIN(75), MD_LIN(54), MD_LIN(34),
        MD_LIN(13), MD_LIN(248), MD_LIN(227), MD_LIN(206), MD_LIN(186), MD_LIN(165), MD_LIN(144), MD_LIN(123), MD_LIN(102), MD_LIN(82), MD_LIN(61), MD_LIN(40),
        MD_LIN(19), MD_LIN(254), MD_LIN(234), MD_LIN(213), MD_LIN(192), MD_LIN(171), MD_LIN(150), MD_LIN(130), MD_LIN(109), MD_LIN(88), MD_LIN(67), MD_LIN(46),
        MD_LIN(26), MD_LIN(5), MD_LIN(240), MD_LIN(219), MD_LIN(198), MD_LIN(178), MD_LIN(157), MD_LIN(136), MD_LIN(115), MD_LIN(94), MD_LIN(74), MD_LIN(53),
        MD_LIN(32), MD_LIN(11), MD_LIN(246), MD_LIN(226), MD_LIN(205), MD_LIN(184), MD_LIN(163), MD_LIN(142), MD_LIN(122), MD_LIN(101), MD_LIN(80), MD_LIN(59),
        MD_LIN(38), MD_LIN(18), MD_LIN(253), MD_LIN(232), MD_LIN(211), MD_LIN(190), MD_LIN(170), MD_LIN(149), MD_LIN(128), MD_LIN(107), MD_LIN(86), MD_LIN(66),
        MD_LIN(45), MD_LIN(24), MD_LIN(3), MD_LIN(238), MD_LIN(218), MD_LIN(197), MD_LIN(176), MD_LIN(155), MD_LIN(134), MD_LIN(114), MD_LIN(93), MD_LIN(72),
        MD_LIN(51), MD_LIN(30), MD_LIN(10), MD_LIN(245), MD_LIN(224), MD_LIN(203), MD_LIN(182), MD_LIN(162), MD_LIN(141), MD_LIN(120), MD_LIN(99), MD_LIN(78),
        MD_LIN(58), MD_LIN(37), MD_LIN(16), MD_LIN(251), MD_LIN(230), MD_LIN(210), MD_LIN(189), MD_LIN(168), MD_LIN(147), MD_LIN(126), MD_LIN(106), MD_LIN(85),
        MD_LIN(64), MD_LIN(43), MD_LIN(22), MD_LIN(2), MD_LIN(237), MD_LIN(216), MD_LIN(195), MD_LIN(174), MD_LIN(154), MD_LIN(133), MD_LIN(112), MD_LIN(91),
        MD_LIN(70), MD_LIN(50), MD_LIN(29), MD_LIN(8), MD_LIN(243), MD_LIN(222), MD_LIN(202), MD_LIN(181), MD_LIN(160), MD_LIN(139), MD_LIN(118), MD_LIN(98),
        MD_LIN(77), MD_LIN(56), MD_LIN(35), MD_LIN(14), MD_LIN(250), MD_LIN(229), MD_LIN(208), MD_LIN(187), MD_LIN(166), MD_LIN(146), MD_LIN(125), MD_LIN(104),
        MD_LIN(83), MD_LIN(62), MD_LIN(42), MD_LIN(21), MD_LIN(0), MD_LIN(235), MD_LIN(214), MD_LIN(194), MD_LIN(173), MD_LIN(152), MD_LIN(131), MD_LIN(110),
        MD_LIN(90), MD_LIN(69), MD_LIN(48), MD_LIN(27), MD_LIN(6), MD_LIN(242), MD_LIN(221), MD_LIN(200), MD_LIN(179), MD_LIN(158), MD_LIN(138), MD_LIN(117),
        MD_LIN(96), MD_LIN(75), MD_LIN(54), MD_LIN(34), MD_LIN(13), MD_LIN(248), MD_LIN(227), MD_LIN(206), MD_LIN(186), MD_LIN(165), MD_LIN(144), MD_LIN(123)
    };
#undef MD_LIN
#else
    static const uint8_t linear[192] = {
        0, 235, 214, 194, 173, 152, 131, 110, 90, 69, 48, 27, 6, 242, 221, 200,
        179, 158, 138, 117, 96, 75, 54, 34, 13, 248, 227, 206, 186, 165, 144, 123,
        102, 82, 61, 40, 19, 254, 234, 213, 192, 171, 150, 130, 109, 88, 67, 46,
        26, 5, 240, 219, 198, 178, 157, 136, 115, 94, 74, 53, 32, 11, 246, 226,
        205, 184, 163, 142, 122, 101, 80, 59, 38, 18, 253, 232, 211, 190, 170, 149,
        128, 107, 86, 66, 45, 24, 3, 238, 218, 197, 176, 155, 134, 114, 93, 72,
        51, 30, 10, 245, 224, 203, 182, 162, 141, 120, 99, 78, 58, 37, 16, 251,
        230, 210, 189, 168, 147, 126, 106, 85, 64, 43, 22, 2, 237, 216, 195, 174,
        154, 133, 112, 91, 70, 50, 29, 8, 243, 222, 202, 181, 160, 139, 118, 98,
        77, 56, 35, 14, 250, 229, 208, 187, 166, 146, 125, 104, 83, 62, 42, 21,
        0, 235, 214, 194, 173, 152, 131, 110, 90, 69, 48, 27, 6, 242, 221, 200,
        179, 158, 138, 117, 96, 75, 54, 34, 13, 248, 227, 206, 186, 165, 144, 123,
    };
#endif
#if defined(__mcoldfire__) && !defined(MD_STOCK) && defined(MD_EMAC)
    uint32_t *const v = voice;
    uint32_t *const f = v + 0x6f8/4;
    unsigned trx_prepared = 0, trx_rendered = 0;
#endif
    int32_t *a = MD_SCRATCH_A;
#ifdef MD_STOCK
    int32_t *b = MD_SCRATCH_B;
    int locals[2] = {0, 1};
#endif
    uint32_t i;
    struct md_track *s;
    int t = md_track_of(voice);
    if (t < 0 || !md_tracks[t].loaded) return;
    s = md_tracks + t;
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
    if ((MD_RATE_HALF | MD_RATE_QUARTER) & (1u << s->loaded)) {
        md_render_endpoints(s, a, ((1u << s->loaded) & MD_RATE_HALF) ? 2u : 4u);
    } else
#endif
    {
        /* Each output advances 147/160 of a word, so at most one new word, and
         * the block needs (phase + 32 * 147) / 160 of them: 29 or 30. x holds
         * the last four words read and those; output i reads x[j..j+3], j the
         * words read before it. */
        short x[4 + 30];
        const unsigned schedule = s->phase >> 5;
        const unsigned n = schedules[schedule].count;
        uint32_t advance = schedules[schedule].advance;
#ifdef MD_EMAC
        struct md_emac_saved emac;
        md_emac_begin(&emac);           /* the voices' products use the EMAC */
#endif
        x[0] = s->near[0]; x[1] = s->near[1]; x[2] = s->near[2]; x[3] = s->near[3];
        md_pull(s, x + 4, n, 1u);
        /* phase p's row, and x + j: stepped, not recomputed. The rows are stored in the
         * order the outputs read them (md-weights.h), so each output takes the next row */
        if ((1u << s->loaded) & (MD_TRX_TYPES | (1u << 23) | (1u << 24) | (1u << 27) | (1u << 28) | (1u << 29) | (1u << 30))) {
#if defined(__mcoldfire__) && !defined(MD_STOCK)
#if defined(MD_EMAC)
            if ((MD_TRX_TYPES & (1u << s->loaded)) && f[0] == 0x711be2a8u && f[1] == 0x000ab845u) {
                ((void (*)(void *))0x40003d42u)(voice);
                trx_prepared = 1;
                const uint32_t unity = 0x80000000u;
                if (!v[0x34/4] && v[0x3d0/4] == unity &&
                    ((v[0x38/4] && v[0x3e8/4] == unity) || v[0x3d4/4] == unity) &&
                    v[2] == 0x3fffffffu && v[6] == v[2] &&
                    (emac.macsr & 0x70u) == 0x20u && !emac.acc0 && !emac.ext01) {
                    md_trx_linear_out(out, x+1, linear+linear_start[schedule], advance, f);
                    v[0x3d4/4] = unity; v[7] = v[3];
                    trx_rendered = 1;
                }
            }
            if (!trx_rendered)
#endif
                md_resample_linear(a, x + 1, linear + linear_start[schedule], advance);
#else
            const uint8_t *w = linear + linear_start[schedule];
            const short *v = x + 1;
            for (i = 0; i < 32; ++i) {
                const int32_t value = v[0] * 256 + ((int32_t)v[1] - v[0]) * w[i];
                a[i] = (int32_t)((uint32_t)value << 8);
                v += advance >> 31;
                advance <<= 1;
            }
#endif
        } else {
#if defined(__mcoldfire__) && !defined(MD_STOCK)
            /* Start rows for phases 0, 32, 64, 96 and 128 of the 160-step cycle. */
            static const uint8_t phase_row[5] = {0, 96, 32, 128, 64};
#ifdef MD_EMAC
            if (s->loaded >= 14u && s->loaded <= 21u)
                md_efm_resample_hermite(a, x, md_weights[phase_row[schedule]], advance);
            else
#endif
                md_resample_hermite(a, x, md_weights[phase_row[schedule]], advance);
#else
            const short *w = MD_WEIGHT(s->phase), *v = x;
            for (i = 0; i < 32; ++i) {
                /* 16 x 16 products (muls.w); the sum fits: sum |w| <= 1.25 * 2^14.
                 * The words' rounding costs half a 16-bit step each (a whole one at
                 * full scale), the level of the Syntakt's own 16-bit samples
                 * (tests/md_st_glue_check.c). */
                int32_t sum = (int32_t)v[0] * w[0] + (int32_t)v[1] * w[1] +
                              (int32_t)v[2] * w[2] + (int32_t)v[3] * w[3];
                a[i] = md_q6_double_twice(sum) & (int32_t)0xffffff00u;
                w += 4;
                v += advance >> 31;
                advance <<= 1;
            }
#endif
        }
#ifdef MD_EMAC
        md_emac_end(&emac);
#endif
        s->phase = schedules[schedule].next;
        s->near[0] = x[n]; s->near[1] = x[n + 1]; s->near[2] = x[n + 2]; s->near[3] = x[n + 3];
    }
#ifdef MD_STOCK
    md_pi_clear(b, 32u * sizeof *b);
#endif
    /* The native mono chain consumes only the first scratch buffer. */
#if defined(__mcoldfire__) && !defined(MD_STOCK) && defined(MD_EMAC)
    if (trx_prepared) {
        if (!trx_rendered && !md_voice_filter_gain(a,out,f,voice)) {
            md_voice_filter_highpass(a,f);
            md_voice_gain(a,out,voice);
        }
    } else if (s->loaded >= 14u && s->loaded <= 21u) {
        /* Declick touches the voice's gain controls. The filter only
         * reads the resampled PCM and its own four state words. */
        ((void (*)(void *))0x40003d42u)(voice);
        if (!md_efm_filter_gain(a, out, f, voice)) {
            md_voice_filter(a, f);
            md_voice_gain(a, out, voice);
        }
    } else
#endif
    MD_TWINSHOT_CHAIN(a, b, out, locals, voice);
    ((uint32_t *)voice)[0x6c4 / 4] = 1u;
}
