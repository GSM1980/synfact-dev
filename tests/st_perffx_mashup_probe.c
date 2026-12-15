/* SPDX-License-Identifier: GPL-2.0-or-later
 * ColdFire probe for Performance FX page 4 (MASHUP): puts the engine in a
 * playing state, then one call renders one block (tools/bench_st_perffx_mashup.py).
 */
#include "../mods/perffx-st/mashup/mashup.h"


#define TEMPO 14400u            /* 120 BPM: a 16th is 6000 frames */
#define FILLED 196608u          /* frames of signal behind the write cursor */
static br_s32 history[2*BR_CAPACITY];
static struct br_engine ring;
static br_u32 frame;
br_s32 mu_probe_pcm[64];
static signed char kit_sets[MU_ARROWS*MU_KNOBS];
signed char *mu_kit_sets(void){return kit_sets;}
void mu_kit_touch(const signed char *set){(void)set;}

static br_s32 signal(br_u32 at,br_u32 side)
{
    br_u32 n=at*0x19660du+0x3c6ef35fu+side*0x41414141u;
    n^=n<<13;n^=n>>17;n^=n<<5;return (br_s32)(n&0xffffff00u);
}
#define UNITS (2u*TEMPO/BR_BLOCK)   /* grid units a frame */
static br_u32 phase(void){return frame%(BR_GRID_BAR/UNITS)*UNITS;}
static void block(int native)
{
    br_u32 i;
    if(native)for(i=0;i<64;i++)mu_probe_pcm[i]=signal(frame+i/2,i&1);
    mu_block(&ring,mu_probe_pcm,native,phase(),TEMPO);
    frame+=BR_BLOCK;
}

/* Cases: 0 a key held before its 16th (live), 1 a 1/16 repeat, 2 the same
 * repeat as a replacement block, 3 PITCH DOWN on 1/8, 4 SCRAMBLE, 5 BACKSPIN,
 * 6 HALF TIME, 7 1/16 with FILTER, CRUSH and MIX 70, 8 REV on 1/16 (a reverse
 * slice), 9 the block in which a 1/16 starts (crossfade and ramp). */
br_u32 mu_probe_prepare(br_u32 c)
{
    br_u32 i,n;
    struct mu_engine *e=mu_engine();
    br_engine_init(&ring,history,history);
    for(i=0;i<2*FILLED;i++)history[i]=signal(i/2,i&1);
    ring.write=FILLED;ring.valid=FILLED;
    frame=FILLED;
    mu_init();
    switch(c){
    case 0:case 9:mu_press(13);break;
    case 1:case 2:case 7:mu_press(13);break;
    case 3:mu_press(11);mu_press(4);break;
    case 4:mu_press(0);break;
    case 5:mu_press(7);break;
    case 6:mu_press(15);break;
    case 8:mu_press(13);mu_press(8);break;
    }
    if(c==7){mu_turn(0,30);mu_turn(1,50);mu_turn(5,-30);}
    if(c==0 || c==9){           /* up to the block before the 16th */
        while(1){
            block(1);
            if(e->ph>=(br_s32)BR_BLOCK && e->ph<2*(br_s32)BR_BLOCK)break;
        }
        if(c==9)block(1);
        return (br_u32)e->ph;
    }
    for(n=0;n<2000;n++){        /* steady: past the start, no 16th in the next block */
        block(1);
        if(n>400 && !e->xf && e->w==MU_XF && e->ph>=4*(br_s32)BR_BLOCK)break;
    }
    if(c==2 && !mu_can_replace())return 0xbad;
    return e->applied;
}
br_u32 mu_probe_block(br_u32 native)
{
    mu_block(&ring,mu_probe_pcm,(int)native,phase(),TEMPO);
    frame+=BR_BLOCK;
    return 0;
}
