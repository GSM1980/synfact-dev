| SPDX-License-Identifier: GPL-2.0-or-later
| Production Chorus uses the hardware mixer's native sample rate.
        .equ CHORUS_NATIVE_48,1
        .if CHORUS_NATIVE_48
        .equ CHORUS_RATE,48000
        .equ CHORUS_BLOCK,32
        .equ CHORUS_BLOCK_SHIFT,5
        .equ RING_SIZE,512
        .equ RING_MIRROR,64
        .else
        .equ CHORUS_RATE,24000
        .equ CHORUS_BLOCK,16
        .equ CHORUS_BLOCK_SHIFT,4
        .equ RING_SIZE,256
        .equ RING_MIRROR,48
        .endif
        .equ RING_WORDS,RING_SIZE+RING_MIRROR
