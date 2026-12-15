/* SPDX-License-Identifier: GPL-2.0-or-later
 * Main repeat: capture USB MAIN and replace physical main while latched.
 * The native output gate lasts one IRQ only.
 */
#include <syntakt/output.h>
#include <syntakt/high-ram.h>
#include "module.h"
#include "../mashup/mashup.h"
#ifndef BR_NATIVE
#define BR_BPM (*(const volatile br_u32 *)0x402d7360u)
#endif
#define BR_BUFFER_BYTES (2u * BR_CAPACITY * sizeof(br_s32))
_Static_assert(ST_HIGH_RAM_PERFFX >= ST_HIGH_RAM_UPPER &&
               ST_HIGH_RAM_PERFFX + BR_BUFFER_BYTES <= ST_HIGH_RAM_PERFFX_TAKE &&
               ST_HIGH_RAM_PERFFX_TAKE + BR_BUFFER_BYTES <= ST_HIGH_RAM_PERFFX_END &&
               ST_HIGH_RAM_PERFFX_END <= ST_HIGH_RAM_END, "Beat Repeat MAIN DDR windows overlap");

/* OS 1.42 MAIN musical clock and upcoming master tick (MACHINE-REFERENCE.md). */
#define BR_PLAYING (*(const volatile br_u32 *)0x43bd83bcu)
#define BR_FRAME_TIME (*(const volatile br_u32 *)0x800046ecu)
#define BR_TICK_DEADLINE (*(const volatile br_u32 *)0x800046e8u)
#define BR_MASTER_STEP (*(const volatile unsigned short *)0x43bd83c0u)
#define BR_MASTER_TICK (*(const volatile unsigned char *)0x43bd83c2u)
#define BR_MASTER_SCALE (*(const volatile unsigned char *)0x43bd8468u)
#define BR_SCALE_TICKS ((const br_u32 *)0x401dac58u)
#define BR_SCALE_COUNT 7u

extern br_u32 br_irq_lock(void);
extern void br_irq_unlock(br_u32);
/* Once a block: compiled for size, as MASHUP's (I-cache misses cost more
 * than the instructions saved). */
#if defined(__GNUC__) && !defined(__clang__)
#define BR_GLUE
#else
#define BR_GLUE
#endif
extern void br_sink32(br_s32 *,const br_s32 *);
extern void br_publish32(br_s32 *,const br_s32 *);
/* Global, with the module's own names: hot.s (br_hot_*) reads them to
 * tell an idle block before any C runs. */
struct br_engine br_engine_state;
#define engine br_engine_state
/* Global: hot.s calls it for a steady frozen MASHUP voice (br_hot_begin). */
void (*br_replace_output)(void);
#define replace_output br_replace_output
unsigned char br_output_only,br_history_gap;
#define output_only br_output_only
#define history_gap br_history_gap
br_u32 br_physical_active;
#define physical_active br_physical_active
/* Idle blocks are recorded only while this is set (br_record): Performance
 * FX open. */
unsigned char br_recording;
/* Global too: hot.s saves and restores it (br_hot_begin, br_hot_output). */
unsigned char br_physical_saved;
#define physical_saved br_physical_saved
BR_GLUE static br_u32 grid_phase(br_u32 *bpm120)
{
    br_u32 sr=br_irq_lock();
    br_u32 playing=BR_PLAYING,now=BR_FRAME_TIME,deadline=BR_TICK_DEADLINE;
    br_u32 step=BR_MASTER_STEP,tick=BR_MASTER_TICK,scale=BR_MASTER_SCALE,tempo=BR_BPM;
    br_irq_unlock(sr);
    *bpm120=tempo;
    return playing==1 && scale<BR_SCALE_COUNT?
        br_grid_phase(now,deadline,step,tick,BR_SCALE_TICKS[scale],tempo):BR_GRID_FREE;
}
static void snapshot_grid(void)
{
    br_u32 tempo,phase=grid_phase(&tempo);
    engine.grid_tempo=tempo;
    engine.grid_phase=phase;
}
/* MASHUP plays the ring when Beat Repeat's own engine has nothing on or
 * fading (Performance FX no longer starts its pads, so it never has). */
static int mashup_turn(void)
{
    return mu_engaged() && !(engine.command&BR_MODE_MASK) && !engine.active && !engine.fade;
}

