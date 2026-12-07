/* SPDX-License-Identifier: GPL-3.0-only
 * SY MnM 0.9.0: ENS's voice loop in assembly (mono2k/ens-voice.s) against the
 * C loop it replaces (DM_ENS_C), on analog-emu's ColdFire: PCM and phases. */
#include <stdint.h>
#include "mono2k/voice.h"
void portable_ens_mono(struct dm_ens_voice *,const uint16_t *,int32_t,int16_t *);
static struct dm_ens_voice a[4],b[4];
static uint32_t seed;
static uint32_t next(void){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
unsigned check_ens(unsigned blocks,unsigned initial)
{
    seed=initial;
    for(unsigned v=0;v<4;v++){dm_ens_init(a+v);dm_ens_init(b+v);}
    for(unsigned i=0;i<blocks;i++)for(unsigned v=0;v<4;v++){
        uint16_t p[7];int16_t x[32],y[32];
        for(unsigned k=0;k<7;k++)p[k]=(uint16_t)(next()%0x7f01);
        if(i%3==0)p[next()%3]=(uint16_t)((61+next()%3)<<8);    /* a voice OFF */
        int32_t pitch=(int32_t)(next()%(128*64));
        if(i%11==0){dm_ens_trig(a+v);dm_ens_trig(b+v);}
        dm_ens_mono(a+v,p,pitch,x);portable_ens_mono(b+v,p,pitch,y);
        for(unsigned j=0;j<32;j++)if(x[j]!=y[j])return 0x10000+i*4+v;
        for(unsigned j=0;j<4;j++)if(a[v].ph[j]!=b[v].ph[j])return 0x20000+i*4+v;
    }
    return 0;
}
