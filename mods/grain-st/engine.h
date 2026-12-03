/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's granular engine: portable integer C, no firmware calls. The
 * AUDIO glue (audio.c) and the host test (tests/test_grain_st.py) both build
 * this file. No FPU, no 64-bit arithmetic, no division per sample.
 *
 * One voice (one track) plays up to eight grains at once, after the Tonverk's
 * Grainer (mods/grain-st/README.md has the design and the parameters).
 */
#ifndef GR_ENGINE_H
#define GR_ENGINE_H
typedef unsigned int grain_u32;
typedef int grain_s32;
typedef short grain_s16;
#define GR_BLOCK 32u
#define GR_MAX 7u                  /* AMNT: grains sounding at once (1..7) */
#define GR_MAX_PAN 4u              /* with PAN above 0: at most 4 */
#define GR_CUT 240u                /* a grain past those 4 when PAN goes up: faded out in 5 ms */
/* Physical grains: AMNT may end and start again inside one block (OSC with
 * DENS 0 ends seven grains and starts seven more on the same frame). */
#define GR_SLOTS 16u
#define GR_TEMPO_DEFAULT 14400u    /* 120 BPM x 120 (ST_MACHINE_TEMPO_PARAMETER) */
#define GR_DIVISIONS 12u
#define GR_SIZE_MIN 480u           /* 10 ms at 48 kHz */
#define GR_SIZE_MAX 96000u         /* 2 s */
enum {GR_RAND,GR_SYNC,GR_OSC};
/* A profile build's parts (audio.c, GR_PROFILE): the native update, the rest
 * of the update, the grains' block work (clock, windows, gains, the grains at
 * a sample's end), the runs, the rest of grain_block, the tail, the rest of
 * the render, and the block period. */
enum {GR_PROF_NATIVE,GR_PROF_UPDATE,GR_PROF_PREPARE,GR_PROF_RUNS,GR_PROF_AFTER,GR_PROF_TAIL,GR_PROF_RENDER,
      GR_PROF_PERIOD,GR_PROF_GRAINS,GR_PROF_PARTS};
#define GR_PROF_MAGIC 0x5052u      /* the profile in a track's display marks (word 15) */

/* One grain, the fields every block reads, 40 bytes (68 before: the slots
 * of eight tracks were more than the 8 KiB data cache). idx/frac: the read
 * cursor (frames, Q16 fraction); wl: the window at age (the last block's end
 * value, Q15); age and len in output samples; atk/rel: the window's ramps
 * and their reciprocals; ml, mr, mm: the balance (or none) x 1/sqrt(AMNT)
 * at the start, Q15; dir +1 or -1; delay: the frame of the current block it
 * starts on. Whether a slot sounds is a bit of the voice's on. */
struct grain_grain {
    grain_u32 idx;
    unsigned short frac;short wl;
    grain_u32 age,len,atk,rel,inv_atk,inv_rel;
    short ml,mr,mm;
    signed char dir;unsigned char delay;
};
struct grain_voice {
    struct grain_grain g[GR_SLOTS];
    grain_u32 on;                     /* bit k: slot k sounds */
    short bal[GR_SLOTS];              /* slot k's balance, -32767 (left) .. 32767 (right), for the marks */
    const grain_s16 *pcm;
    grain_u32 frames,seed,clock,scan_idx,scan_frac,size_raw,size_len,spawned;   /* spawned: in the last block */
};
/* A run's read cursor: frame i, fraction f (16 bits), Q16 step (signed). */
struct grain_cursor {grain_s32 i;grain_u32 f;grain_s32 step;};
/* n frames of one grain from the cursor, every read inside the sample: adds
 * s x gl to l (and s x gr to r), the gains moving by their slopes; the
 * cursor moves on. mm: mono sample, one side; ms: mono, both sides; sm, ss:
 * stereo sample. grains.s on the unit; the _c ones are the same arithmetic in C. */
