/* SPDX-License-Identifier: GPL-2.0-or-later
 * Core 2.10, ST_EV_USB_MAIN: void f(int *interleaved), MAIN audio IRQ.
 * Exactly 32 stereo frames of signed PCM32, native USB MAIN level/polarity.
 * Borrowed and writable for this callback only, before the stock scatter to
 * USB's first two slots. Tracks/other USB slots and physical DACs are untouched.
 * Capture original PCM before replacing it. Do not allocate, wait or do IO;
 * preserve all EMAC state (copy-only code need not touch it).
 * Both output events run only for normal mixing; the reduced Recorder and
 * project mixers keep their native preview/silence output.
 */
#ifndef ELEKLOADER_ST_OUTPUT_H
#define ELEKLOADER_ST_OUTPUT_H
#define ST_OUTPUT_FRAMES 32u
#define ST_OUTPUT_CHANNELS 2u
/* ST_EV_MAIN_OUT: void f(int *codec,const int *usb_main).
 * codec contains 32 frames of eight signed 24-bit-in-s32 DAC words.
 * MAIN L = word 5, R = word 3. Other slots are digital analog-voice layers
 * and the analog-FX input, and must remain untouched. usb_main is the same
 * block already processed by ST_EV_USB_MAIN. This call precedes the native
 * output cache flush, analog-control-frame send and next DMA handoff.
 * Borrowed pointers, MAIN IRQ; same no IO/heap/wait/EMAC-clobber rule.
 * INT_TO_MAIN is the native IRQ-side runtime copy, not persistent settings:
 * 0 off, 1 auto, 2 on. A temporary gate must restore it in the SAME IRQ.
 * USB MAIN has native inverted polarity. Physical direct PCM is saturating
 * negation of usb_main, then arithmetic >>8, checked against stock EMAC. */
#define ST_OUTPUT_INT_TO_MAIN (*(volatile unsigned char *)0x8000313du)
#endif
