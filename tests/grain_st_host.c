/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's engine (mods/grain-st/engine.c) on the host: its contracts,
 * checked block by block. Built and run by tests/test_grain_st.py.
 * No device, no firmware.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../mods/grain-st/engine.h"

static int failures;
#define CHECK(c,...) do{if(!(c)){failures++;printf("FAIL %s:%d: ",__FILE__,__LINE__);printf(__VA_ARGS__);printf("\n");}}while(0)

static unsigned rnd_state=12345u;
static unsigned rnd(void){rnd_state=rnd_state*1103515245u+12345u;return rnd_state>>8;}

static struct grain_in base_in(const short *pcm,unsigned frames,unsigned stereo)
{
    struct grain_in in;memset(&in,0,sizeof in);
    in.pcm=pcm;in.frames=frames;in.stereo=stereo;in.step=grain_step(60<<8);
    in.dens=0x7f00;in.size=0;in.pos=0;in.scan=0x4000;in.sprd=0;in.pan=0;
    in.amnt=0x0800;in.dir=0x7f00;in.fade=0;in.shap=0x4000;in.mode=GR_RAND<<8;in.tempo=14400;
    in.spawns=GR_SPAWNS_ANY;
    return in;
}
static unsigned on_count(const struct grain_voice *v)
{unsigned k,n=0;for(k=0;k<GR_SLOTS;k++)n+=GR_ON(v,k);return n;}

static void check_tables(void)
{
    int d;unsigned prev=0,s;
    CHECK(grain_step(60<<8)==65536u,"unity %u",grain_step(60<<8));
    CHECK(abs((int)grain_step(72<<8)-131072)<=64,"octave up %u",grain_step(72<<8));
    CHECK(abs((int)grain_step(48<<8)-32768)<=32,"octave down %u",grain_step(48<<8));
    CHECK(abs((int)grain_step(67<<8)-98193)<=100,"fifth %u",grain_step(67<<8));
    CHECK(grain_step(127<<8)==grain_step(108<<8) && grain_step(0)==grain_step(12<<8),"clamp +-48");
    for(d=-48*256;d<=48*256;d+=16){s=grain_step(60*256+d);CHECK(s>=prev,"step monotonic at %d",d);prev=s;}
    CHECK(grain_size(0)==GR_SIZE_MIN && grain_size(0x7f00)==GR_SIZE_MAX,"size ends %u %u",grain_size(0),grain_size(0x7f00));
    CHECK(abs((int)grain_size(0x3f80)-6788)<=40,"size middle %u (sqrt(200) x 10 ms)",grain_size(0x3f80));
    for(prev=0,d=0;d<=0x7f00;d+=64){s=grain_size((unsigned)d);CHECK(s>=prev,"size monotonic");prev=s;}
    CHECK(grain_division(0)==0 && grain_division(0x7f00)==GR_DIVISIONS-1,"division ends");
}
/* Reads outside the sample: it sits between guards of full-scale values and
 * holds zeros, so any read past either end would sound. Every mode, pitch,
 * direction, spread, pan, size and sample length, mono and stereo. */
static void check_bounds(void)
{
    static short buf[4096+2*64];
    int sc;unsigned b,k;
    for(k=0;k<sizeof buf/sizeof *buf;k++)buf[k]=32767;
    for(sc=0;sc<400;sc++){
        struct grain_voice v;struct grain_in in;
        unsigned stereo=sc&1,frames=2+rnd()%(sc<200?40:2000),i;
        int l[32],r[32];short *pcm=buf+64;
        for(k=0;k<frames*(stereo?2u:1u);k++)pcm[k]=0;
        for(k=frames*(stereo?2u:1u);k<4096;k++)pcm[k]=32767;
        in=base_in(pcm,frames,stereo);
        grain_init(&v,rnd());grain_trig(&v);
        for(b=0;b<300;b++){
            if(rnd()%8==0){
                in.step=grain_step((int)(rnd()%(110*256)));in.size=rnd()%0x7f01;in.pos=rnd()%0x7f01;
                in.scan=rnd()%0x7f01;in.sprd=rnd()%0x7f01;in.pan=rnd()%2?rnd()%0x7f01:0;in.amnt=(1+rnd()%8)<<8;
                in.dir=rnd()%0x7f01;in.fade=rnd()%0x7f01;in.shap=rnd()%0x7f01;in.mode=(rnd()%3)<<8;
                in.dens=rnd()%0x7f01;in.tempo=3600+rnd()%32401;
            }
            if(rnd()%50==0)grain_trig(&v);
            memset(l,0,sizeof l);memset(r,0,sizeof r);
            grain_block(&v,&in,l,rnd()%2?r:0);
            for(i=0;i<32;i++)if(l[i] || r[i]){CHECK(0,"scenario %d block %u: a read outside the sample (%u frames)",sc,b,frames);b=300;break;}
            for(k=0;k<GR_SLOTS;k++)if(GR_ON(&v,k))CHECK(v.g[k].idx<frames,"cursor %u of %u",v.g[k].idx,frames);
        }
    }
}
/* Full-scale DC through AMNT 7 grains overlapping completely (the most, PAN
 * 0): no wrap. */
