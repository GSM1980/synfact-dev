/* SPDX-License-Identifier: GPL-2.0-or-later
 * BASE/WDTH's Q, MAIN side: a module parameter on the digital FLTR 2 page's
 * empty knob, right of WDTH. Its value is the Sound's word 0, the "None" slot:
 * no digital machine uses it, and Kits, Sounds, copies, undo and parameter
 * locks already carry it (the native lane 0). The OS adds the modulation of an
 * LFO routed to None to the working word 0, so the value sent to AUDIO is the
 * stored one (the mirror, locks included) and Q is no modulation destination.
 * It travels in the row's TYPE word, whose low byte AUDIO never reads. */
#include <syntakt/modules.h>
#include <syntakt/native.h>
#include <syntakt/host.h>
#include "filter.h"
typedef st_u32 u32;
typedef unsigned char u8;
typedef unsigned short u16;
#define KNOB (*(volatile u32 *)0x41ba05a0u)            /* layout 11, FLTR2, knob G */
#define KNOB_LEFT (*(volatile const u32 *)0x41ba059cu)  /* F: WDTH, 71 */
#define MIRROR(t) (*(volatile const u8 *)(0x800021ccu+(t)*0x8eu))  /* word 0's high byte, 0..127 */
#define LIKE_RESO 60u                                  /* its text and encoder steps */
#define FILTER_GROUP 0x2fu
extern void filter_q_dial(void *,int,int,int);
static const struct st_machine_host_api *host;
const char filter_q_name[]="RESO";                        /* sites.s draws it too */

/* Host API 13 provider (host.h lists the queries). Storing is native: the
 * Sound setter finds the slot (7) and the range (13). */
static int query(u32 q,u32 *a,void *out,u32 *value)
{
    u32 id;
    if(q==6){if(a[0]!=FILTER_Q_UI)return 0;*value=FILTER_Q_ID;return 1;}
    if(q>=24 && q!=30 && q!=31)return 0;
    id=q==18 || q==20 || q==30?a[1]:a[0];
    if(id!=FILTER_Q_ID)return 0;
    switch(q){
    case 7:*value=FILTER_Q_SLOT;return 1;
    case 8:*value=FILTER_GROUP;return 1;
    case 14:*value=~0u;return 1;                       /* no machine's control, as RESO */
    case 9:*value=FILTER_Q_UI;return 1;
    case 13:{u32 *r=out;r[0]=0;r[1]=0x7f00u;r[2]=0;*value=(u32)r;return 1;}
    case 16:case 17:case 23:a[0]=LIKE_RESO;return 0;
    case 18:*value=(u32)filter_q_name;return 1;
    case 20:*value=(u32)"Base/Width Reso";return 1;
    case 19:case 21:*value=0;return 1;
    case 30:filter_q_dial((void *)a[5],(int)a[2],(int)a[6],(int)a[7]);return 1;
    case 31:return 1;
    }
    return 0;
}
/* The block about to go to AUDIO (MAIN IRQ). TYPE is smoothed like any other
 * word, so its low byte is not always 0: written every block. A POLY voice
 * plays its owner's Sound. */
int filter_native(u32 op,const u32 *args,u32 *result)
{
    const u8 *owners;u8 *row;u32 t,o;
    (void)result;
    if(op!=ST_NATIVE_PUBLISH)return 0;
    owners=(const u8 *)host->native_query(ST_NATIVE_OWNERS,0);
    row=(u8 *)args[0]+83;                              /* 1c + 2 * 27, the low byte */
    for(t=0;t<8;t++,row+=0x8e){
        o=owners?owners[t]:t;
        *row=MIRROR(o<t?o:t);
    }
    return 0;
}
u32 filter_q_ready(void){return !KNOB && KNOB_LEFT==71u;}
void filter_q_install(const struct st_machine_host_api *h)
{
    host=h;
    h->parameter_provider(query);
    h->native_interest((void (*)(void))filter_native,1u<<ST_NATIVE_PUBLISH);
    KNOB=FILTER_Q_ID;
}
