/* SPDX-License-Identifier: GPL-2.0-or-later
 * Real scalar PCM/machine C, native host. No target instruction execution.
 */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../mods/samplers-st/audio/sampler.h"
static short pcm[8192];
/* The stereo engine (stereo/audio.c) is not part of this host build. */
int *st_stereo_claim(unsigned int track){(void)track;return 0;}
unsigned int st_stereo_last;
/* samplers 1.6.2's zero-crossing search, the reference for 1.6.3's walk */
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
static short walk[2*40000];
static unsigned walk_seed=99;
static unsigned walk_rnd(unsigned n){walk_seed=walk_seed*1103515245u+12345u;return (walk_seed>>8)%n;}
/* sp_point against the reference on random signals: long runs of one sign,
 * zeros, full scale, both ends, mono and stereo, frames from 1 up; and
 * sp_snap gives the same, keeps its points, and forgets them for another
 * sample. Returns the points compared. */
static unsigned check_search(void)
{
    unsigned k,i,compared=0;
    for(k=0;k<3000;k++){
        struct sp_sample src;unsigned frames=1+walk_rnd(k<200?40:k<2000?6000:40000),c=1+walk_rnd(2),run=0;int sign=1;
        if(c==2 && frames>40000)frames=40000;
        for(i=0;i<c*frames;i++){
            if(!run){run=1+walk_rnd(walk_rnd(4)?3000:20);sign=-sign;}
            run--;
            switch(walk_rnd(9)){
            case 0:walk[i]=0;break;
            case 1:walk[i]=(short)(sign>0?32767:-32768);break;
            default:walk[i]=(short)(sign*(1+(int)walk_rnd(30000)));break;
            }
        }
        src.frames=frames;src.pcm=walk;src.channels=c;
        for(i=0;i<=256;i++){assert(sp_point(&src,i)==ref_point(&src,i));compared++;}
        {struct sp_state s;memset(&s,0,sizeof(s));s.source=src;
         for(i=0;i<300;i++){unsigned p=walk_rnd(257);assert(sp_snap(&s,p)==ref_point(&src,p));}
         /* another sample at the same place with other frames: searched again */
         s.source.frames=frames>1?frames-1:frames;
         for(i=1;i<256;i+=17)assert(sp_snap(&s,i)==ref_point(&s.source,i));}
    }
    return compared;
}
static struct sp_state fresh(unsigned frames,unsigned play)
{
    struct sp_state s;memset(&s,0,sizeof(s));s.source.frames=frames;s.source.pcm=pcm;
    s.step=4096;s.control[1]=(unsigned short)(play<<8);return s;
}
int main(void)
{
    struct sp_state s;int out[32];unsigned i,frame,expected;
    for(i=0;i<8192;i++)pcm[i]=(short)(i*7-16000);
    s=fresh(8192,3);s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);
    sp_pcm(&s,out,0);for(i=0;i<32;i++)assert(out[i]==(int)pcm[i]*65536);assert(s.frame==32);
    /* A mono sample still asked for R (a stereo tail ending on it): R is L,
     * and L is unchanged by rendering it. */
    {int right[32];s=fresh(8192,3);s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);
     s.frame=1000;sp_pcm(&s,out,right);
     for(i=0;i<32;i++){assert(out[i]==(int)pcm[1000+i]*65536);assert(right[i]==out[i]);}}
    /* A stereo sample (interleaved L, R; frames counts pairs): L and R read
     * their own channel, at the same cursor. */
    {static short st[2*4096];int right[32];
     for(i=0;i<4096;i++){st[2*i]=(short)(i*5-9000);st[2*i+1]=(short)(9000-i*3);}
     s=fresh(4096,3);s.source.pcm=st;s.source.channels=2;s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);
     s.frame=700;sp_pcm(&s,out,right);
     for(i=0;i<32;i++){assert(out[i]==(int)st[2*(700+i)]*65536);assert(right[i]==(int)st[2*(700+i)+1]*65536);}
     assert(s.frame==732);
     /* zero crossings are searched on L */
     {struct sp_sample src={4096,st,2};unsigned p=sp_point(&src,128);assert(p<4096);}}
    s=fresh(8192,0);s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);
    sp_pcm(&s,out,0);for(i=0;i<32;i++)assert(out[i]==(int)pcm[8191-i]*65536);
    /* One-shot completion and reverse completion never fetch outside a sample. */
    s=fresh(7,3);s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);sp_pcm(&s,out,0);
    assert(!s.active);for(i=7;i<32;i++)assert(!out[i]);
    s=fresh(7,0);s.control[5]=0x7800;sp_one_window(&s,60<<16,14400,1);sp_pcm(&s,out,0);
    assert(!s.active);for(i=7;i<32;i++)assert(!out[i]);
    /* Tiny loops disable crossfade; a frame reference checks forward/reverse wrap. */
    for(i=1;i<=2;i++){
        s=fresh(7,i);sp_window(&s,0,7,2,i,1);frame=i==1?6:0;
        for(expected=0;expected<100;expected++){
            sp_pcm(&s,out,0);
            for(unsigned j=0;j<32;j++){
                assert(out[j]==(int)pcm[frame]*65536);
                frame=i==1?(frame==2?6:frame-1):(frame==6?2:frame+1);
            }
            assert(s.frame==frame && s.active);
        }
    }
    /* Fractional cursor arithmetic is independent of sample length. */
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);s.step=6144;sp_pcm(&s,out,0);assert(s.frame==48 && !s.fraction);
    assert(sp_scale(15500000,30720)==15500000 && sp_scale(15500000,15360)==7750000);
    /* REPITCH: formula and four-times cap, including windows with a large product. */
    s=fresh(96000,3);s.control[5]=0x7800;s.control[6]=0x0200;
    sp_repitch_window(&s,60<<16,14400,1);assert(s.step==((96000u*((14400u<<16)/1350000))>>16));
    s=fresh(2880000,3);s.control[5]=0x7800;sp_repitch_window(&s,60<<16,36000,1);assert(s.step==0x4000);
    /* Note-select slice grid and explicit slice selection, with real zero crossings. */
    for(i=0;i<8192;i++)pcm[i]=(short)((i&31)<16?-12000:12000);
    s=fresh(8192,3);s.control[6]=0x0400;sp_slice_window(&s,12<<16,14400,1);
    assert(s.start==0 && s.end==sp_point(&s.source,4));
    s.control[4]=0x4000;sp_slice_window(&s,12<<16,14400,1);
    assert(s.start==sp_point(&s.source,252) && s.end==8192);
    /* WERP starts and advances on its tempo grid; fractional play reads remain bounded. */
    s=fresh(8192,2);s.control[4]=0x0100;s.control[5]=0x0300;s.control[6]=0x0200;
    sp_werp_window(&s,60<<16,14400,1);assert(s.running && s.start<s.end);
    for(i=0;i<1000;i++){sp_werp_window(&s,60<<16,14400,0);sp_pcm(&s,out,0);assert(s.start<=s.end && s.end<=8192);}
    /* BR must not turn a near-zero negative sample into a loud DC step. */
    pcm[0]=-1;pcm[1]=1;pcm[2]=-8191;pcm[3]=8191;
    pcm[4]=-16384;pcm[5]=16384;pcm[6]=-32767;pcm[7]=32767;
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);s.br=127;
    sp_pcm(&s,out,0);
    for(i=0;i<8;i+=2)assert(out[i]==-out[i+1]);
    assert(!out[0] && !out[1] && !out[2] && !out[3]);
    assert(out[4]==-16384*65536 && out[5]==16384*65536);
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);s.br=0;
    sp_pcm(&s,out,0);for(i=0;i<8;i++)assert(out[i]==(int)pcm[i]*65536);
    /* The lower half of the knob now changes a normal-level sample, and
     * increasing BR never restores bits already removed. */
    pcm[0]=12345;pcm[1]=-12345;
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);s.br=32;
    sp_pcm(&s,out,0);assert(out[0]!=12345*65536 && out[0]==-out[1]);
    assert(out[0]>0 && out[0]<12345*65536);expected=(unsigned)out[0];
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);s.br=64;
    sp_pcm(&s,out,0);assert(out[0]>0 && (unsigned)out[0]<=expected);
    /* OVER=0 must preserve audible PCM. At maximum the larger sample is
     * compressed relative to the smaller one, proving a nonlinear drive
     * rather than a volume multiplier. */
    pcm[0]=4096;pcm[1]=16384;pcm[2]=-4096;pcm[3]=-16384;
    s=fresh(8192,3);sp_window(&s,0,8192,0,3,1);
    sp_pcm(&s,out,0);assert(out[0]==4096*65536 && out[1]==16384*65536);
    s=fresh(8192,3);s.control[7]=0x7f00;sp_window(&s,0,8192,0,3,1);
    sp_pcm(&s,out,0);assert(out[0]>4096*65536 && out[1]>out[0]);
    assert(out[0]==-out[2] && out[1]==-out[3]);
    assert(out[1]/65536<4*(out[0]/65536));
    /* The stereo claim (sp_stereo_wanted): on the signal, not "the sample plays". */
    {int zero[32]={0},loud[32]={0},quiet[32]={0};unsigned heard;
     loud[5]=0x20000;quiet[3]=270;                         /* 270: the multimode's residual */
     /* STOP: a loop plays on under a closed envelope, the output is silent: no R */
     heard=1;assert(!sp_stereo_wanted(zero,zero,loud,loud,0,&heard) && heard==1);
     assert(!sp_stereo_wanted(quiet,quiet,loud,loud,0,&heard) && heard==1);
     /* a trig claims at once, whatever came before */
     assert(sp_stereo_wanted(zero,zero,zero,zero,1,&heard) && heard==0);
     /* PCM starting after a silent block (an open envelope, a sample's lead-in) */
     assert(sp_stereo_wanted(zero,zero,loud,zero,0,&heard) && heard==1);
     /* PCM that went on sounding, under a silent output: no R */
     assert(!sp_stereo_wanted(zero,zero,zero,loud,0,&heard) && heard==1);
     /* the previous block sounds on either side: keep R (a tail) */
     assert(sp_stereo_wanted(loud,zero,zero,zero,0,&heard) && heard==0);
     assert(sp_stereo_wanted(zero,loud,zero,zero,0,&heard));
     /* a mono sample: only a stereo tail on R keeps the track stereo */
     assert(sp_stereo_wanted(loud,loud,loud,0,1,&heard));
     assert(!sp_stereo_wanted(loud,quiet,loud,0,1,&heard));}
    {unsigned n=check_search();printf("zero-crossing search: %u points equal to 1.6.2's\n",n);}
    puts("PASS: source PCM, forward/reverse/loop/fractional bounds, long scaling, REPITCH, SLICE, WERP, the zero-crossing search and the stereo claim");return 0;
}
