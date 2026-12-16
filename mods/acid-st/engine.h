/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's voice: a 303-style monophonic synth in portable integer C, with
 * no firmware calls. The AUDIO glue (audio.c) and the host test
 * (tests/test_acid_st.py) both build this file. No FPU, no 64-bit
 * arithmetic, two divisions per block and none per sample.
 *
 * Signal path: oscillator (band-limited saw or square, or triangle) ->
 * drive -> four-pole resonant low-pass with a soft-clipped feedback path ->
 * accent gain -> output. The filter envelope (the 303's MEG) decays from
 * each new note; an accented note forces its decay short, and its level,
 * smoothed by a slow "accent capacitor", pushes both the cutoff and the gain.
 * Accents close together do not let the capacitor discharge, so their sweep
 * rises from note to note, as on the original circuit.
 */
#ifndef ACID_ENGINE_H
#define ACID_ENGINE_H
typedef unsigned int acid_u32;
typedef int acid_s32;
#define ACID_BLOCK 32u
enum {ACID_SAW, ACID_SQUARE, ACID_TRIANGLE, ACID_WAVES};

/* One block's controls. Knob values are 0..127 (the Sound word >> 8);
 * pitch is Q8 semitones (MIDI note << 8). */
struct acid_in {
    acid_s32 pitch;            /* target pitch, Q8 semitones */
    acid_u32 wave;             /* ACID_SAW, ACID_SQUARE, ACID_TRIANGLE */
    acid_u32 cutoff, reso, envmod, decay, accent, slide_time, drive, level;
    acid_u32 trig;             /* a new note starts this block */
    acid_u32 accented;         /* that note is accented */
    acid_u32 slide;            /* that note slides in from the last one: no envelope restart */
};

struct acid_voice {
    acid_u32 phase;            /* oscillator phase, 2^32 = one cycle */
    acid_s32 pitch;            /* current (gliding) pitch, Q8 semitones */
    acid_u32 meg;              /* filter envelope, Q30 */
    acid_s32 cap;              /* accent capacitor, Q14 */
    acid_u32 accented;         /* the sounding note is accented */
    acid_u32 sounding;         /* a note has started since init */
    acid_s32 y[4];             /* filter stages, Q22 */
    acid_u32 g;                /* last block's filter coefficient, Q15 */
    acid_u32 gain;             /* last block's output gain, Q12 */
};

void acid_init(struct acid_voice *v);
/* One block: adds the voice's output (Q30, |x| < 2^30) to acc[0..31]. */
void acid_block(struct acid_voice *v, const struct acid_in *in, acid_s32 *acc);
/* Phase increment per sample for a pitch in Q8 semitones. */
acid_u32 acid_increment(acid_s32 pitch8);
#endif
