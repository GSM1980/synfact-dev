/* SPDX-License-Identifier: GPL-2.0-or-later
 * Digital track filters after the stock's (TYPE 0..7): the ids both sides use. */
#ifndef FILTER_ST_H
#define FILTER_ST_H
enum {
    FILTER_FIRST=8,
    FILTER_BP=8,FILTER_NOTCH,FILTER_LP1,FILTER_HP1,FILTER_HP4,FILTER_OB4,FILTER_OB2,
    FILTER_COMB,FILTER_VOWEL,FILTER_BANK,FILTER_FOLD,FILTER_CRUSH,FILTER_RING,
    FILTER_PHASER,FILTER_FLANGER,
    FILTER_END,FILTER_LAST=FILTER_END-1
};
/* BASE/WDTH's Q: a module parameter in the Sound's word 0 (the None slot,
 * which no digital machine uses). MAIN sends it, 0..127, in the unused low
 * byte of the row's TYPE word. The stereo engine asks for the Q alone, for a
 * stock TYPE it runs itself, with FILTER_ONLY_Q added to the track number. */
#define FILTER_Q_ID 0x413u                             /* ST_MODULE_ID + 26 */
#define FILTER_Q_UI 0x4fau
#define FILTER_Q_SLOT 0u
#define FILTER_ONLY_Q 16u
#endif