static void check_headroom(void)
{
    static short pcm[20000];struct grain_voice v;struct grain_in in;unsigned b,k;int l[32],r[32],peak=0;
    for(k=0;k<20000;k++)pcm[k]=32767;
    in=base_in(pcm,20000,0);in.mode=GR_OSC<<8;in.dens=0;in.fade=0;in.pan=0;
    grain_init(&v,7);grain_trig(&v);
    for(b=0;b<200;b++){
        memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,r);
        for(k=0;k<32;k++){CHECK(l[k]>=0 && r[k]>=0,"wrapped at block %u",b);if(l[k]>peak)peak=l[k];}
        grain_output(l,l);
    }
    CHECK(peak>(1<<29) && peak<0x7fffffff,"peak %d",peak);
    memset(l,0,sizeof l);l[0]=0x20000000;l[1]=-0x20000001;l[2]=0x1000;grain_output(l,r);
    CHECK(r[0]==0x7fffffff && r[1]==(int)0x80000000u && r[2]==0x4000,"output saturation");
}
/* AMNT caps the grains sounding at a block's start, in every mode: at most
 * 7 (a word of 8 plays 7), at most 4 with PAN above 0. */
static void check_amount(void)
{
    static short pcm[50000];struct grain_voice v;struct grain_in in;unsigned b,a,m,n,p,cap,most;int l[32],r[32];
    for(b=0;b<50000;b++)pcm[b]=(short)(rnd()&0x3fff);
    for(p=0;p<2;p++)for(m=0;m<3;m++)for(a=1;a<=8;a++){
        in=base_in(pcm,50000,0);in.mode=m<<8;in.amnt=a<<8;in.dens=m==GR_SYNC?0x7f00:m==GR_OSC?0x1000:0x7f00;
        in.size=0x2000;in.pan=p?0x4000:0;grain_init(&v,a);grain_trig(&v);
        cap=a>GR_MAX?GR_MAX:a;if(p && cap>GR_MAX_PAN)cap=GR_MAX_PAN;most=0;
        for(b=0;b<3000;b++){
            memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,p?r:0);
            n=on_count(&v);CHECK(n<=cap,"mode %u AMNT %u PAN %u: %u grains",m,a,p,n);if(n>most)most=n;
        }
        CHECK(m==GR_SYNC || most==cap,"mode %u AMNT %u PAN %u: at most %u grains, never %u",m,a,p,most,cap);   /* SYNC: its division sets how many overlap */
    }
}
/* PAN going up while seven grains play: the grains past four fade out over
 * GR_CUT samples from the gain they had (no step), and from then on at most
 * four sound; PAN back to 0 lets seven start again. */
static void check_pan_cut(void)
{
    static short pcm[60000];struct grain_voice v,before;struct grain_in in;unsigned b,k,n,cut=0,most=0;int l[32],r[32];
    for(b=0;b<60000;b++)pcm[b]=(short)(rnd()&0x3fff);
    in=base_in(pcm,60000,0);in.mode=GR_OSC<<8;in.dens=0;in.size=0x5000;in.amnt=0x0700;in.fade=0x7f00;
    grain_init(&v,17);grain_trig(&v);
    for(b=0;b<40;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);}
    CHECK(on_count(&v)==7,"seven grains before PAN (%u)",on_count(&v));
    in.pan=0x7f00;before=v;
    memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,r);
    for(k=0;k<GR_SLOTS;k++){
        const struct grain_grain *g=before.g+k,*h=v.g+k;int was,now;
        if(!GR_ON(&before,k) || g->len-g->age<=GR_CUT || h->len!=g->age+GR_CUT)continue;
        cut++;
        CHECK(h->ml==(short)((g->ml*g->wl)>>15) && h->mr==(short)((g->mr*g->wl)>>15),"cut level");
        was=(g->wl*g->ml)>>16;now=(32767*h->ml)>>16;
        CHECK(was-now<=1 && now-was<=1,"cut gain %d -> %d",was,now);
    }
    CHECK(cut==3,"three grains cut (%u)",cut);
    for(b=0;b<GR_CUT/32+2;b++){memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,r);}
    for(b=0;b<2000;b++){
        memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,r);
        n=on_count(&v);CHECK(n<=GR_MAX_PAN,"%u grains with PAN",n);if(n>most)most=n;
    }
    CHECK(most==GR_MAX_PAN,"four grains with PAN (%u)",most);
    in.pan=0;most=0;
    for(b=0;b<200;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);n=on_count(&v);if(n>most)most=n;}
    CHECK(most==GR_MAX,"seven again without PAN (%u)",most);
}
/* OSC: DENS 127 plays one grain after another, frame-exact: rectangular
 * grains (FADE 0) on DC give a constant output, with no gap and no overlap.
 * DENS 64 overlaps two (twice the level of one). */
