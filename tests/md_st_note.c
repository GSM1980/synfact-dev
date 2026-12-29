/* SPDX-License-Identifier: GPL-2.0-or-later
 * md_st_note.c - the note's pitch on the MD's voices (mods/md-st/audio/native/md_note.h):
 * md.c on the host, the stock TwinShot routines replaced as in md_st_glue_check.c.
 *
 *   1. md_note_make and md_note_scale against pow(): under 0.1 cents, C4 exactly the word,
 *      and the ends kept
 *   2. a voice without PTCH is the same, word for word, at any note; one with it is not
 *   3. TRX, EFM and PI voices with a clear tone: the tone moves by the note's interval,
 *      from the trigger and with the pitch moved while it sounds, as Performance FX does
 *   4. PI-RC, CC and HH at PTCH 64: over an octave up is PTCH 127, one down PTCH 0
 *      (their delay lines: the direction, and the ends; HH's words only, its coupling
 *      has PTCH of its own)
 *   5. a pitch on one track leaves another track's sound alone
 * Built and run by tests/test_md_st.py.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

#define MD_STOCK 1
static uint32_t blocks[8][0x708 / 4];
static int32_t scratch_a[32], scratch_b[32];
static unsigned short ext_words[20];
static const unsigned short *ext_of(const void *p) { (void)p; return ext_words; }
#define MD_EXTENDED ext_of
#define MD_TRACK_BASE ((uint32_t)(uintptr_t)blocks)
#define MD_SCRATCH_A scratch_a
#define MD_SCRATCH_B scratch_b
#define MD_TWINSHOT_UPDATE(pitch, voice, native) ((void)(pitch), (void)(voice), (void)(native))
#define MD_TWINSHOT_CHAIN(a, b, out, locals, voice) do { \
    (void)(b); (void)(locals); (void)(voice); memcpy((out), (a), 128); } while (0)
#include "../mods/md-st/audio/md.c"

#define BLOCKS 556
#define PI 3.14159265358979323846
static const unsigned char slot_of[8] = {0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19};
static int32_t out_a[BLOCKS * 32], out_b[BLOCKS * 32];
static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL " __VA_ARGS__); printf("\n"); bad = 1; } } while (0)

static void one(unsigned type, unsigned t, const unsigned char *knob, uint32_t pitch, int trigger, int32_t *out)
{
    unsigned short params[71];
    memset(params, 0, sizeof params);
    ext_words[0] = (unsigned short)(type << 8);
    for (unsigned i = 0; i < 8; ++i) params[slot_of[i]] = (unsigned short)(knob[i] << 8);
    blocks[t][0x38 / 4] = (unsigned)trigger;
    md_update(pitch, blocks[t], params);
    md_render(out, blocks[t]);
}
/* n blocks from a note at `first`, the pitch moved to `then` at block `at` */
static void play(unsigned type, const unsigned char *knob, uint32_t first, uint32_t then, unsigned at, unsigned n, int32_t *out)
{
    memset(md_tracks, 0, sizeof md_tracks);
    for (unsigned b = 0; b < n; ++b) one(type, 0, knob, b < at ? first : then, b == 0, out + 32 * b);
}
static double level(const int32_t *x, unsigned n, double f)      /* one frequency's power, Hann window */
{
    const double w = 2 * PI * f / 48000, c = 2 * cos(w);
    double a = 0, b = 0;
    for (unsigned i = 0; i < n; ++i) {
        const double s = x[i] / 2147483648.0 * (0.5 - 0.5 * cos(2 * PI * i / n)) + c * a - b;
        b = a; a = s;
    }
    return a * a + b * b - c * a * b;
}
/* the strongest tone between lo and hi, in Hz */
static double tone(const int32_t *x, unsigned n, double lo, double hi)
{
    double step = 12000.0 / n, best = -1, at = lo;
    for (double f = lo; f <= hi; f += step) { const double p = level(x, n, f); if (p > best) { best = p; at = f; } }
    while (step > at * 1e-4) {
        step /= 2;
        const double l = level(x, n, at - step), h = level(x, n, at + step);
        if (l > best) { best = l; at -= step; } else if (h > best) { best = h; at += step; }
    }
    return at;
}
static unsigned named(const char *name)
{
    for (unsigned i = 0; i < MD_VOICES; ++i) if (!strcmp(md_voice[i]->name, name)) return i;
    printf("FAIL no voice %s\n", name); exit(1);
}
#define NOTE(n) ((uint32_t)(n) << 16)

