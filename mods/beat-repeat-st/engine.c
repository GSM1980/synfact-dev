/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bounded dry capture and oldest-first snapshot evacuation. Every full PCM
 * span uses the same fixed assembly copy; splits are at span boundaries only.
 */
#include "engine.h"
#define MASK (BR_CAPACITY-1u)
#define PHASE_BITS 9u
#define PHASE_MASK ((1u<<PHASE_BITS)-1u)
#define SPEED_ONE (1<<20)
#ifdef BR_PORTABLE
void br_copy_block(br_s32 *out,const br_s32 *in)
{br_u32 i;for(i=0;i<64;i++)out[i]=in[i];}
void br_copy_frames(br_s32 *out,const br_s32 *in,br_u32 frames)
{br_u32 i;for(i=0;i<2u*frames;i++)out[i]=in[i];}
#endif
static br_u32 smaller(br_u32 a,br_u32 b){return a<b?a:b;}
br_u32 br_default_settings(br_u32 effect)
{
    static const br_u32 defaults[]={
        BR_KNOBS(0,1,1,1),BR_KNOBS(1,2,0,1),
        BR_KNOBS(4,2,4,1),BR_KNOBS(3,2,2,0)
    };
    return defaults[effect-1];
}
void br_engine_init(struct br_engine *s,br_s32 *history,br_s32 *take)
{
    s->history=history;s->take=take;s->quarter=24000;s->command=0;
    s->applied=s->epoch=s->write=s->valid=s->base=s->maximum=s->copied=0;
    s->length=s->position=s->active=s->fade=0;
    s->last[0]=s->last[1]=s->from[0]=s->from[1]=0;
    s->slice_width=s->phase=0;s->speed=s->speed_change=0;
    s->settings=s->applied_settings=BR_DEFAULT_KNOBS;
    s->slices=s->reverse=s->crush_mask=s->hold_mask=0;
    s->order=s->flip=s->duty=s->tail_shift=0;s->speed_start=0;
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
static void configure(struct br_engine *s,br_u32 mode,br_u32 quarter,
                      br_u32 settings,int restart)
{
    if(settings==BR_DEFAULT_KNOBS)settings=br_default_settings(mode);
    br_u32 a=br_knob(settings,0),b=br_knob(settings,1);
    br_u32 c=br_knob(settings,2),d=br_knob(settings,3);
    br_u32 length=smaller(quarter>>(mode==BR_CRUSH_GATE?2:a),s->maximum);
    if(!length)length=1;
    if(mode==BR_SCATTER){
        s->slices=2u<<b;s->order=c;s->flip=d;
        s->slice_width=length/s->slices;
    }else if(mode==BR_CRUSH_GATE){
        s->crush_mask=~0u<<(28-2*a);s->hold_mask=~((1u<<b)-1);
        s->slices=smaller(d+1,length);s->duty=c+2;
        s->slice_width=length/s->slices;
    }else if(mode==BR_BRAKE){
        static const br_u32 dust[]={~0u,0xffff0000u,0xfff00000u,0xff000000u};
        s->speed_start=(SPEED_ONE/4)*(br_s32)(b+2);
        s->speed_change=-s->speed_start/(br_s32)length;
        s->crush_mask=dust[c];s->tail_shift=4+d;s->reverse=0;
    }else{
        br_s32 rate=(SPEED_ONE/4)*(br_s32)(b+2);
        br_s32 ramp=(rate/4)*(br_s32)c;
        s->speed_start=rate-ramp;
        s->speed_change=(2*ramp)/(br_s32)length;
        if(restart || length!=s->length || d!=s->order)s->reverse=d!=2;
        s->order=d;
    }
    if(restart || length!=s->length){
        s->position=s->phase=0;
        s->length=length;
    }
    if(mode==BR_BRAKE || mode==BR_SPINBACK)
        s->speed=s->speed_start+s->speed_change*(br_s32)s->position;
    edge(s);
}

static void request(struct br_engine *s,br_u32 command,br_u32 settings)
{
    br_u32 selection=command&BR_MODE_MASK,quarter=s->quarter;
    int restart=command!=s->applied;
    s->applied=command;
    s->applied_settings=settings;
    if(selection<BR_SCATTER || selection>BR_SPINBACK){if(s->active)edge(s);s->active=0;return;}
    if(!quarter || quarter>BR_CAPACITY)quarter=BR_CAPACITY;
    if(!s->active || s->epoch!=(command&BR_EPOCH_MASK)){
        s->maximum=smaller(quarter,s->valid);
        s->base=(s->write-s->maximum)&MASK;s->copied=0;
        s->epoch=command&BR_EPOCH_MASK;
        restart=1;
    }
    if(!s->maximum){
        if(s->active)edge(s);
        s->active=0;
        s->applied=command&BR_EPOCH_MASK; /* Retry after live history fills. */
        return;
    }
    configure(s,selection,quarter,settings,restart);
    s->active=1;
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
static const br_s32 *sample(const struct br_engine *s,br_u32 offset)
{
    return offset<s->copied?s->take+2*offset:s->history+2*((s->base+offset)&MASK);
}

/* The last slice carries the division remainder and stays in place. */
static void scatter(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 slice)
{
    br_u32 width=s->slice_width,tail=s->slices-1,mapped=slice;
    br_u32 part=s->position-slice*width,span=slice==tail?s->length-tail*width:width;
    br_u32 offset=s->maximum-s->length;
    if(s->order==1 && slice && slice<tail)mapped=((slice-1)^1u)+1;
    if(s->order==2 && slice<tail)mapped=slice+1==tail?0:slice+1;
    offset+=mapped*width;
    if(s->flip==3 || (s->flip==2 && (slice&1u)) ||
       (s->flip==1 && slice==(s->slices==2?0:2))){
        offset+=span-1-part;
        for(br_u32 i=0;i<frames;i++){
            const br_s32 *in=sample(s,offset-i);
            out[2*i]=in[0];out[2*i+1]=in[1];
        }
        return;
    }
    offset+=part;
    while(frames){
        br_u32 contiguous=offset<s->copied?s->copied-offset:BR_CAPACITY-((s->base+offset)&MASK);
        br_u32 count=smaller(frames,contiguous);
        copy(out,sample(s,offset),count);
        offset+=count;out+=2*count;frames-=count;
    }
}

static void crush_gate(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 slice)
{
    br_u32 start=slice*s->slice_width,offset=s->maximum-s->length;
    br_u32 span=slice==s->slices-1?s->length-start:s->slice_width;
    br_u32 on=(span*s->duty+7)>>3;
    for(br_u32 i=0;i<frames;i++){
        br_u32 pos=s->position+i,part=pos-start;
        br_s32 left=0,right=0;
        if(part<on){
            const br_s32 *in=sample(s,offset+(pos&s->hold_mask));
            /* Short envelope at each gate edge. */
            br_u32 gain=smaller(16,smaller(part+1,on-part));
            left=((br_s32)((br_u32)in[0]&s->crush_mask)>>4)*(br_s32)gain;
            right=((br_s32)((br_u32)in[1]&s->crush_mask)>>4)*(br_s32)gain;
        }
        out[2*i]=left;out[2*i+1]=right;
    }
}

static br_s32 interpolate(br_s32 a,br_s32 b,br_u32 fraction)
{
    /* Two 22-bit samples and nine fractional bits fit the signed product. */
    br_s32 low=a>>10,high=b>>10;
    br_s32 value=low+(((high-low)*(br_s32)fraction)>>PHASE_BITS);
    return (br_s32)((br_u32)value<<10);
}

static void varispeed(struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 mode)
{
    br_u32 reverse=s->reverse;
    br_u32 first=reverse?s->maximum-1:s->maximum-s->length;
    br_u32 direction=reverse?~0u:1u,phase=s->phase,limit=s->length-1;
    br_s32 speed=s->speed;
    for(br_u32 i=0;i<frames;i++){
        br_u32 index=smaller(phase>>PHASE_BITS,limit);
        br_u32 offset=first+index*direction;
        const br_s32 *a=sample(s,offset),*b=sample(s,offset+(index<limit?direction:0));
        out[2*i]=interpolate(a[0],b[0],phase&PHASE_MASK);
        out[2*i+1]=interpolate(a[1],b[1],phase&PHASE_MASK);
        phase+=(br_u32)speed>>(20-PHASE_BITS);
        speed+=s->speed_change;
    }
    s->phase=phase;s->speed=speed;
    if(mode!=BR_BRAKE)return;
    if(s->crush_mask!=~0u)
        for(br_u32 i=0;i<2*frames;i++)out[i]=(br_s32)((br_u32)out[i]&s->crush_mask);
    br_u32 tail=1u<<s->tail_shift;
    if(s->length-s->position<frames+tail){
        /* Fade to zero as the stopped tape would otherwise hold a DC sample. */
        for(br_u32 i=0;i<frames;i++){
            br_u32 gain=s->length-1-s->position-i;
            if(gain<tail){
                out[2*i]=(out[2*i]>>s->tail_shift)*(br_s32)gain;
                out[2*i+1]=(out[2*i+1]>>s->tail_shift)*(br_s32)gain;
            }
        }
    }
}

static void replay(struct br_engine *s,br_s32 *out)
{
    static const br_s32 silence[2*BR_BLOCK]={0};
    br_u32 mode=s->applied&BR_MODE_MASK,done=0;
    while(done<BR_BLOCK){
        br_u32 end=s->length,slice=s->slices-1,n=BR_BLOCK-done;
        if(mode==BR_BRAKE && s->position==s->length)copy(out+2*done,silence,n);
        else{
            if((mode==BR_SCATTER || mode==BR_CRUSH_GATE) &&
               s->position<slice*s->slice_width){
                slice=s->position/s->slice_width;
                end=(slice+1)*s->slice_width;
            }
            n=smaller(n,end-s->position);
            if(mode==BR_SCATTER)scatter(s,out+2*done,n,slice);
            else if(mode==BR_CRUSH_GATE)crush_gate(s,out+2*done,n,slice);
            else varispeed(s,out+2*done,n,mode);
            s->position+=n;
        }
        if(s->fade)fade(s,out+2*done,n);
        done+=n;
        /* Entry, slice switches and release all start from processed PCM. */
        s->last[0]=out[2*done-2];s->last[1]=out[2*done-1];
        if(mode!=BR_BRAKE && s->position==end){
            if(end==s->length){
                s->position=s->phase=0;s->speed=s->speed_start;
                if(mode==BR_SPINBACK && s->order==1)s->reverse^=1;
                edge(s);
            }else if(mode==BR_SCATTER)edge(s);
        }
    }
}

void br_engine_replay(struct br_engine *s,br_s32 *out)
{
    br_u32 command=s->command,settings=s->settings;
    if(command!=s->applied || settings!=s->applied_settings)request(s,command,settings);
    replay(s,out);
}

void br_engine_work(struct br_engine *s,br_s32 *out)
{
    br_u32 command=s->command,settings=s->settings;
    if(!s->history || !s->take)return;
    if(command!=s->applied || settings!=s->applied_settings)request(s,command,settings);
    if(s->active && s->copied<s->maximum)evacuate(s);
    /* write always advances by a complete block; no per-sample wrap check. */
    br_copy_block(s->history+2*s->write,out);
    s->write=(s->write+BR_BLOCK)&MASK;
    if(s->valid<BR_CAPACITY)s->valid+=BR_BLOCK;
    if(s->active){
        replay(s,out);
        return;
    }
    if(s->fade)fade(s,out,BR_BLOCK);
    s->last[0]=out[62];s->last[1]=out[63];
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
