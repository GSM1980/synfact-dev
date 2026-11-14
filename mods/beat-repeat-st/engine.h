/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SYNFACT_BEAT_REPEAT_ENGINE_H
#define SYNFACT_BEAT_REPEAT_ENGINE_H
typedef unsigned int br_u32;
typedef int br_s32;
#ifndef BR_CAPACITY
#define BR_CAPACITY 131072u
#endif
#define BR_BLOCK 32u
#define BR_FADE 32u
typedef char br_capacity_is_power_of_two[
    BR_CAPACITY>=BR_BLOCK && !(BR_CAPACITY&(BR_CAPACITY-1u))?1:-1];
/* PCM is interleaved stereo signed 32-bit. Only process owns these cursors.
 * Task publishes quarter then command under a short IRQ exclusion. Command:
 * bits 0..2 = off/quarter/eighth/sixteenth/thirty-second; high bits = gesture.
 * No shared cursor, IO, allocation, floating point or EMAC use in process. */
struct br_engine {
    br_s32 *history,*take;
    volatile br_u32 quarter,command;
    br_u32 applied,epoch,write,valid,base,maximum,copied,length,position,active;
    br_s32 last[2],from[2];
    br_u32 fade;
};
void br_engine_init(struct br_engine *,br_s32 *,br_s32 *);
void br_engine_process(struct br_engine *,br_s32 *);
void br_engine_work(struct br_engine *,br_s32 *);
void br_copy_block(br_s32 *destination,const br_s32 *source);
void br_copy_frames(br_s32 *destination,const br_s32 *source,br_u32 frames);
/* Physical/native key IDs: TRACK=2, TRIG13..16=36..39. Release ownership is
 * retained after TRACK-up or a modal change; unrelated presses pass through. */
struct br_control {
    br_u32 command,quarter,swallowed,count;
    unsigned char order[4];
};
int br_control_key(struct br_control *,br_u32 key,br_u32 flags,
                   br_u32 eligible,br_u32 track_held,br_u32 bpm120);
#endif
