/* SPDX-License-Identifier: GPL-2.0-or-later
 * Actual ENS adapter; native services expose stateful ramp boundaries.
 * SY MnM 0.9.0 is mono: ENS's chorus is hidden and off (CHRL/CHRW read as 0),
 * so even with both at 127 the voice renders ens.inc's output with CHRL 0, one
 * gain ramp and one mix a block, and never takes the shared stereo service.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static unsigned voices[8][0x708/4],stage;
static unsigned short extended[24]={4<<8};
static void update(unsigned pitch,void *v,const void *p){(void)pitch;(void)v;(void)p;}
static void declick(void *v){(void)v;assert(!stage);stage=1;}
static void gain(void *a,void *voice){(void)a;(void)voice;assert(stage==1);stage=2;}
static void mix(void *a,void *b,void *o,void *l,void *voice){
    (void)b;(void)l;(void)voice;assert(stage==2);memcpy(o,a,128);stage=0;
}
#define DM_STOCK_BOUNDARIES
#define DM_TRACK_BASE ((uintptr_t)voices)
#define DM_EXTENDED(p) ((void)(p),extended)
#define DM_NATIVE_UPDATE update
#define DM_DECLICK declick
#define DM_GAIN gain
#define DM_MIX mix
#include "../mods/digimono-st/audio.c"
int main(void){
    const unsigned slots[8]={0x12,0x13,0x14,0x15,0x16,0x17,0x1a,0x19};
    unsigned short p[71]={0},knobs[8]={64,96,72,40,100,40,127,127};
    uint16_t q[7];int out[32]={0};int16_t l[32],r[32];struct dm_ens_voice ref;
    for(unsigned i=0;i<8;i++)p[slots[i]]=knobs[i]<<8;
    for(unsigned i=0;i<7;i++)q[i]=p[slots[i+1]];
    q[5]=q[6]=0;                       /* CHRL and CHRW as ENS reads them */
    dm_ens_init(&ref);
    for(unsigned b=0;b<256;b++){
        voices[0][0x38/4]=b==0 || b==128;
        if(voices[0][0x38/4])dm_ens_trig(&ref);
        dm_update(60<<16,voices[0],p);
        assert(p[0x1a]==0);p[0x1a]=(unsigned short)(knobs[6]<<8);  /* the drive's mix kept dry; the stock IRQ copies it again */
        assert(dm_tracks[0].m2p[5]==0 && dm_tracks[0].m2p[6]==0);
        dm_render(out,voices[0]);assert(stage==0);
        /* the chorus model with CHRL 0: both channels are the dry mid */
        dm_ens_render(&ref,q,60*64,l,r);
        for(unsigned i=0;i<32;i++)assert(l[i]==r[i] && out[i]==l[i]*65536);
    }
    puts("PASS: ENS mono (chorus off), CHRL/CHRW read as 0, one native gain/mix a block");
}