static void check_osc(void)
{
    static short pcm[5000];struct grain_voice v;struct grain_in in;unsigned b,k,size;int l[32],first=0;
    for(k=0;k<5000;k++)pcm[k]=8192;
    for(size=0;size<=0x2000;size+=0x0800){
        in=base_in(pcm,5000,0);in.mode=GR_OSC<<8;in.dens=0x7f00;in.size=size;in.amnt=0x0800;
        grain_init(&v,3);grain_trig(&v);first=0;
        for(b=0;b<600;b++){
            memset(l,0,sizeof l);grain_block(&v,&in,l,0);
            for(k=0;k<32;k++){if(!first)first=l[k];CHECK(l[k]==first,"OSC 127 size %x: block %u frame %u %d vs %d",size,b,k,l[k],first);}
            CHECK(on_count(&v)<=1,"OSC 127 overlaps");
        }
    }
    in=base_in(pcm,5000,0);in.mode=GR_OSC<<8;in.dens=0x3f80;in.size=0x1000;in.amnt=0x0800;
    grain_init(&v,3);grain_trig(&v);
    for(b=0;b<600;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);if(b>100)CHECK(on_count(&v)==2 || on_count(&v)==1,"OSC 64: %u",on_count(&v));}
    CHECK(l[31]>first,"OSC 64 louder than one grain");
}
/* SYNC: one grain per division of the tempo from the trig, frame-exact.
 * 120 BPM, 1/16 = 6000 frames. */
static void check_sync(void)
{
    static short pcm[5000];struct grain_voice v;struct grain_in in;unsigned b,k,at=0,last=0,count=0,on=0;int l[32];
    for(k=0;k<5000;k++)pcm[k]=8192;
    in=base_in(pcm,5000,0);in.mode=GR_SYNC<<8;in.size=0;in.amnt=0x0100;in.tempo=14400;
    for(in.dens=0;grain_division(in.dens)!=7;in.dens+=0x100){}
    CHECK(grain_div48[7]==12,"1/16 is 12/48 beat");
    grain_init(&v,1);grain_trig(&v);
    for(b=0;b<1000;b++){
        memset(l,0,sizeof l);grain_block(&v,&in,l,0);
        for(k=0;k<32;k++,at++){
            if(l[k] && !on){if(count)CHECK(at-last==6000,"SYNC interval %u",at-last);last=at;count++;}
            on=l[k]!=0;
        }
    }
    CHECK(count==1000*32/6000+1,"SYNC onsets %u",count);
}
/* RAND: DENS 0 plays nothing; the trig starts SCAN over; PAN 0 is mono
 * (L the same with or without R, and R equals L); PAN spreads; DIR. */
