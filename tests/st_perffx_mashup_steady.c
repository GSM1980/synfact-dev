/* SPDX-License-Identifier: GPL-2.0-or-later
 * ColdFire probe for MASHUP's steady block (mods/perffx-st/mashup/steady.s):
 * random play on page 2, playing and stopped, with tempo changes and
 * replacement blocks, through mu_block. tests/test_st_perffx_mashup_steady.py
 * builds it three times (the assembly, steady() in C, and frame by frame)
 * and requires the same checksum of every output frame and of the engine's
 * state after every block.
 */
#include "../mods/perffx-st/mashup/mashup.h"

static br_s32 history[2*BR_CAPACITY];
static struct br_engine ring;
static signed char kit_sets[MU_ARROWS*MU_KNOBS];
signed char *mu_kit_sets(void){return kit_sets;}
void mu_kit_touch(const signed char *set){(void)set;}
extern br_u32 mu_steady_hits;      /* mashup.c, with MU_COUNT_STEADY */

static br_u32 rng,sum;
static br_s32 pcm[64];
static br_u32 returned,kinds[10];   /* steady blocks by voice (forwards, REV, HALF, both, HALF TIME), x2 stopped */
static br_u32 rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void add(br_u32 v){sum^=v;sum*=16777619u;}
static br_s32 noise(br_u32 frame,br_u32 side)
{
    br_u32 n=frame*0x19660du+0x3c6ef35fu+side*0x41414141u;
    n^=n<<13;n^=n>>17;n^=n<<5;return (br_s32)(n&0xffffff00u);
}
/* Presses, releases, latches, arrows and knob turns, now and then. */
static void play(br_u32 b)
{
    br_u32 r=rand32(),k;
    if(b%97)return;
    if((r>>28)==0){                     /* REV and HALF together, now and then */
        if(!(mu_physical()>>8&1u))mu_press(8);
        if(!(mu_physical()>>15&1u))mu_press(15);
    }else if(r%7==0)mu_latch();
    else if(r%7==1){br_u32 on=mu_on();for(k=0;k<16;k++)if(on>>k&1u){mu_release(k);if(mu_latched()>>k&1u)mu_press(k);}}
    else{
        k=(r>>8)%16u;
        if(mu_physical()>>k&1u)mu_release(k);else mu_press(k);
    }
    if((r>>4)%7==0){
        br_u32 a=(r>>12)%MU_ARROWS;
        mu_arrow(a,!(mu_arrows()>>a&1u));
    }
    if((r>>16)%4==0){
        static const br_u32 turn[]={0,1,2,3,4,5};
        mu_turn(turn[(r>>20)%6u],(br_s32)((r>>24)%41u)-20);
    }
}

/* blocks (0: 12000) of random play from seed; returns the checksum. */
br_u32 mu_steady_run(br_u32 seed,br_u32 blocks)
{
    static const br_u32 tempi[]={14400,14400,14400,9000,21000,36000,3600,2000};
    br_u32 b,i,frame=0,units=0,tempo=14400,playing=1,phase=0;

    const struct mu_engine *e=mu_engine();
    rng=seed|1u;sum=2166136261u;
    br_engine_init(&ring,history,history);
    mu_init();
    for(i=0;i<MU_ARROWS*MU_KNOBS;i++)kit_sets[i]=(signed char)mu_knob_def[i%MU_KNOBS];
    if(!blocks)blocks=12000;
    for(b=0;b<blocks;b++,frame+=BR_BLOCK){
        int native;
        if(b%1500==0){                  /* a tempo, playing or stopped */
            br_u32 r=rand32();
            tempo=tempi[r%8u];
            playing=(r>>8)%3u!=0;
            units=(tempo<3600 || tempo>36000?14400:tempo)*2u/BR_BLOCK;
        }
        play(b);
        native=!mu_can_replace();
        for(i=0;i<32;i++){
            pcm[2*i]=native?noise(frame+i,0):(br_s32)0x5a5a5a5a;
            pcm[2*i+1]=native?noise(frame+i,1):(br_s32)0x5a5a5a5a;
        }
        if(mu_engaged()){
            br_u32 before=mu_steady_hits,kind=e->cur.type==2?4u:(br_u32)(e->cur.rev?1:0)+(e->cur.half?2u:0u);
            br_u32 r=(br_u32)mu_block(&ring,pcm,native,playing?phase:BR_GRID_FREE,tempo);
            if(mu_steady_hits!=before)kinds[kind+(playing?0u:5u)]++;
            add(r);returned=r;
        }else{
            br_copy_block(ring.history+2*ring.write,pcm);
            ring.write=ring.write+BR_BLOCK>=BR_CAPACITY?ring.write+BR_BLOCK-BR_CAPACITY:ring.write+BR_BLOCK;
            if(ring.valid<BR_CAPACITY)ring.valid+=BR_BLOCK;
            mu_recorded(&ring);
        }
        phase=(phase+units*BR_BLOCK)%BR_GRID_BAR;
        for(i=0;i<64;i++)add((br_u32)pcm[i]);
        add(e->applied);add((br_u32)e->ph);add((br_u32)e->gnext);add((br_u32)e->cur.o);add(e->cur.pos);
        add(e->cur.frac);add((br_u32)e->cur.rate);add((br_u32)e->last_l);add((br_u32)e->out_r);
        add(e->gap);add(e->recorded);add(ring.write);add(ring.valid);
    }
    mu_clear();
    return sum;
}
br_u32 mu_steady_count(br_u32 unused){(void)unused;return mu_steady_hits;}
/* For a failing seed: word i of the engine's state (i < 103), then of the
 * last block's output; 167: what mu_block returned, 168 and 169: the
 * ring's write and valid, 170..179: steady blocks by voice, playing then
 * stopped; after mu_steady_run(seed, blocks). */
br_u32 mu_steady_peek(br_u32 i)
{
    const br_u32 *w=(const br_u32 *)mu_engine();
    if(i==167u)return returned;
    if(i==168u)return ring.write;
    if(i==169u)return ring.valid;
    if(i>=170u && i<180u)return kinds[i-170u];
    return i<103u?w[i]:(br_u32)pcm[(i-103u)%64u];
}
