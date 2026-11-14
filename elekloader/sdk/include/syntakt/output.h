/* SPDX-License-Identifier: GPL-2.0-or-later
 * Core 1.9, ST_EV_USB_MAIN: void f(int *interleaved), MAIN audio IRQ.
 * Exactly 32 stereo frames of signed PCM32, native USB MAIN level/polarity.
 * Borrowed and writable for this callback only, before the stock scatter to
 * USB's first two slots. Tracks/other USB slots and physical DACs are untouched.
 * Capture original PCM before replacing it. Do not allocate, wait or do IO;
 * preserve all EMAC state (copy-only code need not touch it).
 */
#ifndef ELEKLOADER_ST_OUTPUT_H
#define ELEKLOADER_ST_OUTPUT_H
#define ST_OUTPUT_FRAMES 32u
#define ST_OUTPUT_CHANNELS 2u
#endif
