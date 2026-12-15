/* SPDX-License-Identifier: GPL-2.0-or-later
 * Performance FX page 2 (MASHUP): the engine on the host, against Beat
 * Repeat's ring. No firmware or instrument access.
 *
 *  - keys: page 2's mapping to MASHUP's lengths, REV and HALF, the length
 *    that counts and the other one, FUNC's latch and a latched key's press,
 *    the knobs turning only while a key is on and back to neutral for the
 *    next effect once the last key goes (the tail keeps the turned ones),
 *    STEP shown and turning only while PITCH plays,
 *    and the name shown: the effect, then the modifiers it takes;
 *  - idle: with no key the block is the native mix, bit for bit, and the
 *    ring records it;
 *  - repeat: 1/16 held while playing starts on the next 16th, repeats the
 *    16th before it bit for bit (after the 64-frame entry and seam blends),
 *    lasts exactly a 16th a pass, and returns to the live mix on the 16th
 *    after the release, bit for bit after the blend;
 *  - replacement: a run that skips the native mix whenever mu_can_replace()
 *    says so (pcm then holds garbage) gives the same output as one that never
 *    does, through random key changes on every page-4 key;
 *  - no clicks: with a sine in, random keys, latches, knobs and the arrows'
 *    sets (CRUSH left neutral; the knobs reset after each last key
 *    and jump to a set when an arrow comes in, FILTER switching on and
 *    across) never jump by more than half the amplitude in one
 *    frame, and every ring read stays inside the ring;
 *  - the output's checksum, which tests/test_st_perffx_mashup.py compares
 *    with a build that renders every frame one by one (MU_FRAME_BY_FRAME),
 *    so the rendering by runs and the copy fast path give the same frames.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define BR_PORTABLE 1
static int bounds_ok=1;
#define MU_ASSERT(c) do{if(!(c))bounds_ok=0;}while(0)
#include "../mods/perffx-st/beat-repeat/engine.c"
#include "../mods/perffx-st/mashup/mashup.c"

br_u32 br_irq_lock(void){return 0;}
void br_irq_unlock(br_u32 s){(void)s;}
static signed char kit_sets[MU_ARROWS*MU_KNOBS];      /* one Kit's arrow sets (kitsets.c on the unit) */
static unsigned touched;
signed char *mu_kit_sets(void){return kit_sets;}
void mu_kit_touch(const signed char *set){(void)set;touched++;}

static br_s32 history[2*BR_CAPACITY];
static struct br_engine ring;
#define TEMPO 14400u            /* 120 BPM: a 16th is 6000 frames */
#define UNITS (2u*TEMPO/BR_BLOCK)   /* grid units a frame */
static int failures;
static br_u32 checksum=2166136261u;
static void sum(const br_s32 *a,br_u32 n){for(br_u32 i=0;i<n;i++){checksum^=(br_u32)a[i];checksum*=16777619u;}}
#define CHECK(c,...) do{if(!(c)){printf("FAIL %s:%d ",__FILE__,__LINE__);printf(__VA_ARGS__);printf("\n");failures++;return;}}while(0)

