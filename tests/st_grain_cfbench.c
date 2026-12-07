/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN on cfbench: the instructions of one track's 32-frame block of
 * grains (engine.c's grain_block plus grain_output, not the native tail).
 * Argument: bits 0..15 the note (Q8), bit 16 PAN spread (L and R), bit 17 a
 * stereo sample, bits 20..23 AMNT, bits 24..27 the scenario:
 *   0  OSC, DENS 1/8 of a grain: AMNT grains all the time, SIZE ~140 ms
 *   1  RAND, DENS 127, SIZE ~140 ms, SPRD 127 (a texture)
 *   2  OSC, DENS 0: AMNT grains end and start on the same frame (bursts)
 *   3  SYNC 1/64 at 120 BPM, SIZE 20 ms
 *   4  RAND on a short sample (3000 frames), SPRD 127, SIZE ~140 ms: the
 *      grains cross the sample's ends all the time
 */
#include "../mods/grain-st/engine.h"
static short pcm[2*96000];
static struct grain_voice voice;
static struct grain_in in;
static int l[32],r[32];
unsigned setup_grain(unsigned arg)
{
    unsigned i,s=1,scenario=(arg>>24)&15u;
    for(i=0;i<2u*96000u;i++){s^=s<<13;s^=s>>17;s^=s<<5;pcm[i]=(short)(s>>16);}
    in.pcm=pcm;in.frames=96000;in.stereo=(arg>>17)&1u;
    in.step=grain_step((int)(arg&0xffffu));   /* note 60 (or octaves): the whole runs; others interpolate */
    in.dens=0x1000;in.size=0x4000;in.pos=0x2000;in.scan=0x4800;in.sprd=0x2000;
    in.pan=(arg>>16)&1u?0x6000:0;in.amnt=((arg>>20)&15u)<<8;in.dir=0x6000;in.fade=0x7f00;in.shap=0x4000;
    in.mode=GR_OSC<<8;in.tempo=14400;in.spawns=(arg>>28)&1u?GR_SPAWNS_ANY:2u;   /* bit 28: no start limit */
    switch(scenario){
    case 1:in.mode=GR_RAND<<8;in.dens=0x7f00;in.sprd=0x7f00;break;
    case 2:in.dens=0;break;
    case 3:in.mode=GR_SYNC<<8;in.dens=0x7f00;in.size=0x109d;break;
    case 4:in.mode=GR_RAND<<8;in.dens=0x7f00;in.sprd=0x7f00;in.frames=3000;break;
    }
    grain_init(&voice,1);grain_trig(&voice);
    /* Past the start: AMNT grains sounding. */
    for(i=0;i<400;i++)grain_block(&voice,&in,l,in.pan?r:0);
    return 0;
}
/* grains.s against engine.c's C runs, on the target: `arg` random runs of
 * every kind (random sample words, cursor, step either way up to 16 frames
 * a sample, length, gains and slopes); returns the runs that differ in an
 * accumulator word or the cursor. */
unsigned check_runs(unsigned arg)
{
    static int la[32],ra[32],lc[32],rc[32];
    unsigned s=0x12345u,k,j,bad=0,kind,n;
    void (*const as[8])(const short *,struct grain_cursor *,int *,int *,unsigned,int,int,int,int)=
        {grain_run_mm,grain_run_ms,grain_run_sm,grain_run_ss,grain_whole_mm,grain_whole_ms,grain_whole_sm,grain_whole_ss};
    void (*const cs[4])(const short *,struct grain_cursor *,int *,int *,unsigned,int,int,int,int)=
        {grain_run_mm_c,grain_run_ms_c,grain_run_sm_c,grain_run_ss_c};
#define RND() (s^=s<<13,s^=s>>17,s^=s<<5,s)
    for(k=0;k<2u*96000u;k++)pcm[k]=(short)(RND()>>16);
    for(k=0;k<arg;k++){
        struct grain_cursor a,c;int gl,gr,dgl,dgr;
        kind=RND()&3u;n=1u+RND()%32u;
        c.step=(int)(RND()%(32u<<16))-(int)(16u<<16);if(!c.step)c.step=1;
        c.i=600+(int)(RND()%90000u);c.f=RND()&0xffffu;
        if(RND()&1u){c.f=0;c.step=(int)((RND()%33u)-16u)<<16;if(!c.step)c.step=65536;kind+=4;}   /* a whole run */
        a=c;
        gl=(int)(RND()%16385u);gr=(int)(RND()%16385u);dgl=(int)(RND()%1025u)-512;dgr=(int)(RND()%1025u)-512;
        for(j=0;j<32;j++){la[j]=lc[j]=(int)RND()>>4;ra[j]=rc[j]=(int)RND()>>4;}
        as[kind](pcm,&a,la,ra,n,gl,dgl,gr,dgr);
        cs[kind&3u](pcm,&c,lc,rc,n,gl,dgl,gr,dgr);
        for(j=0;j<32 && la[j]==lc[j] && ra[j]==rc[j];j++){}
        if(j<32 || a.i!=c.i || a.f!=c.f)bad++;
    }
#undef RND
    return bad;
}
/* grains.s's job lists against grain_jobs_c, on the target: `arg` random
 * lists of 1..16 jobs of one kind (odd and even lengths, whole and
 * interpolating, either way, gains and slopes); returns the lists that
 * differ in an accumulator word or a job's cursor. */
unsigned check_jobs(unsigned arg)
{
    static int la[32],ra[32],lc[32],rc[32];
    static struct grain_job a[16],c[16];
    unsigned s=0x9e37u,k,j,q,bad=0,kind,count;
    void (*const as[4])(const short *,struct grain_job *,unsigned)={grain_jobs_mm,grain_jobs_ms,grain_jobs_sm,grain_jobs_ss};
#define RND() (s^=s<<13,s^=s>>17,s^=s<<5,s)
    for(k=0;k<2u*96000u;k++)pcm[k]=(short)(RND()>>16);
    for(k=0;k<arg;k++){
        kind=RND()&3u;count=1u+RND()%16u;
        for(j=0;j<32;j++){la[j]=lc[j]=(int)RND()>>4;ra[j]=rc[j]=(int)RND()>>4;}
        for(q=0;q<count;q++){
            unsigned n=1u+RND()%32u,o=RND()%(33u-n);
            c[q].n=n;c[q].l=lc+o;c[q].r=kind&1u?rc+o:0;
            c[q].i=600+(int)(RND()%90000u);
            if(RND()&1u){c[q].f=0;c[q].step=(int)((RND()%33u)-16u)<<16;if(!c[q].step)c[q].step=65536;}
            else{c[q].f=RND()&0xffffu;c[q].step=(int)(RND()%(32u<<16))-(int)(16u<<16);if(!c[q].step)c[q].step=1;}
            c[q].gl=(int)(RND()%16385u);c[q].gr=(int)(RND()%16385u);
            c[q].dgl=(int)(RND()%1025u)-512;c[q].dgr=(int)(RND()%1025u)-512;
            a[q]=c[q];a[q].l=la+o;a[q].r=kind&1u?ra+o:0;
        }
        as[kind](pcm,a,count);
        grain_jobs_c(pcm,c,count,kind);
        for(j=0;j<32 && la[j]==lc[j] && ra[j]==rc[j];j++){}
        for(q=0;q<count && a[q].i==c[q].i && a[q].f==c[q].f;q++){}
        if(j<32 || q<count)bad++;
    }
#undef RND
    return bad;
}
unsigned render_grain(unsigned arg)
{
    unsigned i,n;
    (void)arg;
    for(i=0;i<32;i++){l[i]=0;r[i]=0;}
    n=grain_block(&voice,&in,l,in.pan?r:0);
    grain_output(l,l);if(in.pan)grain_output(r,r);
    return n;
}