int main(void)
{
    unsigned i, n;
    {
        double worst = 0;
        for (uint32_t p = 0; p <= NOTE(127); p += 4999) {
            int32_t octaves; double want = pow(2, (p / 65536.0 - 60) / 12), got, cents;
            md_note_make(p, &md_note_ratio, &octaves);
            got = md_note_scale(0x10000u, 0x7fffffffu) / 65536.0;
            cents = 1200 * fabs(log2(got / want)) - (want < 1 ? 1200 * log2(1 + 0.5 / 65536 / want) : 0);
            if (cents > worst) worst = cents;
            CHECK(fabs(octaves / 16777216.0 - (p / 65536.0 - 60) / 12) < 2e-5, "octaves at %08x", p);
        }
        CHECK(worst < 0.1, "a ratio %.3f cents off", worst);
        int32_t octaves;
        md_note_make(NOTE(60), &md_note_ratio, &octaves);
        CHECK(md_note_ratio == MD_NOTE_UNITY && !octaves, "C4 is not the word itself");
        CHECK(md_note(0x7654321u, 5) == 0x7654321u && md_note_length(77) == 77, "C4 changes a word");
        md_note_make(NOTE(127), &md_note_ratio, &octaves);
        CHECK(md_note(0x7fffffu, 0x7fffffu) == 0x7fffffu && md_note(9000, 0x7fff) == 0x7fff, "the top is not kept");
        CHECK(md_note_length(0x3fffffu) == 0x20427fu, "a line shorter than PTCH 127's");
        md_note_make(NOTE(0), &md_note_ratio, &octaves);
        CHECK(md_note_length(0x3fffffu) == 0x7fffffu, "a line longer than PTCH 0's");
        CHECK(md_note(0x7fffffu, 0x7fffffu) == 0x40000u, "five octaves down");
    }
    for (i = 0, n = 0; i < MD_VOICES; ++i) {
        unsigned char k[8];
        const int tuned = !strcmp(md_voice[i]->control_names[0], "PTCH");
        for (unsigned j = 0; j < 8; ++j) k[j] = j < md_voice[i]->control_count ? md_voice[i]->control_defaults[j] : 0;
        if (tuned) k[0] = 64;
        play(i, k, NOTE(60), NOTE(60), 0, 200, out_a);
        play(i, k, NOTE(67), NOTE(67), 0, 200, out_b);
        CHECK(!!memcmp(out_a, out_b, 200 * 128) == tuned, "%s: the note %s it", md_voice[i]->name, tuned ? "does not move" : "moves");
        n += (unsigned)tuned;
    }
    CHECK(n == 24, "%u voices with PTCH, not 24", n);
    {
        /* quiet sweeps and modulation, long decays; from: the first block heard; hz: C4's tone, to one place */
        static const struct { const char *name; unsigned char knob[8]; unsigned short from; float lo, hi; } tones[] = {
            {"TRX-BD", {40, 120, 0, 64, 0, 0, 0, 0}, 300, 30, 70},
            {"TRX-SD", {40, 120, 0, 0, 0, 0, 64, 0}, 12, 150, 300},
            {"TRX-XT", {40, 127, 0, 0, 0, 0, 0, 0}, 300, 80, 150},
            {"TRX-RS", {40, 127, 0, 0, 0, 0, 0, 0}, 12, 150, 300},
            {"TRX-CL", {40, 127, 0, 0, 40, 0, 0, 0}, 12, 1200, 2200},
            {"TRX-XC", {40, 127, 0, 0, 0, 0, 0, 0}, 300, 90, 180},
            {"TRX-B2", {40, 127, 0, 0, 0, 0, 0, 0}, 300, 24, 46},
            {"EFM-BD", {40, 127, 16, 0, 0, 1, 0, 0}, 100, 0, 0},
            {"EFM-SD", {40, 127, 0, 0, 0, 0, 0, 0}, 20, 0, 0},
            {"EFM-XT", {40, 127, 0, 0, 0, 0, 0, 0}, 100, 0, 0},
            {"EFM-CP", {40, 127, 0, 0, 0, 0, 0, 0}, 20, 0, 0},
            {"EFM-CB", {40, 127, 0, 0, 0, 0, 0, 0}, 20, 0, 0},
            {"PI-BD", {30, 127, 64, 0, 0, 0, 0, 0}, 40, 30, 48},
            {"PI-SD", {30, 127, 64, 0, 0, 0, 0, 0}, 40, 105, 128},
            {"PI-MT", {30, 127, 64, 64, 0, 0, 0, 0}, 40, 85, 110},
        };
        static const int steps[5] = {-12, -7, 7, 12, 0};
        for (i = 0; i < sizeof tones / sizeof *tones; ++i) {
            const unsigned type = named(tones[i].name), from = tones[i].from, len = (from == 300 ? 256 : 128) * 32;
            double lo = tones[i].lo ? tones[i].lo : 30, hi = tones[i].hi ? tones[i].hi : 2000, c4;
            play(type, tones[i].knob, NOTE(60), NOTE(60), 0, from + len / 32, out_a);
            c4 = tone(out_a + from * 32, len, lo, hi);
            for (unsigned j = 0; j < 5; ++j) {
                const int bend = !steps[j];            /* the last: an octave up, moved while it sounds */
                const int st = bend ? 12 : steps[j];
                /* a PI drum's modes: up only, and looser (their words are coarse under PTCH 0's) */
                const int modes = tones[i].name[0] == 'P';
                const double want = c4 * pow(2, st / 12.0);
                double got;
                if (modes && st < 0) continue;
                play(type, tones[i].knob, NOTE(bend ? 60 : 60 + st), NOTE(60 + st), bend ? from - 8 : 0, from + len / 32, out_b);
                got = 12 * log2(tone(out_b + from * 32, len, want * 0.88, want * 1.14) / want);
                CHECK(fabs(got) < (modes ? 0.4 : from == 300 ? 0.25 : 0.12), "%s: %s%+d semitones from %.1f Hz is %.2f off", tones[i].name, bend ? "bent " : "", st, c4, got);
            }
        }
    }
    {
        static const char *const metal[2] = {"PI-RC", "PI-CC"};
        for (i = 0; i < 2; ++i) {
            const unsigned type = named(metal[i]);
            unsigned char k[8], low[8], high[8];
            memcpy(k, md_voice[type]->control_defaults, 8); k[0] = 64;
            memcpy(low, k, 8); low[0] = 0;
            memcpy(high, k, 8); high[0] = 127;
            play(type, k, NOTE(73), NOTE(73), 0, 200, out_a);
            play(type, high, NOTE(60), NOTE(60), 0, 200, out_b);
            CHECK(!memcmp(out_a, out_b, 200 * 128), "%s: over an octave up is not PTCH 127", metal[i]);
            play(type, k, NOTE(47), NOTE(47), 0, 200, out_a);
            play(type, low, NOTE(60), NOTE(60), 0, 200, out_b);
            CHECK(!memcmp(out_a, out_b, 200 * 128), "%s: over an octave down is not PTCH 0", metal[i]);
        }
    }
    {
        const unsigned type = named("PI-HH");
        static const unsigned char at[3] = {64, 127, 0};
        static const unsigned char notes[3][2] = {{60, 60}, {73, 60}, {47, 60}};
        for (i = 1; i < 3; ++i) {
            uint32_t length[2];
            for (unsigned j = 0; j < 2; ++j) {
                unsigned char k[8];
                memcpy(k, md_voice[type]->control_defaults, 8); k[0] = at[j ? i : 0];
                play(type, k, NOTE(notes[i][j]), NOTE(notes[i][j]), 0, 4, out_a);
                length[j] = md_tracks[0].state.pi_hh.storage.voice.pitch;
            }
            CHECK(length[0] == length[1], "PI-HH: note %u gives a line of %06x, PTCH %u %06x", notes[i][0], length[0], at[i], length[1]);
        }
    }
    for (i = 0; i < MD_VOICES; ++i) {
        /* track 0 sounds the same with track 1 on another note and a voice of its own */
        const unsigned other = named(i == named("TRX-SD") ? "TRX-B2" : "TRX-SD");
        int32_t none[32];
        unsigned char k[8];
        for (unsigned j = 0; j < 8; ++j) k[j] = j < md_voice[i]->control_count ? md_voice[i]->control_defaults[j] : 0;
        play(i, k, NOTE(65), NOTE(65), 0, 100, out_a);
        memset(md_tracks, 0, sizeof md_tracks);
        for (unsigned b = 0; b < 100; ++b) {
            one(other, 1, md_voice[other]->control_defaults, NOTE(b & 1 ? 40 : 80), b % 16 == 0, none);
            one(i, 0, k, NOTE(65), b == 0, out_b + 32 * b);
        }
        CHECK(!memcmp(out_a, out_b, 100 * 128), "%s: another track's note moves it", md_voice[i]->name);
    }
    if (!bad) puts("PASS the note's pitch: ratios, 24 voices with PTCH, tones within 0.4 semitones, PI cymbals, bends, tracks apart");
    return bad;
}
