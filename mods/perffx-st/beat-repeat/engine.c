/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bounded dry capture and oldest-first snapshot evacuation. Every full PCM
 * span uses the same fixed assembly copy; splits are at span boundaries only.
 */
#include "engine.h"
#define PHASE_BITS 9u
#define PHASE_MASK ((1u<<PHASE_BITS)-1u)
#define SPEED_ONE (1<<20)
#define SPEED_PHASE_SHIFT (20u-PHASE_BITS)
#ifdef BR_PORTABLE
void br_copy_block(br_s32 *out,const br_s32 *in)
{br_u32 i;for(i=0;i<64;i++)out[i]=in[i];}
void br_copy_frames(br_s32 *out,const br_s32 *in,br_u32 frames)
{br_u32 i;for(i=0;i<2u*frames;i++)out[i]=in[i];}
#endif
static br_u32 smaller(br_u32 a,br_u32 b){return a<b?a:b;}
static br_u32 ring_index(br_u32 at)
{return at<BR_CAPACITY?at:at-BR_CAPACITY;}
br_u32 br_default_settings(br_u32 effect)
{
    static const br_u32 defaults[]={
        BR_KNOBS(0,1,1,1),BR_KNOBS(1,2,0,1),
        BR_KNOBS(4,2,4,1),BR_KNOBS(3,2,2,0),BR_KNOBS(0,0,0,0)
    };
    return effect>=BR_SCATTER && effect<=BR_STUTTER?defaults[effect-1]:BR_KNOBS(0,0,0,0);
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
    s->grid_phase=s->frozen_phase=BR_GRID_FREE;
    s->grid_tempo=s->frozen_tempo=s->loop_start=0;
    s->division=s->applied_division=0;
    s->play_span=s->cycles=s->seed=0;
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
/* Sum the integer phase advances that varispeed would have made from frame
 * zero. The Euclidean reduction avoids walking the skipped audio in the IRQ.
 * Reverse a falling ramp's terms first so all divisions are unsigned. */
static br_u32 varispeed_phase(br_s32 speed,br_s32 change,br_u32 frames)
{
    if(!frames)return 0;
    br_u32 start=(br_u32)(change<0?speed+change*(br_s32)(frames-1):speed);
    br_u32 step=(br_u32)(change<0?-change:change),denom=1u<<SPEED_PHASE_SHIFT,sum=0;
    for(;;){
        if(step>=denom){
            br_u32 pairs=(frames>>1)*(frames&1u?frames:frames-1);
            sum+=pairs*(step/denom);
            step%=denom;
        }
        sum+=frames*(start/denom);
        start%=denom;
        br_u32 next=step*frames+start;
        if(next<denom)return sum;
        frames=next/denom;
        start=next%denom;
        br_u32 old=denom;denom=step;step=old;
    }
}

static void configure(struct br_engine *s,br_u32 mode,br_u32 quarter,
                      br_u32 settings,br_u32 division,int restart)
{
    if(settings==BR_DEFAULT_KNOBS)settings=br_default_settings(mode);
    br_u32 a=br_knob(settings,0),b=br_knob(settings,1);
    br_u32 c=br_knob(settings,2),d=br_knob(settings,3);
    if(!division)division=BR_DIV_4>>(mode==BR_CRUSH_GATE?2:a);
    br_u32 period=division*(BR_GRID_TICK/2);
    br_u32 grid_length=(quarter*division)/BR_DIV_4;
    br_u32 length=smaller(grid_length,s->maximum),position=0;
    int from_bar=mode==BR_INSTANT || mode==BR_SHRINK || mode==BR_SHUFFLE || mode==BR_SCRUB;
    if(mode==BR_INSTANT)length=smaller(quarter*4u*(a+1),s->maximum);
    else if(from_bar)length=smaller(quarter*4u,s->maximum);
    if(!length)length=1;
    br_u32 loop_start=s->maximum-length;
    if(s->frozen_phase!=BR_GRID_FREE){
        br_u32 source_period=from_bar?BR_GRID_BAR:period;
        br_u32 wanted=br_grid_frames(source_period*(mode==BR_INSTANT?a+1:1),s->frozen_tempo);
        br_u32 tail=br_grid_frames(s->frozen_phase%source_period,s->frozen_tempo);
        if(mode==BR_INSTANT && a && wanted+tail>s->maximum)
            wanted=br_grid_frames(BR_GRID_BAR,s->frozen_tempo);
        if(wanted && wanted+tail<=s->maximum){
            length=wanted;
            loop_start=s->maximum-length-tail;
            if(s->grid_phase!=BR_GRID_FREE)
                position=smaller(br_grid_frames(s->grid_phase%period,s->frozen_tempo),length-1);
        }
    }
    br_u32 span=length,shuffle_cells=0;
    if(mode==BR_SHUFFLE){
        /* Divide the previous bar into cells the size of the selected grid. */
        shuffle_cells=4u*BR_DIV_4/division;
        while(shuffle_cells>span)shuffle_cells>>=1;
        length=span/shuffle_cells;
        position=smaller(position,length-1);
    }
    if(mode==BR_SCRUB){
        if(s->frozen_phase!=BR_GRID_FREE)grid_length=br_grid_frames(period,s->frozen_tempo);
        length=smaller(grid_length?grid_length:1,span);
        position=smaller(position,length-1);
    }
    if(mode==BR_SHRINK){
        /* Encoder A removes one selected division at a time, down to one. */
        br_u32 unit=smaller(grid_length,span);
        if(!unit)unit=1;
        length=span-smaller(span-unit,a*unit);
        if(s->grid_phase!=BR_GRID_FREE && s->frozen_phase!=BR_GRID_FREE)
            position=br_grid_frames(s->grid_phase,s->frozen_tempo)%length;
    }
    if(mode==BR_RAMP_DOWN)span=smaller(quarter,loop_start+length);
    int reset=restart || length!=s->length || loop_start!=s->loop_start || mode>=BR_DECAY;
    if(reset){
        s->position=position;s->phase=0;
        s->length=length;s->loop_start=loop_start;
        s->cycles=0;s->seed=(s->epoch^s->base)*1664525u+1013904223u;
    }
    s->play_span=span;
    if(mode==BR_SCATTER){
        s->slices=2u<<b;s->order=c;s->flip=d;
        s->slice_width=length/s->slices;
    }else if(mode==BR_SHUFFLE){
        s->slices=shuffle_cells;
    }else if(mode==BR_CRUSH_GATE){
        s->crush_mask=~0u<<(28-2*a);s->hold_mask=~((1u<<b)-1);
        s->slices=smaller(d+1,length);s->duty=c+2;
        s->slice_width=length/s->slices;
    }else if(mode==BR_SKIP){
        s->slices=smaller(4,length);
        s->slice_width=length/s->slices;
    }else if(mode==BR_BRAKE){
        static const br_u32 dust[]={~0u,0xffff0000u,0xfff00000u,0xff000000u};
        s->speed_start=(SPEED_ONE/4)*(br_s32)(b+2);
        s->speed_change=-s->speed_start/(br_s32)length;
        s->crush_mask=dust[c];s->tail_shift=4+d;s->reverse=0;
    }else if(mode==BR_SPINBACK || mode==BR_TAPE_START){
        br_s32 rate=(SPEED_ONE/4)*(br_s32)(b+2);
        br_s32 ramp=(rate/4)*(br_s32)c;
        s->speed_start=rate-ramp;
        s->speed_change=(2*ramp)/(br_s32)length;
        if(mode==BR_TAPE_START){
            s->speed_start=0;s->speed_change=SPEED_ONE/(br_s32)length;
            s->reverse=s->order=0;
        }else{
            if(reset || d!=s->order)s->reverse=d!=2;
            s->order=d;
        }
    }
    if(mode==BR_BRAKE || mode==BR_SPINBACK || mode==BR_TAPE_START){
        s->speed=s->speed_start+s->speed_change*(br_s32)s->position;
        if(reset)s->phase=varispeed_phase(s->speed_start,s->speed_change,s->position);
    }
    edge(s);
}

static void request(struct br_engine *s,br_u32 command,br_u32 settings,br_u32 division)
{
    br_u32 selection=command&BR_MODE_MASK,quarter=s->quarter;
    int restart=command!=s->applied || division!=s->applied_division;
    s->applied=command;
    s->applied_settings=settings;
    s->applied_division=division;
    if(selection<BR_SCATTER || selection>=BR_EFFECT_COUNT){if(s->active)edge(s);s->active=0;return;}
    if(!quarter || quarter>BR_CAPACITY)quarter=BR_CAPACITY;
    if(!s->active || s->epoch!=(command&BR_EPOCH_MASK)){
        s->frozen_phase=s->grid_phase;
        s->frozen_tempo=s->grid_tempo;
        /* Any preset can use the same take, including the two complete
         * bars for Replay. Native Spinback needs only one quarter. */
        br_u32 window=division?8*quarter:quarter;
        if(s->frozen_phase!=BR_GRID_FREE){
            br_u32 phase=division?s->frozen_phase:s->frozen_phase%BR_GRID_QUARTER;
            window=br_grid_frames((division?2*BR_GRID_BAR:BR_GRID_QUARTER)+phase,s->frozen_tempo);
        }
        s->maximum=smaller(smaller(window,BR_CAPACITY),s->valid);
        s->base=ring_index(s->write+BR_CAPACITY-s->maximum);s->copied=0;
        s->epoch=command&BR_EPOCH_MASK;
        restart=1;
    }
    if(!s->maximum){
        if(s->active)edge(s);
        s->active=0;
        s->applied=command&BR_EPOCH_MASK; /* Retry after live history fills. */
        return;
    }
    configure(s,selection,quarter,settings,division,restart);
    s->active=1;
}
static void evacuate(struct br_engine *s)
{
    br_u32 left=smaller(BR_BLOCK,s->maximum-s->copied),at,n;
    while(left){
        at=ring_index(s->base+s->copied);n=smaller(left,BR_CAPACITY-at);
        copy(s->take+2*s->copied,s->history+2*at,n);
        s->copied+=n;left-=n;
    }
}
static const br_s32 *sample(const struct br_engine *s,br_u32 offset)
{
    return offset<s->copied?s->take+2*offset:s->history+2*ring_index(s->base+offset);
}

static void copy_take(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 offset)
{
    while(frames){
        br_u32 contiguous=offset<s->copied?s->copied-offset:BR_CAPACITY-ring_index(s->base+offset);
        br_u32 count=smaller(frames,contiguous);
        copy(out,sample(s,offset),count);
        offset+=count;out+=2*count;frames-=count;
    }
}

/* The last slice carries the division remainder and stays in place. */
static void scatter(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 slice)
{
    br_u32 width=s->slice_width,tail=s->slices-1,mapped=slice;
    br_u32 part=s->position-slice*width,span=slice==tail?s->length-tail*width:width;
    br_u32 offset=s->loop_start;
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
    copy_take(s,out,frames,offset+part);
}

static void crush_gate(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 slice)
{
    br_u32 start=slice*s->slice_width,offset=s->loop_start;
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
    br_u32 first=reverse?s->loop_start+s->length-1:s->loop_start;
    br_u32 direction=reverse?~0u:1u,phase=s->phase,limit=s->length-1;
    br_s32 speed=s->speed;
    for(br_u32 i=0;i<frames;i++){
        br_u32 index=smaller(phase>>PHASE_BITS,limit);
        br_u32 offset=first+index*direction;
        const br_s32 *a=sample(s,offset),*b=sample(s,offset+(index<limit?direction:0));
        out[2*i]=interpolate(a[0],b[0],phase&PHASE_MASK);
        out[2*i+1]=interpolate(a[1],b[1],phase&PHASE_MASK);
        phase+=(br_u32)speed>>SPEED_PHASE_SHIFT;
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

static void rhythmic(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 mode,br_u32 slice)
{
    for(br_u32 i=0;i<frames;i++){
        br_u32 pos=s->position+i,read=pos,gain=32;
        if(mode==BR_REVERSE || mode==BR_REVERSE_IN){
            read=s->length-1-pos;
            if(mode==BR_REVERSE_IN)gain=1+31u*pos/s->length;
        }else if(mode==BR_HALF)read=pos>>1;
        else if(mode==BR_DOUBLE){read=pos*2;if(read>=s->length)read-=s->length;}
        else if(mode==BR_DECAY)gain=(12u-s->cycles)*32u/12u;
        else if(mode==BR_SKIP){
            br_u32 start=slice*s->slice_width;
            br_u32 end=slice+1==s->slices?s->length:start+s->slice_width;
            if(slice&1u){
                if(s->cycles&1u)read=pos-s->slice_width;
                else gain=0;
            }
            if(gain)gain=smaller(32,smaller(pos-start+1,end-pos));
        }
        const br_s32 *in=sample(s,s->loop_start+read);
        for(br_u32 channel=0;channel<2;channel++)
            out[2*i+channel]=gain==32?in[channel]:(in[channel]>>5)*(br_s32)gain;
    }
}

static void granular(const struct br_engine *s,br_s32 *out,br_u32 frames,br_u32 mode)
{
    static const br_u32 note_frames[]={183,163,145,140,122,109,97,92}; /* C4 major */
    br_u32 a=br_knob(s->applied_settings,0),b=br_knob(s->applied_settings,1);
    br_u32 span=mode==BR_SCRUB?s->play_span:s->length;
    br_u32 grain=smaller(mode==BR_TONAL?note_frames[b&7u]:256u,span);
    br_u32 head=mode==BR_FREEZE?span-grain:((span-grain)*a)/127u;
    br_u32 rate=mode==BR_SCRATCH?(b&127u)+1u:4u;
    br_u32 period=4u*grain,phase=(s->position*rate)%period;
    for(br_u32 i=0;i<frames;i++){
        br_u32 index=phase>>2;
        if(mode==BR_SCRATCH && (b&128u))index=grain-1-index;
        const br_s32 *first=sample(s,s->loop_start+head+index);
        if(mode==BR_FREEZE || mode==BR_SCRUB){
            br_u32 second=index+(grain>>1);
            if(second>=grain)second-=grain;
            const br_s32 *other=sample(s,s->loop_start+head+second);
            br_u32 gain=smaller(index,grain-index)*128u/grain;
            for(br_u32 channel=0;channel<2;channel++)
                out[2*i+channel]=(first[channel]>>6)*(br_s32)gain+
                                 (other[channel]>>6)*(br_s32)(64-gain);
        }else{
            br_u32 gain=smaller(16,smaller(index+1,grain-index));
            out[2*i]=(first[0]>>4)*(br_s32)gain;
            out[2*i+1]=(first[1]>>4)*(br_s32)gain;
        }
        phase+=rate;
        while(phase>=period)phase-=period;
    }
}

static void cycle(struct br_engine *s,br_u32 mode)
{
    s->position=s->phase=0;s->speed=s->speed_start;
    if(s->cycles<12 || mode==BR_SKIP || mode==BR_SHUFFLE)s->cycles++;
    if(mode==BR_SHUFFLE && s->cycles==s->slices){
        s->cycles=0;
        s->seed=s->seed*1664525u+1013904223u;
    }
    if(mode==BR_SPINBACK && s->order==1)s->reverse^=1;
    if(mode==BR_RAMP_FILL && s->cycles<=3 && s->length>=2*BR_BLOCK){
        br_u32 length=s->length/2;
        s->loop_start+=s->length-length;
        s->length=length;
    }
    if(mode==BR_RAMP_DOWN && !(s->cycles&1u) && s->length<s->play_span){
        br_u32 length=smaller(2*s->length,s->play_span);
        s->loop_start-=length-s->length;
        s->length=length;
    }
    edge(s);
}

static void replay(struct br_engine *s,br_s32 *out)
{
    static const br_s32 silence[2*BR_BLOCK]={0};
    br_u32 mode=s->applied&BR_MODE_MASK,done=0;
    int one_shot=mode==BR_BRAKE || mode==BR_INSTANT;
    while(done<BR_BLOCK){
        br_u32 end=s->length,slice=s->slices-1,n=BR_BLOCK-done;
        if(one_shot && s->position==s->length)copy(out+2*done,silence,n);
        else{
            if((mode==BR_SCATTER || mode==BR_CRUSH_GATE || mode==BR_SKIP) &&
               s->position<slice*s->slice_width){
                slice=s->position/s->slice_width;
                end=(slice+1)*s->slice_width;
            }
            n=smaller(n,end-s->position);
            if(mode==BR_SCATTER)scatter(s,out+2*done,n,slice);
            else if(mode==BR_SHUFFLE){
                br_u32 stride=(s->seed>>20)|1u;
                br_u32 cell=((s->seed>>16)+stride*s->cycles)&(s->slices-1);
                copy_take(s,out+2*done,n,s->loop_start+cell*s->length+s->position);
            }
            else if(mode==BR_CRUSH_GATE)crush_gate(s,out+2*done,n,slice);
            else if(mode==BR_BRAKE || mode==BR_SPINBACK || mode==BR_TAPE_START)
                varispeed(s,out+2*done,n,mode);
            else if(mode>=BR_SCRATCH)granular(s,out+2*done,n,mode);
            else if(mode==BR_DECAY || mode==BR_SKIP || mode==BR_REVERSE || mode==BR_REVERSE_IN ||
                    mode==BR_HALF || mode==BR_DOUBLE)rhythmic(s,out+2*done,n,mode,slice);
            else copy_take(s,out+2*done,n,s->loop_start+s->position);
            s->position+=n;
        }
        if(s->fade)fade(s,out+2*done,n);
        done+=n;
        /* Entry, slice switches and release all start from processed PCM. */
        s->last[0]=out[2*done-2];s->last[1]=out[2*done-1];
        if(!one_shot && s->position==end){
            if(end==s->length){
                cycle(s,mode);
            }else if(mode==BR_SCATTER)edge(s);
        }
    }
}

void br_engine_replay(struct br_engine *s,br_s32 *out)
{
    br_u32 command=s->command,settings=s->settings,division=s->division;
    if(br_engine_pending(s,command,settings,division))request(s,command,settings,division);
    replay(s,out);
}

void br_engine_work(struct br_engine *s,br_s32 *out)
{
    br_u32 command=s->command,settings=s->settings,division=s->division;
    if(!s->history || !s->take)return;
    if(br_engine_pending(s,command,settings,division))request(s,command,settings,division);
    if((s->applied&BR_MODE_MASK)==BR_INSTANT && s->active && s->position==s->length){
        s->active=0;
        edge(s);
    }
    if(s->active && s->copied<s->maximum)evacuate(s);
    /* write always advances by a complete block; no per-sample wrap check. */
    br_copy_block(s->history+2*s->write,out);
    s->write=ring_index(s->write+BR_BLOCK);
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