BR_GLUE void br_audio(br_s32 *pcm)
{
    br_u32 command=engine.command,mode=command&BR_MODE_MASK;
    if(mashup_turn() && engine.history){
        br_u32 tempo,phase=grid_phase(&tempo);
        /* Beat Repeat's next gesture starts after any block MASHUP left out. */
        if(!mu_block(&engine,pcm,!output_only,phase,tempo))history_gap=1;
        return;
    }
    /* Read the clock only when the audio engine is about to reconfigure. */
    if(mode && br_engine_pending(&engine,command,engine.settings,engine.division) && engine.history)
        snapshot_grid();
    if(output_only){
        history_gap=1;
        mu_unrecorded();
        br_engine_replay(&engine,pcm);
        return;
    }
    if(!br_recording && !mode && !engine.active && !engine.fade && command==engine.applied){
        /* Not recording and nothing left to play: the ring waits. br_record
           starts it over, so no gap is kept (hot.s then returns at once). */
        history_gap=0;
        mu_forget();
        return;
    }
    if(history_gap){
        /* A new gesture may only use the contiguous audio after the gap. */
        engine.valid=0;
        history_gap=0;
    }
    br_engine_process(&engine,pcm);
    if(engine.history)mu_recorded(&engine);
}
BR_GLUE void br_physical_begin(void)
{
    br_u32 command=engine.command,selection=command&BR_MODE_MASK;
    output_only=0;
    if(mashup_turn() && engine.history){
        physical_saved=ST_OUTPUT_INT_TO_MAIN;
        physical_active=1;ST_OUTPUT_INT_TO_MAIN=0;
        /* A steady frozen MASHUP voice needs no native mix (mu_can_replace). */
        if(replace_output && mu_can_replace()){output_only=1;replace_output();}
        return;
    }
    if(engine.history && (engine.active || engine.fade ||
       (selection && br_engine_pending(&engine,command,engine.settings,engine.division)))){
        physical_saved=ST_OUTPUT_INT_TO_MAIN;
        physical_active=1;ST_OUTPUT_INT_TO_MAIN=0;
        /* Entry, release and a new gesture require real live PCM. Length
         * changes within the same gesture reuse its frozen endpoint. */
        if(replace_output && engine.active && selection && selection<BR_EFFECT_COUNT &&
           !(selection==BR_INSTANT && engine.position==engine.length) &&
           (command&BR_EPOCH_MASK)==engine.epoch){
            output_only=1;
            replace_output();
        }
    }
}
/* Also subscribed at IRQ exit: an early native path that skipped the mixer
 * must never leave the runtime setting muted for the next block/UI task. */
void br_physical_restore(void)
{
    if(physical_active){ST_OUTPUT_INT_TO_MAIN=physical_saved;physical_active=0;}
}
BR_GLUE void br_physical_output(br_s32 *codec,const br_s32 *pcm)
{
    if(!physical_active)return;
    br_physical_restore();
    if(output_only)br_publish32(codec,pcm);
    else br_sink32(codec,pcm);
}
/* UI task, every tick. Turning recording on starts the ring over: Beat
 * Repeat's window and MASHUP's history restart from the next block. */
void br_record(int on)
{
    if(on && !br_recording){
        br_u32 sr=br_irq_lock();
        history_gap=1;
        mu_forget();
        br_recording=1;
        br_irq_unlock(sr);
    }else if(!on)br_recording=0;
}
/* How much of what MASHUP can reach back is recorded, in 0..width: SCRAMBLE
 * takes its slices from the last bar, the longest repeat is half a bar, so one
 * bar at the current tempo. MASHUP's own count (mu_history) is used: Beat
 * Repeat's restarts after every block MASHUP leaves out. */
br_u32 br_ready(br_u32 width)
{
    br_u32 bpm=BR_BPM,need=bpm>=3600u?br_grid_frames(BR_GRID_BAR,bpm):BR_CAPACITY,valid=mu_history();
    if(need>BR_CAPACITY)need=BR_CAPACITY;
    if(!br_recording || !need)return 0;
    return valid>=need?width:valid/32u*width/(need/32u);
}
void br_init(void (*replace)(void))
{
    replace_output=replace;
    br_engine_init(&engine,(br_s32 *)ST_HIGH_RAM_PERFFX,(br_s32 *)ST_HIGH_RAM_PERFFX_TAKE);
    mu_init();
}
