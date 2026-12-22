/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/md_note.h - the note's pitch on a voice's own (MD 0.5.0).
 *
 * The Machinedrum has no notes: a voice is tuned by its PTCH knob. Here C4 (60)
 * is the knob as it is, and any other pitch multiplies the oscillators' phase
 * step words the knob gives by 2^((pitch - 60) / 12). Each voice does it where
 * it makes those words from its controls (tools/md_port.py, NOTE), and md.c
 * asks for them again only when the pitch moves (md_voice_retune): a held pitch
 * costs nothing in the voice.
 *
 * md.c sets these for the track before anything that makes controls.
 */
#ifndef MD_NOTE_H
#define MD_NOTE_H
#include "../voices/md-types.h"

#define MD_NOTE_UNITY 0x8000u
extern uint32_t md_note_ratio;      /* low half: 1..2 in Q15; high half: the octave, signed */
extern int32_t md_note_octaves;     /* the same as octaves in Q24, for a voice that takes an exponent */

/* pitch (Q16 semitones, as the AUDIO scheduler gives it) as the two above */
void md_note_make(uint32_t pitch, uint32_t *ratio, int32_t *octaves);
/* w (0..0x7fffff) times the ratio, rounded, and never past max */
uint32_t md_note_scale(uint32_t w, uint32_t max);
/* w divided by the ratio, for a word that is a delay's length (PI-RC, CC and HH), kept
 * within what their PTCH reaches: 0x20427f (127, the highest) to 0x7fffff (0) */
uint32_t md_note_length(uint32_t w);

static inline uint32_t md_note(uint32_t w, uint32_t max)
{
    return md_note_ratio == MD_NOTE_UNITY ? w : md_note_scale(w, max);
}
#endif
