/* SPDX-License-Identifier: GPL-2.0-or-later
 * Source-owned adapter for the generic 28-control MAIN/AUDIO transport.
 * Words: 0..15 = parameters 8..23 (fm_ext; parameter 23 is RATIO OFFSET C),
 * 16 = hidden placeholder, 17..19 = ratio offsets A/B1/B2. */
#include <syntakt/machines.h>
#include <syntakt/audio-hot.h>
extern unsigned short fm_ext[],FM_OFFSETS[];
#ifndef FM_EXTENDED
#define FM_EXTENDED st_machine_extended
#endif
typedef st_u32 __attribute__((may_alias,aligned(2))) pair;     /* two words at a time */
ST_AUDIO_HOT(42,fm_receive_controls)
st_u32 fm_receive_controls(st_u32 track,const void *params)
{
    const unsigned short *p=FM_EXTENDED(params);st_u32 i,changed=0,v;
    const pair *from=(const pair *)p;pair *to;
    if(track>=8 || !p)return 0;
    to=(pair *)(fm_ext+16*track);
    for(i=8;i;i--,to++){v=*from++;if(*to!=v){*to=v;changed=1;}}
    to=(pair *)(FM_OFFSETS+4*track);
    v=((st_u32)p[15]<<16|p[17])&0x7ffe7ffeu;if(to[0]!=v){to[0]=v;changed=1;}
    v=*(const pair *)(p+18)&0x7ffe7ffeu;if(to[1]!=v){to[1]=v;changed=1;}
    return changed;
}
