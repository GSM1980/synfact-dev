/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <syntakt/pitch.h>
#include "smz.h"
#include "cold.h"

typedef unsigned int u32;
extern const int *core_note_pitch_bias;
extern unsigned char core_pitch_owners[ST_PITCH_TRACKS];

volatile u32 core_pitch_active;
static st_pitch_callback *callbacks;
static u32 registered, requested, count, capacity, binding;
_Static_assert(CORE_SMZ_MODULES<=32, "pitch token width");

void core_pitch_begin(u32 *storage,u32 slots)
{
    core_pitch_active=0;
    callbacks=(st_pitch_callback *)storage;
    capacity=slots;
    registered=requested=count=0;
    binding=1;
}

u32 core_pitch_finish(u32 accepted)
{
    binding=0;
    if(!accepted)registered=0;
    return accepted?requested:0;
}

static u32 subscribe(st_pitch_callback callback)
{
    u32 i,token;
    if(!binding || !callback)return 0;
    for(i=0;i<count;i++)if(callbacks[i]==callback)return 1u<<i;
    if(count==capacity)return 0;
    token=1u<<count;
    callbacks[count++]=callback;
    registered|=token;
    return token;
}

static void enable(u32 token,u32 enabled)
{
    if(!token || (token&(token-1)) || !(registered&token))return;
    if(binding){
        requested=enabled?requested|token:requested&~token;
    }else{
#ifdef __mcoldfire__
        unsigned short sr;
        __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr":"=d"(sr)::"memory");
#endif
        u32 active=core_pitch_active;
        core_pitch_active=enabled?active|token:active&~token;
#ifdef __mcoldfire__
        __asm__ volatile("move.w %0,%%sr"::"d"(sr):"memory");
#endif
    }
}

const struct st_pitch_api core_pitch_api={subscribe,enable,core_pitch_owners};

CORE_HOT void core_pitch_apply(int *pitch,u32 active)
{
    const int *detune=core_note_pitch_bias;
    u32 i=0;
    while(active){
        if(active&1u)callbacks[i](pitch,core_pitch_owners,detune);
        active>>=1;
        i++;
    }
}
