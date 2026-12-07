/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "engine.h"

void br_control_init(struct br_control *s)
{
    s->command=s->swallowed=0;
    s->quarter=24000;
    for(br_u32 i=0;i<4;i++){
        s->settings[i]=br_default_settings(i+1);
        s->remainder[i]=0;
    }
}

br_u32 br_control_limit(br_u32 mode,br_u32 knob)
{
    static const unsigned char limits[4][4]={
        {4,2,2,3},{4,4,3,3},{10,4,6,3},{4,2,3,2}
    };
    return limits[mode-1][knob];
}

int br_control_turn(struct br_control *s,br_u32 knob,br_s32 delta)
{
    const br_s32 counts_per_step=16;
    br_u32 mode=s->command&BR_MODE_MASK;
    if(!mode || knob>=4 || !delta)return 0;
    br_u32 *settings=&s->settings[mode-1];
    br_s32 old=(br_s32)br_knob(*settings,knob),limit=(br_s32)br_control_limit(mode,knob);
    br_s32 pending=s->remainder[knob];
    if((delta<0 && pending>0) || (delta>0 && pending<0))pending=0;
    if(delta>(limit-old)*counts_per_step)delta=(limit-old)*counts_per_step;
    if(delta < -old*counts_per_step)delta=-old*counts_per_step;
    br_s32 counts=pending+delta,step=counts/counts_per_step,new_value=old+step;
    s->remainder[knob]=counts%counts_per_step;
    if(step && (new_value==0 || new_value==limit))s->remainder[knob]=0;
    if(!step)return 0;
    *settings=(*settings&~(255u<<(8*knob)))|((br_u32)new_value<<(8*knob));
    return 1;
}

int br_control_key(struct br_control *s,br_u32 key,br_u32 flags,
                   br_u32 eligible,br_u32 track_held,br_u32 bpm120)
{
    br_u32 mode=s->command&BR_MODE_MASK,bit;
    const br_u32 no=13,first_trig=36;
    if(key==no)bit=16;
    else if(key>=first_trig && key<first_trig+4)bit=1u<<(key-first_trig);
    else return 0;
    if(!(flags&1u)){
        if(!(s->swallowed&bit))return 0;
        s->swallowed&=~bit;
        return 1;
    }
    if(s->swallowed&bit)return 1;
    if(flags&8u)return 0;
    if(key==no){
        if(!mode)return 0;
        s->command&=BR_EPOCH_MASK;
    }else{
        if(!eligible || !track_held || (flags&2u))return 0;
        if(!mode){
            if(bpm120<3600 || bpm120>36000)bpm120=14400;
            s->quarter=345600000u/bpm120;
            s->command=(s->command&BR_EPOCH_MASK)+16u;
        }
        /* Selecting the same effect restarts it on the current frozen take. */
        s->command=((s->command^BR_RETRIGGER)&~BR_MODE_MASK)|(key-first_trig+1);
        for(br_u32 i=0;i<4;i++)s->remainder[i]=0;
    }
    s->swallowed|=bit;
    return 1;
}
