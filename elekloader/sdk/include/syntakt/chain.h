/* SPDX-License-Identifier: GPL-2.0-or-later
 * The digital tracks' stock drive and multimode, lighter (mods/chain-fast-st).
 * AUDIO side. Other mods reference these weak: a bank without that module has
 * none of them. */
#ifndef ELEKLOADER_ST_CHAIN_H
#define ELEKLOADER_ST_CHAIN_H
typedef void st_chain_drive_fn(int *buffers,unsigned char *rows);
typedef void st_chain_multimode_fn(unsigned char *row,int *buffer,int x,unsigned int t,unsigned int trig,int word);
/* 4000112c on eight buffers: the same words. */
extern st_chain_drive_fn st_chain_drive;
/* 400019d6 on one track: the same words. A null buffer, or a track number of 8
 * or more (the notices of <syntakt/stereo.h>'s engine to the next entry), does
 * nothing. A module that takes the chain directory's word 3 while it holds the
 * native passes its stock types on to this one instead. */
extern st_chain_multimode_fn st_chain_multimode;
/* The native multimode's first part (400019d6..40001ea3, the block's targets),
 * copied on the unit when st_chain_ready. It ends by jumping to st_chain_tail
 * with the native frame on the stack: write that word before every call. */
extern unsigned short st_chain_first[];
extern unsigned int st_chain_tail,st_chain_ready;
/* A track whose row and cutoff word have not moved since its last block: runs
 * the multimode on buffer, and on other (R of a stereo track, with its own
 * filter memory m, two words, and second, one word) when it is not null, and
 * returns 1. 0: nothing was done, the block needs the whole routine. */
extern unsigned int st_chain_steady(const unsigned char *row,int *buffer,int x,unsigned int t,unsigned int trig,
                                    int *other,int *m,int *second);
/* Code that runs the multimode on a track by itself (its first part and the
 * whole second one, as samplers-st's stereo engine) must say so after every
 * such block, with the type the track had before it; otherwise a later still
 * block would run with that code's coefficients. */
extern void st_chain_ran(const unsigned char *row,int x,unsigned int t,unsigned int old);
#endif
