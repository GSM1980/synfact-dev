/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bounded dry capture and oldest-first snapshot evacuation. Every full PCM
 * span uses the same fixed assembly copy; splits are at span boundaries only.
 */
#include "engine.h"
#define MASK (BR_CAPACITY-1u)
#ifdef BR_PORTABLE
void br_copy_block(br_s32 *out,const br_s32 *in)
{br_u32 i;for(i=0;i<64;i++)out[i]=in[i];}
void br_copy_frames(br_s32 *out,const br_s32 *in,br_u32 frames)
{br_u32 i;for(i=0;i<2u*frames;i++)out[i]=in[i];}
#endif
static br_u32 smaller(br_u32 a,br_u32 b){return a<b?a:b;}
void br_engine_init(struct br_engine *s,br_s32 *history,br_s32 *take)
{
    s->history=history;s->take=take;s->quarter=24000;s->command=0;
    s->applied=s->epoch=s->write=s->valid=s->base=s->maximum=s->copied=0;
    s->length=s->position=s->active=s->fade=0;
    s->last[0]=s->last[1]=s->from[0]=s->from[1]=0;
}
static void copy(br_s32 *out,const br_s32 *in,br_u32 frames)
{if(frames==BR_BLOCK)br_copy_block(out,in);else br_copy_frames(out,in,frames);}
static void edge(struct br_engine *s)
{s->from[0]=s->last[0];s->from[1]=s->last[1];s->fade=BR_FADE;}
/* A convex blend with no 64-bit library helper and no EMAC state traffic.
 * Discard at most seven low bits only during the 32-frame transition. Each
 * intermediate fits s32, including full-scale opposed inputs. Last frame is
 * the exact target. The hold-to-target ramp does not shorten the loop period. */
static void fade(struct br_engine *s,br_s32 *out,br_u32 frames)
{
    br_u32 i,n=smaller(frames,s->fade),left=s->fade,w;
    br_s32 a=s->from[0]>>6,b=s->from[1]>>6;
    for(i=0;i<n;i++,left--){
        w=BR_FADE+1u-left;
        if(w<BR_FADE){
            out[2*i]=(a*32+((out[2*i]>>6)-a)*(br_s32)w)*2;
            out[2*i+1]=(b*32+((out[2*i+1]>>6)-b)*(br_s32)w)*2;
        }
    }
    s->fade=left;
}
static void request(struct br_engine *s,br_u32 command)
{
    br_u32 selection=command&7u,quarter;
    s->applied=command;
    if(selection<1 || selection>4){if(s->active)edge(s);s->active=0;return;}
    if(!s->active || s->epoch!=(command&~7u)){
        quarter=s->quarter;
        if(!quarter || quarter>BR_CAPACITY)quarter=BR_CAPACITY;
        s->maximum=smaller(quarter,s->valid);
        s->base=(s->write-s->maximum)&MASK;s->copied=0;
        s->epoch=command&~7u;
    }
    if(!s->maximum){s->active=0;return;}
    quarter=s->quarter;
    if(!quarter || quarter>BR_CAPACITY)quarter=BR_CAPACITY;
    s->length=smaller(quarter>>(selection-1u),s->maximum);
    if(!s->length)s->length=1;
    s->position=0;s->active=1;edge(s);
}
static void evacuate(struct br_engine *s)
{
    br_u32 left=smaller(BR_BLOCK,s->maximum-s->copied),at,n;
    while(left){
        at=(s->base+s->copied)&MASK;n=smaller(left,BR_CAPACITY-at);
        copy(s->take+2*s->copied,s->history+2*at,n);
        s->copied+=n;left-=n;
    }
}
void br_engine_work(struct br_engine *s,br_s32 *out)
{
    br_u32 command=s->command,done=0,n,offset,at;
    const br_s32 *source;
    if(!s->history || !s->take)return;
    if(command!=s->applied)request(s,command);
    if(s->active && s->copied<s->maximum)evacuate(s);
    /* write always advances by a complete block; no per-sample wrap check. */
    br_copy_block(s->history+2*s->write,out);
    s->write=(s->write+BR_BLOCK)&MASK;
    if(s->valid<BR_CAPACITY)s->valid+=BR_BLOCK;
    if(!s->active){
        if(s->fade)fade(s,out,BR_BLOCK);
        s->last[0]=out[62];s->last[1]=out[63];return;
    }
    while(done<BR_BLOCK){
        offset=s->maximum-s->length+s->position;
        n=smaller(BR_BLOCK-done,s->length-s->position);
        if(offset<s->copied){
            source=s->take+2*offset;n=smaller(n,s->copied-offset);
        }else{
            at=(s->base+offset)&MASK;source=s->history+2*at;
            n=smaller(n,BR_CAPACITY-at);
        }
        copy(out+2*done,source,n);
        if(s->fade)fade(s,out+2*done,n);
        done+=n;s->position+=n;
        s->last[0]=out[2*done-2];s->last[1]=out[2*done-1];
        if(s->position==s->length){s->position=0;edge(s);}
    }
}
#ifdef BR_PORTABLE
void br_engine_process(struct br_engine *s,br_s32 *out){br_engine_work(s,out);}
#else
/* Offsets used by the fixed assembly capture entry. */
typedef char br_assembly_layout[
    __builtin_offsetof(struct br_engine,command)==12 &&
    __builtin_offsetof(struct br_engine,applied)==16 &&
    __builtin_offsetof(struct br_engine,write)==24 &&
    __builtin_offsetof(struct br_engine,valid)==28 &&
    __builtin_offsetof(struct br_engine,active)==52 &&
    __builtin_offsetof(struct br_engine,last)==56 &&
    __builtin_offsetof(struct br_engine,fade)==72?1:-1];
#endif
