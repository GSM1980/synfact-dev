/* SPDX-License-Identifier: GPL-2.0-or-later
 * Target-side check of the samplers' PCM runs (samplers-st 1.4), with the
 * hand-written loops the host test cannot run: sp_pcm against the per-sample
 * model (sp_pcm_reference), both built for the target, block after block,
 * output and cursor, in analog-emu's cfbench
 * (tests/test_st_stereo_natives_emu.py). The same random windows, loops,
 * steps and modes as tests/test_st_sampler_fast.c. Never in a bank.
 */
#define SP_PCM_REFERENCE
#include "../mods/samplers-st/audio/sampler.c"
#include "../mods/samplers-st/audio/one-shot.c"
#include "../mods/samplers-st/audio/werp.c"
#include "../mods/samplers-st/audio/repitch.c"
#include "../mods/samplers-st/audio/slice.c"
#include "../mods/samplers-st/audio/voice-stereo.c"
int *st_stereo_claim(unsigned int track){(void)track;return 0;}
unsigned int st_stereo_last;
/* struct copies below; the bank has no C library */
void *memcpy(void *to,const void *from,unsigned long n)
{unsigned char *t=to;const unsigned char *f=from;while(n--)*t++=*f++;return to;}
static short pcm[2*6000];
static unsigned seed;
static unsigned rnd(unsigned n){seed=seed*1103515245u+12345u;return ((seed>>8)%n);}
static struct sp_state bench_state;
static sp_s32 bout[32],bright[32];
/* (differing words << 16) | blocks compared */
unsigned check_pcm(unsigned cases,unsigned start)
{
    unsigned i,k,block,bad=0,blocks=0;
    seed=start;
    for(i=0;i<2*6000;i++)pcm[i]=(short)(rnd(65536)-32768);
    pcm[100]=-32768;pcm[101]=32767;
    for(k=0;k<cases;k++){
        struct sp_state s,r;sp_s32 out[32],right[32],out2[32],right2[32];
        unsigned channels=1+rnd(2),frames=channels==2?6000:12000,play=rnd(4),want=rnd(3);
        unsigned start,end,loop;
        for(i=0;i<sizeof(s);i++)((unsigned char *)&s)[i]=0;
        s.source.pcm=pcm;s.source.channels=channels;
        if(rnd(3)==0){start=rnd(frames-64);end=start+1+rnd(64);}
        else{start=rnd(frames/2);end=start+1+rnd(frames-start-1);}
        loop=start+rnd(end-start);
        s.source.frames=frames;s.control[1]=(unsigned short)(play<<8);
        s.br=rnd(4)==0?rnd(128):0;
        s.control[7]=(unsigned short)((rnd(4)==0?rnd(128):0)<<8);
        switch(rnd(4)){
        case 0:s.step=4096;break;
        case 1:s.step=rnd(0x100001);break;
        case 2:s.step=1+rnd(8192);break;
        default:s.step=4096*(1+rnd(256));break;
        }
        sp_window(&s,start,end,loop,play,1);
        if(rnd(2))s.frame=start+rnd(end-start);
        /* samplers 1.6.3: often inside a loop crossfade (span / 10 at most) */
        if(rnd(2) && (play==1 || play==2) && end>loop+1){
            unsigned near=rnd((end-loop)/10+2);
            s.frame=play==2?(end-1>near?end-1-near:start):loop+near;
            if(s.frame<start)s.frame=start;if(s.frame>=end)s.frame=end-1;
        }
        /* a whole fraction often: whole-frame steps take their own loops */
        s.fraction=rnd(3)==0?0:rnd(4096);
        r=s;
        for(block=0;block<12;block++){
            sp_s32 *rp=want==0?0:right,*rp2=want==0?0:right2;
            for(i=0;i<32;i++)out[i]=out2[i]=right[i]=right2[i]=0x55555555;
            sp_pcm(&s,out,rp);sp_pcm_reference(&r,out2,rp2);
            for(i=0;i<32;i++)bad+=(out[i]!=out2[i])+(rp && right[i]!=right2[i]);
            bad+=(s.frame!=r.frame)+(s.fraction!=r.fraction)+(s.active!=r.active)+(s.wrapped!=r.wrapped);
            blocks++;
        }
    }
    return bad<<16|(blocks&0xffffu);
}
/* One block for instruction counts: channels 1 or 2 (+ 4: a pitch off
 * unity, interpolated), a forward one-shot in the middle of a long sample;
 * right only for stereo. */
