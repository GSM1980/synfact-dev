/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's AUDIO glue (mods/grain-st/audio.c) on the host, with only the
 * firmware boundaries substituted (GR_STOCK_BOUNDARIES): the native update,
 * declick, tail, pool and stereo claim become recorders; the engine is the
 * real one (engine.c). Built and run by tests/test_grain_st.py.
 * - A trig leaves the output ramp full and the row word 0x41 (AENR) as it
 *   comes.
 * - PAN going up while seven grains play: the track stays mono (tail on L
 *   only, centred new grains) until no more than four sound, then stereo;
 *   it never renders more than four grains a side.
 */
#include <stdio.h>
#include <string.h>
#define GR_STOCK_BOUNDARIES 1
static unsigned char host_voices[8*0x708] __attribute__((aligned(16)));
static unsigned short host_ext[7];
static short host_pcm[60000];
static struct {unsigned frames;const short *pcm;} host_sample={60000,host_pcm};
static int host_acc_l[32],host_acc_r[32],host_r[8][32];
static unsigned host_tails1,host_tails2,host_most_stereo,host_start;
#define GR_TRACK_BASE ((unsigned)host_voices)
#define GR_EXTENDED(params) ((void)(params),(const unsigned short *)host_ext)
#define GR_SAMPLE(slot) ((void)(slot),(const struct st_pool_sample *)(const void *)&host_sample)
#define GR_CHANNELS(slot) ((void)(slot),1u)
#define GR_NATIVE_UPDATE(p,v,n) ((void)(p),(void)(v),(void)(n))
#define GR_DECLICK(v) ((void)(v))
#define GR_AMP_IDLE(t) ((void)(t),0)
#define GR_R(t) host_r[t]
#define GR_CLAIM(t) (host_r[t])
#define GR_CURSOR(t,p,f,at,on) ((void)(t),(void)(p),(void)(f),(void)(at),(void)(on))
#define GR_MARKS(t,p,f,m) ((void)(t),(void)(p),(void)(f),(void)(m))
#define GR_ACC_L host_acc_l
#define GR_ACC_R host_acc_r
#define GR_TAIL1 host_tail1
#define GR_TAIL2 host_tail2
static unsigned host_count(unsigned on){unsigned n=0;for(;on;on&=on-1u)n++;return n;}
static void host_tail1(const int *acc,int *out,void *voice);
static void host_tail2(const int *accl,const int *accr,int *out_l,int *out_r,void *voice);
#include "../mods/grain-st/audio.c"
static void host_tail1(const int *acc,int *out,void *voice)
{unsigned *v=voice;memcpy(out,acc,128);host_start=v[6];v[6]=v[2];host_tails1++;}
static void host_tail2(const int *accl,const int *accr,int *out_l,int *out_r,void *voice)
{
    unsigned *v=voice,n=host_count(grain_tracks[grain_track_of(voice)].voice.on);
    memcpy(out_l,accl,128);memcpy(out_r,accr,128);v[6]=v[2];host_tails2++;
    if(n>host_most_stereo)host_most_stereo=n;
}
static int failures;
#define CHECK(c,...) do{if(!(c)){failures++;printf("FAIL %s:%d: ",__FILE__,__LINE__);printf(__VA_ARGS__);printf("\n");}}while(0)
static unsigned short row[0x40];
static int out[32];
/* As the scheduler (0x40004324): +34 this block's trig, +38 the last
 * block's (what SP GRAIN's update takes as its trig), copied after the render. */
static void block(unsigned t,int trig)
{
    unsigned *v=(unsigned *)(host_voices+0x708u*t);
    v[0x34/4]=trig!=0;
    grain_update(60u<<16,v,row);
    grain_render(out,v);
    CHECK(v[0x34/4]==(unsigned)(trig!=0),"+34 put back (%u)",v[0x34/4]);
    v[0x38/4]=v[0x34/4];
}
int main(void)
{
    unsigned b,k,*v=(unsigned *)host_voices,stereo_at=0,was;
    for(k=0;k<60000;k++)host_pcm[k]=(short)((k*7919u)&0x3fff);
    for(k=0;k<0x40;k++)row[k]=0x4000;
    row[0x13]=0;row[0x14]=0x5000;row[0x15]=0;row[0x16]=0x2000;row[0x19]=0;   /* DENS 0, SIZE long, slot 1, POS, PAN 0 */
    host_ext[0]=0x0700;host_ext[1]=0x7f00;host_ext[2]=0x7f00;host_ext[3]=0x4000;host_ext[4]=0x0200;host_ext[5]=14400;host_ext[6]=0;
    /* A trig leaves the output ramp full, as the other SMZ machines do. */
    block(0,1);block(0,0);
    CHECK(v[2]==0x3fffffffu && host_start==0x3fffffffu,"output ramp end %x start %x",v[2],host_start);
    /* A trig leaves the row word 0x41 (AENR, params[0x33]) as it comes, as
     * SP WAVETBL does: the AMP and the filters read it. */
    row[0x33]=0x0100;block(0,1);CHECK(row[0x33]==0x0100,"row word 0x41 %x",row[0x33]);
    row[0x33]=0x4000;
    /* Seven grains mono, then PAN up. */
    for(b=0;b<80;b++)block(0,0);
    CHECK(host_count(grain_tracks[0].voice.on)==7,"seven grains (%u)",host_count(grain_tracks[0].voice.on));
    CHECK(!host_tails2 && host_tails1>80u,"PAN 0: L only (%u, %u)",host_tails1,host_tails2);
    row[0x19]=0x7f00;was=host_tails2;
    for(b=0;b<40;b++){
        block(0,0);
        if(!stereo_at && host_tails2!=was)stereo_at=b+1u;
    }
    CHECK(stereo_at>=2u && stereo_at<=GR_CUT/32u+3u,"stereo after the cut grains (block %u)",stereo_at);
    CHECK(host_most_stereo<=GR_MAX_PAN,"%u grains on both sides",host_most_stereo);
    if(failures){printf("%d failures\n",failures);return 1;}
    printf("ok: trig ramp full, AENR left; PAN up stays mono %u blocks, then at most %u grains a side\n",stereo_at,host_most_stereo);
    return 0;
}
