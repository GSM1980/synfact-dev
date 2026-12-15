/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "engine.h"

void br_control_init(struct br_control *s)
{
    s->command=0;
    s->quarter=24000;
}

br_u32 br_quarter_frames(br_u32 bpm120)
{
    if(bpm120<3600 || bpm120>36000)bpm120=14400;
    return 345600000u/bpm120;
}

br_u32 br_grid_phase(br_u32 now,br_u32 deadline,br_u32 step,br_u32 tick,
                     br_u32 ticks_per_step,br_u32 bpm120)
{
    /* Step and tick refer to the upcoming sequencer interrupt. The audio
     * frame can straddle it. Signed subtraction also covers clock wrap. */
    br_s32 remaining=(br_s32)(deadline-now);
    if(bpm120<3600 || bpm120>36000 || tick>=ticks_per_step ||
       remaining<-(br_s32)(2*bpm120) || remaining>(br_s32)(BR_GRID_TICK+2*bpm120))
        return BR_GRID_FREE;
    br_u32 ticks=(step*ticks_per_step+tick)%96u;
    br_s32 phase=(br_s32)(ticks*BR_GRID_TICK)-remaining;
    if(phase<0)phase+=BR_GRID_BAR;
    if(phase>=(br_s32)BR_GRID_BAR)phase-=BR_GRID_BAR;
    return (br_u32)phase;
}