static br_s32 noise(br_u32 frame,br_u32 side)
{
    br_u32 n=frame*0x19660du+0x3c6ef35fu+side*0x41414141u;
    n^=n<<13;n^=n>>17;n^=n<<5;return (br_s32)(n&0xffffff00u);
}
static br_s32 sine(br_u32 frame,br_u32 side){return (br_s32)(1073741824.0*sin((frame+side*7)*0.0576));}
static void reset(void)
{
    memset(history,0,sizeof history);
    br_engine_init(&ring,history,history);
    mu_init();
    for(int i=0;i<(int)(MU_ARROWS*MU_KNOBS);i++)kit_sets[i]=(signed char)mu_knob_def[i%MU_KNOBS];
}
static br_u32 phase_of(br_u32 frame){return (br_u32)(((unsigned long long)frame*UNITS)%BR_GRID_BAR);}
/* One block at frame: the native mix in (or garbage when replaced), out. */
static int block(br_u32 frame,br_s32 *out,br_s32 (*signal)(br_u32,br_u32),int allow_replace)
{
    br_s32 pcm[64];
    int native=!(allow_replace && mu_can_replace());
    for(int i=0;i<32;i++)for(int c=0;c<2;c++)
        pcm[2*i+c]=native?signal(frame+i,c):(br_s32)0x5a5a5a5a;
    if(mu_engaged())mu_block(&ring,pcm,native,phase_of(frame),TEMPO);
    else{                       /* Beat Repeat's capture, as module.c does when MASHUP sleeps */
        br_copy_block(ring.history+2*ring.write,pcm);
        ring.write=ring.write+BR_BLOCK>=BR_CAPACITY?ring.write+BR_BLOCK-BR_CAPACITY:ring.write+BR_BLOCK;
        if(ring.valid<BR_CAPACITY)ring.valid+=BR_BLOCK;
        mu_recorded(&ring);
    }
    memcpy(out,pcm,sizeof pcm);
    return native;
}

