/* SPDX-License-Identifier: GPL-2.0-or-later
 * What the two sides of the AUDIO SRAM probe share: the mailbox words. */
#ifndef AUDIO_SRAM_PROBE_H
#define AUDIO_SRAM_PROBE_H
#define ASP_QUERY 0x48543133u          /* System info's header; its command is 4, ours 5 */
#define ASP_COMMAND 5u
#define ASP_REPLY 0x53524d50u          /* "SRMP" + page */
#define ASP_PAGES 3u                   /* of six words */
#define ASP_BODIES 4u
#define ASP_MODES 5u
/* Reply words, in order: the state, faults (a bit per mode), blocks, errors,
 * the live run's shortest << 16 | longest, the changed zone word's address
 * (0: none), then the measurements, two a word: [mode][body], timer ticks. */
enum {ASP_STATE,ASP_FAULTS,ASP_BLOCKS,ASP_ERRORS,ASP_LIVE,ASP_CHANGED,ASP_TICKS,ASP_WORDS=ASP_TICKS+10};
/* ASP_STATE bits */
#define ASP_RAN 1u                     /* the boot measurements are complete */
#define ASP_TIMER 2u                   /* DTIM1 was running */
#define ASP_OPEN 4u                    /* RAMBAR left with SC clear */
#define ASP_HOOKED 8u                  /* one run in every block */
#define ASP_WRONG 16u                  /* a body gave another result from SRAM */
#endif
