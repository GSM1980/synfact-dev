/* SPDX-License-Identifier: GPL-2.0-or-later
 * Sequencer step order per track (seq-direction.s), and the second halves of
 * tracks longer than 64 steps. Built once into the seqstep-st service, which
 * Playhead and the 128-step tracks share. Task side only. */
#ifndef PLAYHEAD_SEQ_DIRECTION_H
#define PLAYHEAD_SEQ_DIRECTION_H
#define PLAYHEAD_TRACKS 13u              /* 12 audio tracks and the FX track */
enum {PLAYHEAD_UNCHECKED,PLAYHEAD_READY,PLAYHEAD_REFUSED};
/* The order a track plays its steps in. FORWARDS is stock. */
enum {PLAYHEAD_FORWARDS,PLAYHEAD_BACKWARDS,PLAYHEAD_PENDULUM,PLAYHEAD_RANDOM,PLAYHEAD_WALK,
      PLAYHEAD_ANCHOR,PLAYHEAD_STUTTER,PLAYHEAD_FOLD,PLAYHEAD_WALK_PLUS,PLAYHEAD_MODES};
/* The live kits, one per pattern. */
#define PLAYHEAD_KITS 128u
#define PLAYHEAD_KIT_BASE 0x41ad6134u
#define PLAYHEAD_KIT_BYTES 0x1618u
/* Each kit's track modes; 0 forwards. Read by the sequencer interrupt. */
extern volatile unsigned char playhead_modes[PLAYHEAD_KITS][16];
/* A live kit's index, PLAYHEAD_KITS for any other address; the playing one. */
unsigned int playhead_kit_index(unsigned int kit);
unsigned int playhead_active_kit(void);
/* Sets kit k's track t mode. Installs the step sites while some kit has a
 * mode and takes them out when none has. 0 done; 1 the stock bytes are not
 * the expected ones: nothing is written, the mode stays FORWARD. */
unsigned int playhead_seq_set(unsigned int k,unsigned int t,unsigned int mode);
/* Kit k's thirteen modes at once (persist.c); null: all FORWARD. */
void playhead_seq_load(unsigned int k,const unsigned char *modes);
/* The step track t plays for the stock forwards count j (seq-direction.c).
 * compute 0: only a step already chosen (the UI task). */
unsigned int playhead_step(unsigned int t,unsigned int j,const unsigned char *pattern,unsigned int compute);
extern unsigned int playhead_seq_state;  /* PLAYHEAD_UNCHECKED, READY or REFUSED */
extern unsigned int playhead_seq_installed;

/* ---- tracks longer than 64 steps (seqstep-st clients) ----
 * st_steps_len[t] (t < 13, the FX track too), when set, is the length track t of the pattern
 * st_steps_pattern counts to instead of its own (64 at most): the step order
 * works on it. st_steps_half is a register-ABI routine (d1 = a step, d7 = t,
 * a0 = the pattern -> d1 = the step in its half's image, a0 = that image;
 * every other register kept): the five sites hand the trig preparation that
 * image and step, and the UI step & 63. st_steps_shown (d0 = t, d1 = the step
 * a track plays -> d0 = the step the trig LEDs show; d1/a0/a1 scratch)
 * follows the LEDs' step. st_steps_loop (d0 = t, d1 = a step below 128 ->
 * d1; every other register kept) is the client's page loop over those
 * steps: the UI copy runs a long track's steps through it before the & 63,
 * as the UI's own loop remap does not see them. Any of the three may be 0. */
extern volatile unsigned int st_steps_pattern;
extern volatile unsigned char st_steps_len[16];
extern volatile unsigned int st_steps_half,st_steps_shown,st_steps_loop;
/* The UI copy's steps of a long track before the & 63 (0..127, after the
 * loop): [t] the one playing (the UI's 444e3370), [16 + t] the next. */
extern volatile unsigned char st_steps_ui_real[32];
/* Asks for the sites (on 1) or gives them up; 0 done, 1 refused (the stock
 * bytes are not the expected ones: nothing is written). */
unsigned int st_steps_use_halves(unsigned int on);
/* The step track t of the playing pattern plays now, in its order (UI task). */
unsigned int st_steps_played(unsigned int t);
#endif
