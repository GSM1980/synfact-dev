/* SPDX-License-Identifier: GPL-2.0-or-later
 * The stock chain's call of its overdrive, in the AUDIO CPU's IRQ:
 * 40000a46 jsr 4000112c. Only the operand is written, from the AUDIO
 * initializer (before audio starts), and only when both are the stock's.
 * In a file of its own: another stage in the drive's place would want it, and
 * it could then become a word of the core's chain directory (the core's AUDIO
 * window has no room for one today). */
#include <syntakt/chain.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;
#ifndef DRIVE_CALL
#define DRIVE_CALL ((volatile u16 *)0x40000a46u)
#endif
#define DRIVE_NATIVE 0x4000112cu
void chain_drive_install(st_chain_drive_fn *routine)
{
    if(DRIVE_CALL[0]!=0x4eb9u || DRIVE_CALL[1]!=DRIVE_NATIVE>>16 || DRIVE_CALL[2]!=(DRIVE_NATIVE&0xffffu))return;
    *(volatile u32 *)(DRIVE_CALL+1)=(u32)routine;
    /* the data cache's line to memory, the instruction cache's dropped */
    __asm__ volatile("cpushl %%bc,(%0)\n\tnop"::"a"((u32)DRIVE_CALL&~15u):"memory");
}
