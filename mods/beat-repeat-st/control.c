/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "engine.h"
int br_control_key(struct br_control *s,br_u32 key,br_u32 flags,
                   br_u32 eligible,br_u32 track_held,br_u32 bpm120)
{
    br_u32 k,bit,i,j,selection,old=s->command&7u;
    if(key==2 && !(flags&1u)){
        s->count=0;s->command&=~7u;return 0;
    }
    if(key<36 || key>39)return 0;
    k=key-36;bit=1u<<k;
    if(!(flags&1u)){
        if(!(s->swallowed&bit))return 0;
        s->swallowed&=~bit;
        for(i=0;i<s->count;i++)if(s->order[i]==k){
            for(j=i+1;j<s->count;j++)s->order[j-1]=s->order[j];
            s->count--;break;
        }
    }else{
        if(s->swallowed&bit)return 1;
        if(!eligible || !track_held || (flags&10u))return 0;
        s->swallowed|=bit;
        if(!s->count){
            if(bpm120<3600 || bpm120>36000)bpm120=14400;
            s->quarter=345600000u/bpm120;
            s->command=(s->command&~7u)+8u;
        }
        s->order[s->count++]=(unsigned char)k;
    }
    selection=s->count?(br_u32)s->order[s->count-1]+1u:0;
    if(selection!=old)s->command=(s->command&~7u)|selection;
    return 1;
}
