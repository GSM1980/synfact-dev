/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's AUDIO glue (mods/acid-st/audio.c) with the engine, on OS 1.42's
 * own AUDIO routines, for tests/test_acid_legato_emu.py: one track's block as
 * the AUDIO IRQ runs it (40000934): the row from MAIN's frame, the
 * scheduler's trig words, the machine's update and render (macsr A0h, as
 * 4000433c sets), then the stock AMP stage (4000168e, macsr 20h, as
 * 400044d2 leaves it). The native sampler update and the extended values
 * are left out (no-ops): the test is about the trig, the AMP and the gain.
 */
#define ACID_STOCK_BOUNDARIES 1
#define ACID_TRACK_BASE 0x80000000u
#define ACID_EXTENDED(p) ((const unsigned short *)0)
#define ACID_NATIVE_UPDATE(p,v,n) ((void)(p),(void)(v),(void)(n))
#define ACID_DECLICK(v) ((void (*)(void *))0x40003d42u)(v)
#define ACID_GAIN(a,v) ((void (*)(void *,void *))0x400045a0u)(a,v)
#define ACID_MIX(a,b,o,l,v) ((void (*)(void *,void *,void *,void *,void *))0x400049f4u)(a,b,o,l,v)
#define ACID_AMP_IDLE(t) (((const volatile unsigned *)0x800049e0u)[3*(t)]==0 && ((const volatile unsigned *)0x800049e0u)[3*(t)+2]==0)
#include "../mods/acid-st/audio.c"

#define TRACK 2u
#define ROWS 0x80003c40u
#define BUFFERS 0x80003840u
#define ROW(t) ((unsigned short *)(ROWS+142u*(t)))
#define VOICE(t) ((unsigned *)(ACID_TRACK_BASE+0x708u*(t)))
#define AMP ((void (*)(void *,void *,unsigned,unsigned,unsigned))0x4000168eu)

/* The test writes these before each block. */
unsigned leg_trig, leg_slide, leg_aenr = 0x0100u, leg_pitch = 48u << 16;
unsigned char leg_amp[26];                  /* row bytes 6Ah.. (the AMP page) */
/* And reads these after it. */
unsigned leg_aenr_seen, leg_legato, leg_amp_state[3];
int leg_out[32];

static void macsr(unsigned value){__asm__ volatile("movel %0,%%macsr"::"d"(value));}

void leg_block(void)
{
    unsigned short *row = ROW(TRACK);
    unsigned *v = VOICE(TRACK), i;
    unsigned char *amp = (unsigned char *)row + 0x6a;
    for(i = 0; i < sizeof leg_amp; i++)amp[i] = leg_amp[i];
    row[0x41] = (unsigned short)leg_aenr;             /* 400009d0: from MAIN's frame */
    row[0x0e + 0x12] = 0x4000; row[0x0e + 0x13] = 0x2000;  /* CUT, RES */
    row[0x0e + 0x14] = 0x4000; row[0x0e + 0x15] = 0x4000;  /* ENV, DEC */
    row[0x0e + 0x16] = 0x4000; row[0x0e + 0x17] = 0x5e00;  /* ACC, SLD */
    row[0x0e + 0x19] = leg_slide ? 0x0100 : 0;             /* SLDE */
    row[0x0e + 0x1a] = 0;                                  /* ACNT */
    v[0x34 / 4] = leg_trig;                                /* 40004324 */
    macsr(0xa0);
    acid_update(leg_pitch, v, row + 0x0e);
    leg_aenr_seen = row[0x41];
    leg_legato = acid_tracks[TRACK].legato;
    acid_render((void *)(BUFFERS + 128u * TRACK), v);
    macsr(0x20);
    AMP((void *)BUFFERS, (void *)ROWS, leg_trig << TRACK, 0, 0);
    for(i = 0; i < 32; i++)leg_out[i] = ((int *)(BUFFERS + 128u * TRACK))[i];
    for(i = 0; i < 3; i++)leg_amp_state[i] = ((unsigned *)0x800049e0u)[3 * TRACK + i];
    v[0x38 / 4] = v[0x34 / 4];                             /* after the render */
}
/* The stock voice reset the AUDIO boot runs for each voice (40000ff0..). */
void leg_init(void)
{
    VOICE(TRACK)[0x56c / 4] = 0x80008a60u + 48u * TRACK;   /* as the boot sets it first */
    ((void (*)(void *))0x40003ee0u)(VOICE(TRACK));
}
