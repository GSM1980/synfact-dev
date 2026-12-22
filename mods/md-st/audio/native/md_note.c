/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/md_note.c - the note's pitch as a ratio, and a word times it (md_note.h).
 */
#include "md_note.h"

uint32_t md_note_ratio = MD_NOTE_UNITY;
int32_t md_note_octaves = 0;

void md_note_make(uint32_t pitch, uint32_t *ratio, int32_t *octaves)
{
    /* 2^(i/48) in Q15: a quarter of a semitone a step, straight lines between
     * (under 0.05 cents from the curve) */
    static const uint16_t curve[49] = {
        32768, 33245, 33728, 34219, 34716, 35221, 35734, 36254, 36781, 37316, 37859, 38409,
        38968, 39535, 40110, 40693, 41285, 41886, 42495, 43113, 43740, 44376, 45022, 45677,
        46341, 47015, 47699, 48393, 49097, 49811, 50535, 51270, 52016, 52773, 53540, 54319,
        55109, 55911, 56724, 57549, 58386, 59235, 60097, 60971, 61858, 62757, 63670, 64596,
        65535,
    };
    int32_t offset = (int32_t)(pitch - (60u << 16)), octave = 0;
    if (offset > (67 << 16)) offset = 67 << 16;             /* notes 0 to 127 */
    if (offset < -(60 << 16)) offset = -(60 << 16);
    *octaves = offset / 12 * 256;                           /* Q16 to Q24 */
    while (offset < 0) { offset += 12 << 16; --octave; }
    while (offset >= 12 << 16) { offset -= 12 << 16; ++octave; }
    {
        const uint32_t i = (uint32_t)offset >> 14, f = (uint32_t)offset & 0x3fffu;
        const uint32_t m = curve[i] + (((uint32_t)(curve[i + 1u] - curve[i]) * f + 0x2000u) >> 14);
        *ratio = (uint32_t)octave << 16 | m;
    }
}

uint32_t md_note_scale(uint32_t w, uint32_t max)
{
    const uint32_t m = md_note_ratio & 0xffffu;
    const int32_t octave = (int32_t)md_note_ratio >> 16;
    /* w m / 2^11: the product in Q4, from two 32-bit ones */
    uint32_t v = (w >> 11) * m + (((w & 0x7ffu) * m) >> 11);
    if (octave >= 4) {
        const unsigned up = (unsigned)octave - 4u;
        return v > max >> up ? max : v << up;
    }
    {
        const unsigned down = (unsigned)(4 - octave);
        v = (v + (1u << (down - 1u))) >> down;
        return v > max ? max : v;
    }
}

uint32_t md_note_length(uint32_t w)
{
    if (md_note_ratio == MD_NOTE_UNITY) return w;
    {
        const uint32_t m = (1u << 30) / (md_note_ratio & 0xffffu);      /* 1/2 to 1 in Q15 */
        const int32_t octave = (int32_t)md_note_ratio >> 16;            /* -5 to 5 */
        uint32_t v = (w >> 11) * m + (((w & 0x7ffu) * m) >> 11);        /* Q4 */
        if (octave > -4) v >>= (unsigned)(4 + octave);
        else v <<= (unsigned)(-4 - octave);
        return v < 0x20427fu ? 0x20427fu : v > 0x7fffffu ? 0x7fffffu : v;
    }
}
