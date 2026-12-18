/* SPDX-License-Identifier: GPL-2.0-or-later
 * The acid line generator (ACID GEN): portable integer C, no state of its own, no
 * firmware calls. It makes and mutates a line (trig, note, accent, slide per
 * step) that the TRIG page (main.c) writes to the pattern.
 *
 * Inspired by the behaviour of Iftah's "Sting" Max for Live device (density,
 * accent and slide chances, mutation of a running line). Written from
 * scratch: no code, table or data of Sting's is used here.
 */
#ifndef ACID_GEN_H
#define ACID_GEN_H
#define ACID_GEN_STEPS 64u
#define ACID_GEN_CELL 16u
/* The generator's controls, each 0..127 as the GEN page stores them. */
struct acid_gen_params {
    unsigned int density;  /* DENS: how many steps get a trig */
    unsigned int accent;   /* ACCP: chance of an accent on a trig */
    unsigned int slide;    /* SLDP: chance a trig slides from the trig before */
    unsigned int range;    /* RNGE: how far the notes reach above the root, 0..24 st */
    unsigned int octave;   /* OCTP: chance of an octave jump, up (mostly) or down */
    unsigned int mutate;   /* MUT: how much MUTATE changes */
};
/* A scale: bit k of mask = the note k semitones above root is in it. */
struct acid_gen_scale {unsigned int mask;int root;};
struct acid_line {
    unsigned int length;
    unsigned char trig[ACID_GEN_STEPS],note[ACID_GEN_STEPS];
    unsigned char accent[ACID_GEN_STEPS],slide[ACID_GEN_STEPS];
};
/* xorshift32; *seed must not be 0 (0 is replaced). */
unsigned int acid_gen_random(unsigned int *seed);
/* The scale to use: the pattern's (mask nonzero), else natural minor on
 * the track note's pitch class, so that a line always has a key. */
void acid_gen_default_scale(struct acid_gen_scale *s,int track_note);
/* The root the line circles: the scale root nearest to the track note. */
int acid_gen_root(const struct acid_gen_scale *s,int track_note);
/* A new line of length steps (1..64; others give length 0). */
void acid_gen_generate(struct acid_line *out,unsigned int length,int track_note,
                       const struct acid_gen_scale *s,const struct acid_gen_params *p,
                       unsigned int *seed);
/* Change some steps of line in place (MUT, of 127, is how much). */
void acid_gen_mutate(struct acid_line *line,int track_note,const struct acid_gen_scale *s,
                     const struct acid_gen_params *p,unsigned int *seed);
/* Make a line consistent: accents and slides only on trigs, a slide only
 * after a trig (step 0 after the last step), notes 0..127. */
void acid_gen_normalize(struct acid_line *line);
#endif
