/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's voice: a 303-style monophonic synth in portable integer C, with
 * no firmware calls. The AUDIO glue (audio.c) and the host test
 * (tests/test_acid_st.py) both build this file. No FPU, no 64-bit
 * arithmetic, a few divisions per block and none per sample.
 *
 * Signal path, after the 303's: oscillator (band-limited saw or square, or
 * triangle) -> drive -> a gentle low-pass that rounds its edges (5 kHz) ->
 * the input coupling's high-pass (44 Hz) -> a
 * four-pole low-pass solved without a delay in its loop (trapezoidal
 * stages), whose resonance feedback passes a high-pass at 150 Hz, as the
 * 303's does (so the bass stays under the resonance) -> the VCA envelope
 * (3 ms attack, slow decay) and the accent's gain -> the output coupling's
 * high-pass (24 Hz).
 *
 * The filter envelope (the MEG) decays from each new note; ENV MOD sweeps
 * the cutoff up with it and lowers its base, as the original's does. An
 * accented note forces the decay short, and its level, smoothed by the
 * accent capacitor, pushes the cutoff and the gain. The resonance also slows
 * that capacitor (on the 303 one pot does both), so with high resonance
 * accents close together climb in a "wow".
 */
#ifndef ACID_ENGINE_H
#define ACID_ENGINE_H
typedef unsigned int acid_u32;
typedef int acid_s32;
#define ACID_BLOCK 32u
enum {ACID_SAW, ACID_SQUARE, ACID_TRIANGLE, ACID_WAVES};
/* DTYP (0.6.0): where DRIV drives. PRE: into the filter (the 303's input,
 * as before 0.6); the others: a distortion after the filter. */
enum {ACID_PRE, ACID_OVERDRIVE, ACID_DISTORTION, ACID_FUZZ, ACID_FOLD, ACID_DISTS};

/* One block's controls. Knob values are 0..127 (the Sound word >> 8);
 * pitch is Q8 semitones (MIDI note << 8). */
struct acid_in {
    acid_s32 pitch;            /* target pitch, Q8 semitones */
    acid_u32 wave;             /* ACID_SAW, ACID_SQUARE, ACID_TRIANGLE */
    acid_u32 cutoff, reso, envmod, decay, accent, slide_time, drive, level;
    acid_u32 trig;             /* a new note starts this block */
    acid_u32 accented;         /* that note is accented */
    acid_u32 slide;            /* that note slides in from the last one: no envelope restart */
    acid_u32 dist;             /* DTYP: ACID_PRE .. ACID_FOLD */
    acid_u32 tone;             /* DTON 0..127: the distortion's low-pass (127: open) */
};

struct acid_voice {
    acid_u32 phase;            /* oscillator phase, 2^32 = one cycle */
    acid_s32 pitch;            /* current (gliding) pitch, Q8 semitones */
    acid_u32 meg;              /* filter envelope, Q30 */
    acid_u32 vca;              /* VCA envelope, Q30 */
    acid_u32 attack;           /* blocks left in the VCA's attack */
    acid_s32 cap;              /* accent capacitor, Q14 */
    acid_u32 accented;         /* the sounding note is accented */
    acid_u32 sounding;         /* a note has started since init */
    acid_s32 s[4];             /* the low-pass stages' states, Q22 */
    acid_s32 fb, hin, hout;    /* the three high-passes' states, Q22 */
    acid_s32 osc;              /* the oscillator's rounding low-pass, Q22 */
    acid_s32 tone;             /* the distortion's tone low-pass, Q16 */
    acid_u32 gain;             /* last block's output gain, Q12 */
};

void acid_init(struct acid_voice *v);
/* One block: adds the voice's output (Q30, |x| < 2^30) to acc[0..31]. */
void acid_block(struct acid_voice *v, const struct acid_in *in, acid_s32 *acc);
/* Phase increment per sample for a pitch in Q8 semitones. */
acid_u32 acid_increment(acid_s32 pitch8);
#endif