static void check_rand(void)
{
    static short pcm[30000];struct grain_voice a,b2;struct grain_in in;unsigned b,k,left=0,right=0,rev=0,fwd=0;
    int l[32],r[32],l2[32];
    for(k=0;k<30000;k++)pcm[k]=(short)((int)(rnd()&0xffff)-32768);
    in=base_in(pcm,30000,0);in.dens=0;grain_init(&a,5);grain_trig(&a);
    for(b=0;b<200;b++){memset(l,0,sizeof l);CHECK(grain_block(&a,&in,l,0)==0,"DENS 0 rendered");for(k=0;k<32;k++)CHECK(!l[k],"DENS 0 sound");}
    in=base_in(pcm,30000,0);in.dens=0x5000;in.sprd=0x4000;in.size=0x3000;
    grain_init(&a,9);grain_init(&b2,9);grain_trig(&a);grain_trig(&b2);
    for(b=0;b<500;b++){
        memset(l,0,sizeof l);memset(r,0,sizeof r);memset(l2,0,sizeof l2);
        grain_block(&a,&in,l,r);grain_block(&b2,&in,l2,0);
        for(k=0;k<32;k++)CHECK(l[k]==r[k] && l[k]==l2[k],"PAN 0 not mono at block %u",b);
    }
    in.pan=0x7f00;in.dir=0x3f80;grain_init(&a,11);grain_trig(&a);
    for(b=0;b<2000;b++){
        memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&a,&in,l,r);
        for(k=0;k<GR_SLOTS;k++)if(GR_ON(&a,k) && a.g[k].age<=32){
            left+=a.bal[k]<0;right+=a.bal[k]>0;rev+=a.g[k].dir<0;fwd+=a.g[k].dir>0;
            CHECK(a.bal[k]>=-32767 && a.bal[k]<=32767,"balance");
        }
    }
    CHECK(left>10 && right>10,"PAN spread both ways %u %u",left,right);
    CHECK(rev*3>fwd && fwd*3>rev,"DIR 50%%: %u reverse, %u forward",rev,fwd);
    in.dir=0;grain_init(&a,13);grain_trig(&a);
    for(b=0;b<500;b++){memset(l,0,sizeof l);grain_block(&a,&in,l,r);for(k=0;k<GR_SLOTS;k++)if(GR_ON(&a,k))CHECK(a.g[k].dir<0,"DIR 0 forward");}
}
/* SCAN moves the playhead at its rate and wraps; a trig starts it over. */
static void check_scan(void)
{
    static short pcm[1000];struct grain_voice v;struct grain_in in;unsigned b;int l[32];
    in=base_in(pcm,1000,0);in.scan=0x6000;                      /* +1.00 */
    grain_init(&v,1);grain_trig(&v);
    for(b=0;b<100;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);}
    CHECK(v.scan_idx==3200%1000,"SCAN +1: %u",v.scan_idx);
    in.scan=0x2000;                                             /* -1.00 */
    for(b=0;b<10;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);}
    CHECK(v.scan_idx==(3200u-320u)%1000u,"SCAN -1: %u",v.scan_idx);
    grain_trig(&v);CHECK(v.scan_idx==0 && v.clock==0,"trig");
}
/* Pitch: a grain on a ramp advances by its step; the window FADE 127 SHAP 64
 * is a triangle (rises, then falls) and FADE 0 is flat. */
static void check_pitch_window(void)
{
    static short pcm[40000];struct grain_voice v;struct grain_in in;unsigned b,k,n=0;int l[32],x[3000];
    for(k=0;k<40000;k++)pcm[k]=(short)(k/2);
    in=base_in(pcm,40000,0);in.mode=GR_OSC<<8;in.dens=0x7f00;in.amnt=0x0100;in.step=grain_step(72<<8);in.size=0;
    grain_init(&v,1);grain_trig(&v);memset(l,0,sizeof l);grain_block(&v,&in,l,0);
    for(k=1;k<32;k++)CHECK(abs((l[k]-l[k-1])-(1<<14))<=2,"octave up: %d",l[k]-l[k-1]);
    in.step=grain_step(60<<8);in.fade=0x7f00;in.shap=0x3f80;in.size=0x1000;
    for(k=0;k<40000;k++)pcm[k]=16384;
    grain_init(&v,1);grain_trig(&v);
    for(b=0;b<90;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);for(k=0;k<32 && n<3000;k++)x[n++]=l[k];}
    k=grain_size(0x1000);
    CHECK(x[0]<x[k/4] && x[k/4]<x[k/2-40] && x[k/2+40]>x[3*k/4] && x[3*k/4]>x[k-40],"triangle window");
    CHECK(abs(x[k/2]-(16384<<14)/2*2)<(16384<<14)/8,"triangle peak %d",x[k/2]);
}
/* The display: one mark per sounding grain, where it reads (1/1024 of the
 * sample) and its balance; the playhead at POS plus SCAN. Long samples too
 * (the 1/1024 without 64-bit arithmetic past 2^22 frames). */