void bench_pcm_setup(unsigned channels)
{
    unsigned i,off=channels&4;struct sp_state *s=&bench_state;channels&=3;
    for(i=0;i<sizeof(*s);i++)((unsigned char *)s)[i]=0;
    s->source.pcm=pcm;s->source.channels=channels;s->source.frames=channels==2?6000:12000;
    s->step=off?4096+333:4096;s->control[1]=3<<8;
    sp_window(s,0,s->source.frames,0,3,1);s->frame=1000;
}
/* samplers 1.6.3: one block inside a forward loop's crossfade (PLAY 2, a
 * pitch off unity: 270 frames of crossfade), channels 1 or 2 */
void bench_xfade_setup(unsigned channels)
{
    unsigned i;struct sp_state *s=&bench_state;
    for(i=0;i<sizeof(*s);i++)((unsigned char *)s)[i]=0;
    s->source.pcm=pcm;s->source.channels=channels;s->source.frames=channels==2?6000:12000;
    s->step=4096+333;s->control[1]=2<<8;
    sp_window(s,0,s->source.frames,0,2,1);s->frame=s->source.frames-200;
}
void bench_xfade_reference(void){sp_pcm_reference(&bench_state,bout,bench_state.source.channels==2?bright:0);}
void bench_pcm(void){sp_pcm(&bench_state,bout,bench_state.source.channels==2?bright:0);}
/* samplers 1.6.3: the zero-crossing search (its target loop) against
 * 1.6.2's per-frame tests, on random signals with long runs of one sign,
 * zeros and full scale, mono and stereo. (differing points << 16) | points
 * compared / 16. */
static unsigned ref_search(const struct sp_sample *s,unsigned at,int direction)
{
    unsigned radius=s->frames>>9<2040?s->frames>>9:2040,j=at,n=0,c=s->channels==2?2:1;
    if(!at && direction<0)return 0;
    if(at>=s->frames)return 0;
    if(at==s->frames-1 && direction>0)return at;
    do {
        j=direction<0?j-1:j+1;
        if(j>=s->frames)return at;
        if(!s->pcm[c*j] || (j+1<s->frames && (!s->pcm[c*j+c] || ((s->pcm[c*j]<0)!=(s->pcm[c*j+c]<0)))))return j;
        n++;
    }while(n<=radius);
    return at;
}
static unsigned ref_point(const struct sp_sample *s,unsigned point)
{
    unsigned at,down,up,dd,du;
    if(!point)return 0;if(point>=256)return s->frames;
    at=(point*s->frames+128)>>8;down=ref_search(s,at,-1);up=ref_search(s,at,1);
    dd=at>down?at-down:down-at;du=at>up?at-up:up-at;
    return dd<du?down:up;
}
#define WALK_FRAMES 1100000u
#define WALK ((short *)0x44100000u)       /* AUDIO DDR, outside the image */
unsigned check_search(unsigned cases,unsigned start)
{
    unsigned k,i,bad=0,compared=0;
    seed=start;
    for(k=0;k<cases;k++){
        struct sp_sample src;unsigned frames=k+1<cases?1+rnd(k<20?40:20000):1044480u+rnd(50000),c=1+rnd(2),run=0;int sign=1;
        for(i=0;i<c*frames;i++){
            if(!run){run=1+rnd(rnd(4)?3000:20);sign=-sign;}
            run--;
            switch(rnd(9)){
            case 0:WALK[i]=0;break;
            case 1:WALK[i]=(short)(sign>0?32767:-32768);break;
            default:WALK[i]=(short)(sign*(1+(int)rnd(30000)));break;
            }
        }
        src.frames=frames;src.pcm=WALK;src.channels=c;
        for(i=0;i<=256;i++){bad+=sp_point(&src,i)!=ref_point(&src,i);compared++;}
    }
    return bad<<16|((compared/16)&0xffffu);
}
/* One point's search where neither direction finds a crossing within the
 * radius (2040 at 1,044,480 frames and more): the worst case. */
static struct sp_sample bench_source;
void bench_search_setup(unsigned channels)
{
    unsigned i;
    for(i=0;i<channels*WALK_FRAMES;i++)WALK[i]=1000;
    bench_source.frames=WALK_FRAMES;bench_source.pcm=WALK;bench_source.channels=channels;
}
unsigned bench_search(void){return sp_point(&bench_source,128);}
unsigned bench_search_reference(void){return ref_point(&bench_source,128);}
