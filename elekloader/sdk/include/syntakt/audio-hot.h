/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bank code for the AUDIO CPU's internal SRAM.
 *
 * A function marked here is linked into a window of AUDIO SRAM when a module of
 * the bank offers one (mods/sram-code-st), and stays in DDR with the rest when
 * none does or the windows are full. A line of code that misses costs 16 cycles
 * from SRAM and 31 from DDR, so this is for code that runs in every block, in
 * one pass: a loop gains nothing. The bank builder fills the windows by priority
 * (two digits, the lowest first), then in link order. mods/core-st/SMZ4.md,
 * "AUDIO SRAM windows".
 *
 * Assembler: .section .hot.20.my_name,"ax",@progbits. No short branch may leave
 * the section. */
#ifndef ELEKLOADER_ST_AUDIO_HOT_H
#define ELEKLOADER_ST_AUDIO_HOT_H
#ifdef __m68k__
#define ST_AUDIO_HOT(priority,name) __attribute__((section(".hot." #priority "." #name)))
#else                                  /* a test on the computer */
#define ST_AUDIO_HOT(priority,name)
#endif
#endif