static void check_display(void)
{
    static short pcm[60000];struct grain_voice v;struct grain_in in;unsigned b,k,n,i,left=0,right=0,centre=0;
    unsigned short marks[16];int l[32],r[32];
    in=base_in(pcm,60000,0);in.pan=0x7f00;in.sprd=0x7f00;in.size=0x3000;in.dens=0x7f00;
    grain_init(&v,21);grain_trig(&v);
    for(b=0;b<3000;b++){
        memset(l,0,sizeof l);memset(r,0,sizeof r);grain_block(&v,&in,l,r);
        n=grain_marks(&v,marks);CHECK(n==on_count(&v),"marks %u, grains %u",n,on_count(&v));
        for(k=0,i=0;k<GR_SLOTS;k++){
            const struct grain_grain *g=v.g+k;unsigned pan,want;
            if(!GR_ON(&v,k))continue;
            CHECK(marks[i]&GR_MARK,"mark set");
            CHECK(GR_MARK_AT(marks[i])==(g->idx<<10)/60000u,"mark %u at %u",GR_MARK_AT(marks[i]),g->idx);
            pan=GR_MARK_PAN(marks[i]);want=(unsigned)(16+(v.bal[k]*15)/32767);
            CHECK(pan==want && pan>=1 && pan<=31,"pan %u",pan);
            left+=pan<16;right+=pan>16;centre+=pan==16;i++;
        }
        for(;i<16;i++)CHECK(!marks[i],"unused mark");
    }
    CHECK(left>50 && right>50,"balance both ways %u %u %u",left,right,centre);
    in.pan=0;grain_init(&v,22);grain_trig(&v);
    for(b=0;b<300;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);grain_marks(&v,marks);
        for(k=0;k<16;k++)CHECK(!marks[k] || GR_MARK_PAN(marks[k])==16,"PAN 0 centred");}
    in=base_in(pcm,60000,0);in.pos=0x3f80;in.scan=0x6000;grain_init(&v,1);grain_trig(&v);
    memset(l,0,sizeof l);grain_block(&v,&in,l,0);
    CHECK(grain_playhead(&v,&in)==(30000u+32u)%60000u,"playhead %u",grain_playhead(&v,&in));
    v.on=1;v.g[0].idx=4999999;v.frames=5000000;
    grain_marks(&v,marks);CHECK(GR_MARK_AT(marks[0])>=1020,"long sample end %u",GR_MARK_AT(marks[0]));
    v.g[0].idx=0;grain_marks(&v,marks);CHECK(GR_MARK_AT(marks[0])==0,"long sample start");
}
/* The start limit (spawns): never more new grains in a block; OSC with DENS
 * 0 fills AMNT over a few blocks, and from then on no block renders more than
 * AMNT grains plus the limit (the bursts of ending and starting grains are
 * spread). Every mode keeps AMNT. */
static void check_spawns(void)
{
    static short pcm[40000];struct grain_voice v;struct grain_in in;unsigned b,m,n,most=0,on;int l[32];
    for(b=0;b<40000;b++)pcm[b]=(short)(rnd()&0x3fff);
    in=base_in(pcm,40000,0);in.mode=GR_OSC<<8;in.dens=0;in.size=0x1000;in.amnt=0x0800;in.spawns=2;in.fade=0x7f00;
    grain_init(&v,3);grain_trig(&v);
    for(b=0;b<4;b++){memset(l,0,sizeof l);grain_block(&v,&in,l,0);CHECK(v.spawned<=2,"spawned %u",v.spawned);}
    CHECK(on_count(&v)==GR_MAX,"OSC DENS 0: 7 grains after 4 blocks (%u)",on_count(&v));
    for(b=0;b<3000;b++){
        memset(l,0,sizeof l);n=grain_block(&v,&in,l,0);
        CHECK(v.spawned<=2,"spawned %u",v.spawned);if(n>most)most=n;
    }
    CHECK(most<=10,"OSC DENS 0 bursts: %u grains rendered in a block",most);
    for(m=0;m<3;m++){
        in=base_in(pcm,40000,0);in.mode=m<<8;in.dens=0x7f00;in.size=0;in.amnt=0x0800;in.spawns=1;
        grain_init(&v,m+9);grain_trig(&v);
        for(b=0;b<2000;b++){
            memset(l,0,sizeof l);grain_block(&v,&in,l,0);on=on_count(&v);
            CHECK(v.spawned<=1 && on<=GR_MAX,"mode %u: %u started, %u on",m,v.spawned,on);
        }
    }
    in.spawns=0;grain_init(&v,1);grain_trig(&v);
    for(b=0;b<50;b++){memset(l,0,sizeof l);CHECK(!grain_block(&v,&in,l,0),"spawns 0 starts nothing");}
}
int main(void)
{
    check_tables();check_bounds();check_headroom();check_amount();check_pan_cut();check_osc();check_sync();
    check_rand();check_scan();check_pitch_window();check_display();check_spawns();
    if(failures){printf("%d failures\n",failures);return 1;}
    printf("ok\n");return 0;
}