static void test_keys(void)
{
    br_u32 k;
    reset();
    mu_press(11);                                   /* trig 12: 1/8 */
    k=mu_engine()->keys;
    CHECK((k>>8&255u)==1u<<2 && (br_s32)(k>>16&15u)-1==2 && (br_s32)(k>>20&15u)-1==-1,"1/8 %08x",k);
    mu_press(14);                                   /* trig 15: 1/32 counts, 1/8 is the other */
    k=mu_engine()->keys;
    CHECK((br_s32)(k>>16&15u)-1==4 && (br_s32)(k>>20&15u)-1==2,"1/32+1/8 %08x",k);
    mu_release(14);
    k=mu_engine()->keys;
    CHECK((br_s32)(k>>16&15u)-1==2 && (br_s32)(k>>20&15u)-1==-1,"back to 1/8 %08x",k);
    mu_press(9);mu_press(12);mu_press(8);mu_press(15);  /* 1/2 bar, triplet, REV, HALF */
    k=mu_engine()->keys;
    CHECK((k>>8&255u)==((1u<<0)|(1u<<2)|(1u<<5)|(1u<<6)|(1u<<7)),"lengths %08x",k);
    CHECK(mu_latch()==5 && mu_physical()==0 && mu_latched()==0x9b00u,"latch %x",mu_latched());
    CHECK(mu_press(8)==1 && !(mu_on()>>8&1u),"unlatch");
    mu_clear();
    CHECK(mu_engine()->keys==MU_PACK(0,0,-1,-1) && !mu_on(),"clear");
    CHECK(mu_turn(0,5)==0 && mu_knob_value(0)==0,"no key, no knobs");
    mu_press(13);
    CHECK(mu_turn(0,300)==1 && mu_knob_value(0)==100 && mu_turn(0,1)==0,"filter clamp");
    CHECK((mu_engine()->knobs0&255u)==96u,"bend stays 0 %08x",mu_engine()->knobs0);
    CHECK(mu_turn(1,30)==1 && (mu_engine()->knobs0>>16&255u)==30,"crush");
    mu_release(13);             /* the last key: the tail keeps the knobs, the next effect starts neutral */
    CHECK((mu_engine()->knobs0>>16&255u)==30 && mu_knob_value(0)==0 && mu_knob_value(1)==0,"reset %08x",mu_engine()->knobs0);
    mu_press(13);
    CHECK((mu_engine()->knobs0&0xffffffu)==96u+(100u<<8) && mu_engine()->knobs1>>24==1u,"neutral %08x",mu_engine()->knobs0);
    CHECK(mu_knob_used(0) && mu_knob_used(5) && !mu_knob_used(2) && !mu_knob_used(6) && mu_turn(2,2)==0,"STEP hidden on a plain repeat");
    mu_press(4);                /* PITCH DOWN on the 1/16: STEP acts */
    CHECK(mu_knob_used(2) && mu_turn(2,2)==1 && mu_knob_value(2)==3,"STEP with PITCH");
    mu_press(0);                /* SCRAMBLE ignores PITCH */
    CHECK(!mu_knob_used(2) && mu_knob_value(2)==3,"STEP hidden under SCRAMBLE");
    mu_clear();
    mu_press(5);                /* PITCH UP alone needs a length; ROLL gives it one */
    CHECK(!mu_knob_used(2),"STEP hidden without a length");
    mu_press(6);
    CHECK(mu_knob_used(2),"STEP with PITCH on ROLL");
    mu_clear();
    touched=0;                  /* the arrows: a set shown alone is edited, an effect plays it and keeps its turns */
    mu_arrow(1,1);
    CHECK(mu_set()==1 && mu_knob_used(2) && mu_turn(0,-40)==1 && kit_sets[MU_KNOBS]==-40 && touched==1,"edit DOWN's set");
    mu_press(13);
    CHECK(((mu_engine()->knobs0>>8&255u)==60u) && mu_set()==1,"plays DOWN's set %08x",mu_engine()->knobs0);
    mu_arrow(1,0);
    CHECK(mu_turn(3,-50)==1 && kit_sets[MU_KNOBS+3]==50 && (mu_engine()->knobs1&255u)==50u,"turned into the set");
    mu_release(13);
    CHECK(kit_sets[MU_KNOBS]==-40 && mu_knob_value(0)==0 && mu_set()<0,"the set stays, the free knobs reset");
    mu_clear();
    {                           /* the name: the effect, then only the modifiers it takes */
        static const struct {br_u32 keys[4];const char *effect,*mods;} names[]={
            {{1+0,1+13},"SCRAMBLE","1/16"},
            {{1+1,1+8,1+15},"SCRAMBLE 8",""},
            {{1+4,1+11,1+8},"PITCH DOWN","1/8 REV"},
            {{1+4,1+5,1+14},"WARBLE","1/32"},
            {{1+10,1+13},"REPEAT","1/16 1/4"},
            {{1+12,1+15},"REPEAT","1/8T HALF"},
            {{1+6,1+5,1+8},"ROLL","PITCH UP REV"},
            {{1+7,1+8,1+13},"BACKSPIN","REV"},
            {{1+8,1+15},"REVERSE","HALF"},
            {{1+15},"HALF TIME",""},
            {{1+4},"PITCH DOWN","NEEDS LENGTH"}};
        for(br_u32 n=0;n<sizeof names/sizeof names[0];n++){
            for(br_u32 j=0;j<4 && names[n].keys[j];j++)mu_press(names[n].keys[j]-1);
            CHECK(!strcmp(mu_shown(),names[n].effect) && !strcmp(mu_modifiers(),names[n].mods),
                  "name %u: %s | %s",n,mu_shown(),mu_modifiers());
            mu_clear();
        }
        CHECK(!mu_shown(),"no key, no name");
    }
    printf("keys: page 2 lengths, REV, HALF, the length that counts and the other, latch and unlatch, knob limits, knobs neutral after the last key, STEP only with PITCH, names\n");
}

static void test_idle_and_repeat(void)
{
    static br_s32 out[64*3000];
    br_u32 frame=0,b,press=0,release=0,start=0,stop=0;
    reset();
    for(b=0;b<3000;b++,frame+=32){
        if(b==1000){mu_press(13);press=frame;}       /* trig 14: 1/16 */
        if(b==1700){mu_release(13);release=frame;}
        block(frame,out+64*b,noise,0);
    }
    sum(out,64u*3000u);
    for(frame=0;frame<press;frame++)
        CHECK(out[2*frame]==noise(frame,0) && out[2*frame+1]==noise(frame,1),"idle frame %u",frame);
    for(frame=0;frame<press;frame++)
        CHECK(history[2*frame]==noise(frame,0),"ring frame %u",frame);
    start=(press+5999)/6000*6000;                    /* the next 16th */
    stop=(release+5999)/6000*6000;
    for(frame=press;frame<start;frame++)
        CHECK(out[2*frame]==noise(frame,0),"before the 16th %u",frame);
    for(frame=start;frame<stop;frame++){
        br_u32 o=(frame-start)%6000u;
        if(o<MU_XF)continue;                         /* entry and seam blends */
        CHECK(out[2*frame]==noise(start-6000+o,0) && out[2*frame+1]==noise(start-6000+o,1),
              "repeat frame %u (pass %u, %u)",frame,(frame-start)/6000,o);
    }
    for(frame=stop+MU_XF;frame<3000u*32;frame++)
        CHECK(out[2*frame]==noise(frame,0) && out[2*frame+1]==noise(frame,1),"after release %u",frame);
    printf("repeat: idle bit for bit, 1/16 from the next 16th, exact passes of 6000 frames, live again after the release\n");
}

