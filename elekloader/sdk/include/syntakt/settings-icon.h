/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ELEKLOADER_SYNTAKT_SETTINGS_ICON_H
#define ELEKLOADER_SYNTAKT_SETTINGS_ICON_H

/* SETTINGS glyphs use nine columns, with the bottom pixel in bit 31.
 * The native bitmap borrows the arrays for the duration of the blit. */
static inline void st_settings_icon(void *ctx, int x, int y, const unsigned int pixels[9])
{
    static const unsigned int mask[9] = {
        0xff800000u, 0xff800000u, 0xff800000u, 0xff800000u, 0xff800000u,
        0xff800000u, 0xff800000u, 0xff800000u, 0xff800000u
    };
    unsigned int bitmap[8];
    ((void (*)(void *, unsigned int, unsigned int, const void *, const void *))0x400f72beu)
        (bitmap, 9, 9, pixels, mask);
    ((void (*)(void *, void *, int, int, unsigned int))0x400f8f70u)(ctx, bitmap, x, y, 0);
    ((void (*)(void *))0x400f71f0u)(bitmap);
}

#endif