void grain_run_mm(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_ms(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_sm(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_ss(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
/* A grain's block inside the sample, for the jobs below: its cursor, its
 * frames, where they add, and the gains with their slopes. 40 bytes. */
struct grain_job {grain_s32 i;grain_u32 f;grain_s32 step;grain_u32 n;grain_s32 *l,*r;grain_s32 gl,dgl,gr,dgr;};
/* Every job of a block in one call (grains.s, registers saved once), i and f
 * back into the jobs; the whole-frame loop where f and the step's fraction are
 * 0. grain_jobs_c: the same in C (host builds, and the target check). kind:
 * 0 mm, 1 ms, 2 sm, 3 ss. */
void grain_jobs_mm(const grain_s16 *,struct grain_job *,grain_u32);
void grain_jobs_ms(const grain_s16 *,struct grain_job *,grain_u32);
void grain_jobs_sm(const grain_s16 *,struct grain_job *,grain_u32);
void grain_jobs_ss(const grain_s16 *,struct grain_job *,grain_u32);
void grain_jobs_c(const grain_s16 *,struct grain_job *,grain_u32,grain_u32 kind);
/* grain_whole_*: the same for a whole-frame step from a whole frame (f and
 * the step's fraction 0: unity pitch, octaves): no interpolation. grains.s only;
 * the _c runs give the same words there. */
void grain_whole_mm(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_whole_ms(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_whole_sm(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_whole_ss(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_mm_c(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_ms_c(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_sm_c(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
void grain_run_ss_c(const grain_s16 *,struct grain_cursor *,grain_s32 *,grain_s32 *,grain_u32,grain_s32,grain_s32,grain_s32,grain_s32);
/* What one block needs. pcm/frames/stereo: the pool sample (frames are L, R
 * pairs when stereo; both are read and mixed). step: Q16 frames per output
 * sample, grain_step(). The rest are the Sound's Q8 words, 0..0x7f00 unless
 * said: amnt 0x100..0x800, mode 0..0x200, scan centred on 0x4000, tempo
 * BPM x 120. */
struct grain_in {
    const grain_s16 *pcm;
    grain_u32 frames,stereo,step;
    grain_u32 dens,size,pos,scan,sprd,pan,amnt,dir,fade,shap,mode,tempo;
    /* The most grains that may start in this block; the rest start on the
     * next block's first frame. A burst (AMNT grains on one frame, or every
     * track's trig on one step) is spread over a few blocks instead of
     * costing one block all of it. GR_SPAWNS_ANY: no limit. */
    grain_u32 spawns;
};
#define GR_SPAWNS_ANY 0xffffffffu
/* Q16 step for a pitch in Q8 semitones (MIDI note << 8; 60 << 8 plays the
 * sample at its own rate), within +-48 semitones of C4. */
grain_u32 grain_step(grain_s32 pitch8);
/* SIZE (Q8 word) to samples: 10 ms .. 2 s, exponential. */
grain_u32 grain_size(grain_u32 raw);
/* SYNC: DENS (Q8 word) to its division, 0 (1 bar) .. 11 (1/64). */
grain_u32 grain_division(grain_u32 dens);
/* A division's length in 1/48 beat. */
extern const unsigned char grain_div48[GR_DIVISIONS];
void grain_init(struct grain_voice *v,grain_u32 seed);
/* A new note: SCAN and the grain clock restart, the first grain is due on the
 * next block's first frame. Grains already playing play to their end. */
void grain_trig(struct grain_voice *v);
/* Silence: every grain ends now. */
void grain_stop(struct grain_voice *v);
/* One block: adds the grains to l[0..31] (and r[0..31]; r null: mono, no
 * pan). One grain at full scale and full window adds 2^29 a sample; the
 * caller scales (audio.c, grain_output). Returns the grains it rendered. */
grain_u32 grain_block(struct grain_voice *v,const struct grain_in *in,grain_s32 *l,grain_s32 *r);
/* acc (32 samples, 2^29 = full scale) to the track's Q31 output, saturating. */
void grain_output(const grain_s32 *acc,grain_s32 *out);
/* For the display (core 2.11 marks, main.c's SYN 1). The playhead, POS plus
 * SCAN, in frames (0 without a sample). */
grain_u32 grain_playhead(const struct grain_voice *v,const struct grain_in *in);
/* One mark per sounding grain, at most 16, the rest 0: bit 15 set, bits
 * 14..10 its balance (1 left, 16 centre, 31 right), bits 9..0 where it reads
 * now, in 1/1024 of the sample. Returns the marks written. */
#define GR_MARK 0x8000u
#define GR_MARK_PAN(m) (((m)>>10)&31u)
#define GR_MARK_AT(m) ((m)&1023u)
grain_u32 grain_marks(const struct grain_voice *v,unsigned short *marks);
#define GR_ON(v,k) (((v)->on>>(k))&1u)
#endif
