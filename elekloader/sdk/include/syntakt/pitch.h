/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ELEKLOADER_ST_PITCH_H
#define ELEKLOADER_ST_PITCH_H

#define ST_PITCH_TRACKS 12u

/* MAIN IRQ, once per audio block. Borrowed arrays of 12 entries. The pitch
 * words are signed Q16 semitones (60 << 16 is C4) and include modulation and
 * native voice detune. Owners are zero-based physical tracks. Detune is null
 * unless a voice group published offsets. Preserve signed pitches and
 * their modulation excursions when editing in place. Preserve
 * EMAC state if used. No heap/IO. */
typedef void (*st_pitch_callback)(int *pitch, const unsigned char *owners,
                                  const int *detune);

struct st_pitch_api {
    /* Bank module init only. One slot per module in the bank. Returns a
     * nonzero token or zero on refusal.
     * Enabled callbacks run in registration order after bank acceptance. */
    unsigned int (*subscribe)(st_pitch_callback);
    /* Set a token's interest from init or task context. Bounded and safe
     * against the pitch IRQ. The callback list is immutable after init. */
    void (*enable)(unsigned int token, unsigned int enabled);
    const unsigned char *owners;
};

#endif