static br_u32 rng=0x1234567u;
static br_u32 rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
/* Random page-4 play: presses, releases, FUNC latches, knob turns. */
static void play(br_u32 b,int knobs)
{
    br_u32 r=rand32();
    if(b%40)return;
    if(r%5==0)mu_latch();
    else if(r%5==1){br_u32 on=mu_on();for(br_u32 k=0;k<16;k++)if(on>>k&1u){mu_release(k);if(mu_latched()>>k&1u)mu_press(k);}}
    else{
        br_u32 k=(r>>8)%16u;
        if(mu_physical()>>k&1u)mu_release(k);else mu_press(k);
    }
    if(knobs && (r>>4)%5==0){                       /* an arrow: its set shown, or switched in while an effect plays */
        br_u32 a=(r>>12)%MU_ARROWS;
        mu_arrow(a,!(mu_arrows()>>a&1u));
    }
    if(knobs && (r>>16)%3==0){
        static const br_u32 turn[]={0,2,3,4,5};     /* FILTER, STEP, GATE, REV CHANCE, MIX */
        br_u32 knob=turn[(r>>20)%5u];
        mu_turn(knob,(br_s32)((r>>24)%41u)-20);
    }
}

static void test_replacement(void)
{
    static br_s32 a[64*6000],c[64*6000];
    br_u32 b,frame,replaced=0,i;
    for(int pass=0;pass<2;pass++){
        reset();rng=0x9e3779b9u;
        for(b=0,frame=0;b<6000;b++,frame+=32){
            play(b,0);
            if(!block(frame,(pass?c:a)+64*b,noise,pass))replaced++;
        }
        mu_clear();
    }
    sum(a,64u*6000u);
    CHECK(replaced>200,"only %u replaced blocks",replaced);
    for(i=0;i<64u*6000u;i++)CHECK(a[i]==c[i],"replacement differs at frame %u",i/2);
    printf("replacement: %u of 6000 blocks skip the native mix; output identical to a run that never does\n",replaced);
}

static void test_clicks(void)
{
    static br_s32 out[64*20000];
    br_u32 b,frame,i;
    br_s32 worst=0;
    reset();rng=0x2468aceu;
    for(b=0,frame=0;b<20000;b++,frame+=32){
        play(b,1);
        block(frame,out+64*b,sine,1);
    }
    sum(out,64u*20000u);
    for(i=2;i<64u*20000u;i++){
        br_s32 d=out[i]-out[i-2];
        if(d<0)d=-d;
        if(d>worst)worst=d;
    }
    CHECK(bounds_ok,"an engine check failed: a ring read left the ring, or the steady block's state word went stale");
    CHECK(worst<=536870912,"a jump of %d (amplitude 1073741824)",worst);
    printf("clicks: 20000 blocks of random keys, latches, knobs and arrow sets; largest step %.3f of the amplitude; ring reads in bounds\n",
           worst/1073741824.0);
}

int main(void)
{
    test_keys();
    test_idle_and_repeat();
    test_replacement();
    test_clicks();
    printf("checksum %08x\n",checksum);
    if(failures){printf("%d failures\n",failures);return 1;}
    printf("PASS: Performance FX page 2 (MASHUP) engine\n");
    return 0;
}
