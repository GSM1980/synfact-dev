/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP WAVETBL's AUDIO glue (mods/wavetable-st/audio.c) on the host, with only
 * the firmware boundaries substituted (WT_STOCK_BOUNDARIES); the engine is the
 * real one (engine.c). Built and run by tests/test_wavetable_st.py.
 * A.POS (control 6) is Sound word 0x1a, row word 0x28: the native chain reads
 * it after the render as the drive's dry/wet mix. For each block's row, as the
 * AUDIO IRQ copies it from MAIN's frame, the update must
 * - give osc 1 the A.POS it found,
 * - hand the stock update the row as found, word 0x1a included,
 * - leave 0 in word 0x1a and every other row word as found.
 */
#include <stdio.h>
#include <string.h>
/* The firmware's 32-bit addresses in machines.h and audio.c warn on a 64-bit host. */
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#define WT_STOCK_BOUNDARIES 1
static unsigned char host_voices[8*0x708] __attribute__((aligned(16)));
static unsigned short host_ext[24];   /* st_machine_extended returns 24 words */
static unsigned short host_native[71];
static unsigned host_native_calls;
static void host_native_update(unsigned pitch,void *voice,const void *words)
{(void)pitch;(void)voice;memcpy(host_native,words,sizeof host_native);host_native_calls++;}
#define WT_TRACK_BASE ((unsigned)(size_t)host_voices)
#define WT_EXTENDED(params) ((void)(params),(const unsigned short *)host_ext)
#define WT_SAMPLE(slot) ((void)(slot),(const struct st_pool_sample *)0)
#define WT_WAVES(slot) ((void)(slot),0u)
#define WT_CHANNELS(slot) ((void)(slot),1u)
#define WT_NATIVE_UPDATE(p,v,n) host_native_update(p,v,n)
#define WT_DECLICK(v) ((void)(v))
#define WT_GAIN(a,v) ((void)(a),(void)(v))
#define WT_MIX(a,b,o,l,v) ((void)(a),(void)(b),(void)(o),(void)(l),(void)(v))
#define WT_AMP_IDLE(t) ((void)(t),0)
#define WT_CURSOR(t,p,f,at,on) ((void)(t),(void)(p),(void)(f),(void)(at),(void)(on))
#include "../mods/wavetable-st/audio.c"
static int failures;
#define CHECK(c,...) do{if(!(c)){failures++;printf("FAIL %s:%d: ",__FILE__,__LINE__);printf(__VA_ARGS__);printf("\n");}}while(0)
static unsigned short row[72],frame[72];
/* One block: the row is a fresh copy of MAIN's frame, then the scheduler runs the update. */
static void block(unsigned apos)
{
    unsigned k;
    for(k=0;k<72;k++)frame[k]=(unsigned short)(0x4000u+k);
    frame[0x1a]=(unsigned short)apos;
    memcpy(row,frame,sizeof row);
    wt_update(60u<<16,host_voices,row);
}
int main(void)
{
    /* A.POS' default, its top, a low value, the default again; each block's row
     * is new, as the IRQ copies it, so the update finds the user's value each time. */
    static const unsigned apos[]={0x4000,0x7f00,0x0100,0x4000};
    unsigned i,k;
    for(i=0;i<4;i++){
        block(apos[i]);
        CHECK(row[0x1a]==0,"A.POS %04x: row word 1a left at %04x",apos[i],row[0x1a]);
        for(k=0;k<72;k++)CHECK(k==0x1a || row[k]==frame[k],"A.POS %04x: row word %02x changed to %04x",apos[i],k,row[k]);
        CHECK(wt_tracks[0].in[0].apos==apos[i],"osc 1 took %04x for A.POS %04x",wt_tracks[0].in[0].apos,apos[i]);
        CHECK(host_native[0x1a]==apos[i],"stock update got word 1a %04x for A.POS %04x",host_native[0x1a],apos[i]);
    }
    CHECK(host_native_calls==4,"stock update called %u times",host_native_calls);
    if(failures){printf("%d failures\n",failures);return 1;}
    printf("ok: row word 1a left at 0, other words as found; osc 1 and the stock update got A.POS, 4 blocks\n");
    return 0;
}
