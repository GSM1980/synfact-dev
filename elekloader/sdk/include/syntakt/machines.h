/* SPDX-License-Identifier: GPL-2.0-or-later
 * Syntakt SMZ4 machine ABI 0x454c0001. Target: 32-bit big-endian ColdFire.
 * File-only machine definitions; not subscriptions to the resident hook bus.
 */
#ifndef ELEKLOADER_ST_MACHINE_API_H
#define ELEKLOADER_ST_MACHINE_API_H
typedef unsigned int st_u32;
struct st_pool_sample {st_u32 frames;const short *pcm;};
/* Generic core-owned project pool on AUDIO, independent of a machine bank.
 * Null before installation. Zero frames denotes an empty/unavailable slot.
 * PCM remains borrowed; a machine must check its latched entry on each update
 * and stop if the entry is retired or replaced. No eMMC IO in machine callbacks.
 */
static __inline__ const struct st_pool_sample *st_machine_sample(st_u32 slot)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f50u;
    if(api[0]!=0x454c5001u || slot>=128)return (const struct st_pool_sample *)0;
    return ((const struct st_pool_sample *(*)(st_u32))api[1])(slot);
}
/* Core 1.8: a slot's channel count, 1 or 2. A stereo sample's PCM is
 * interleaved L, R; frames counts frame PAIRS, so a reader that ignores this
 * reads the first half of the data as mono and never past its end.
 * Core 2.2: the table's address is the ABI directory's fourth word, which the
 * core writes once the pool service is installed (zero until then: every slot
 * mono). A machine never names where the pool lives, so the pool can move. */
static __inline__ st_u32 st_machine_sample_channels(st_u32 slot)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f50u;
    const volatile unsigned char *table;
    if(slot>=128 || api[0]!=0x454c5001u || !api[3])return 1;
    table=(const volatile unsigned char *)api[3];
    return table[slot]==2?2:1;
}
/* Core 2.8: the waves (1..64) of a canonical wavetable in this slot, or 0
 * for anything else, an empty slot, or an older core (wavetable.h has the
 * layout). The PCM is st_machine_sample's, mono. Check it on every update. */
#include "wavetable.h"
static __inline__ st_u32 st_machine_sample_wavetable(st_u32 slot)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f50u;
    const struct st_pool_sample *s;
    if(slot>=128 || api[0]!=0x454c5001u || !api[3])return 0;
    if(((const volatile unsigned char *)api[3])[slot]!=ST_POOL_KIND_WAVETABLE)return 0;
    s=st_machine_sample(slot);
    return s?st_wt_waves(ST_HZ_WAVETABLE,s->frames):0;
}
#define ST_MACHINE_CONTROL_CAPACITY 32u
/* Core 1.2: parameter IDs for modules, after the machines' blocks (types
 * 64..79: engine 0x1f9..0x3f8, UI 0x2e0..0x4df), 128 of each. They reach
 * the parameter providers, the native relative edit and range check, and
 * Sound stores (query 24). Taken: LFO3 +0..+9, the chorus +10..+16. */
#define ST_MODULE_ID 0x3f9u
#define ST_MODULE_UI 0x4e0u
#define ST_MODULE_IDS 128u
#define ST_MACHINE_SYN_PAGES 4u
#define ST_MACHINE_STORED_CONTROLS 28u
/* AUDIO-only service. Returns 24 extended Q8/raw words for this track,
 * parameter indices 8..31; null before a bank is installed, for a bad track,
 * and (core 0.12.4) until MAIN's values were received for the machine type
 * now on that voice. On null keep your own defaults/last values: never treat
 * an unreceived row as zeros. The native first eight words retain the normal
 * AUDIO update ABI. */
static __inline__ const unsigned short *st_machine_extended(const void *params)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f40u;
    if(api[0]!=0x454c0001u)return (const unsigned short *)0;
    return ((const unsigned short *(*)(const void *))api[1])(params);
}
struct core_machine_param {const char *label,*name;st_u32 min,max,initial,alias;} __attribute__((aligned(4)));
/* Host API 17: extended controls 8..23 may use this alias for a saved
 * configuration value. No modulation destination; AUDIO receives the owner's
 * unmodulated Sound mirror, even with an old route/lock in the working row.
 * Explicit UI edits and the codec retain the ordinary ID and Sound slot. */
#define ST_MACHINE_CONFIG_PARAMETER 0xfffffffeu
/* Core 2.8: an extended control 8..23 that AUDIO receives as the tempo,
 * BPM x 120 (120 BPM = 14400; 30..300 BPM), whatever its Sound slot holds.
 * Like a configuration control it has no modulation destination, is not
 * randomized and keeps the scalar editor; a machine leaves it out of its UI
 * layout. A core before 2.8 refuses a bank that uses it (its parser knows
 * only the configuration alias), so such a machine requires core 2.8. */
#define ST_MACHINE_TEMPO_PARAMETER 0xfffffffdu
#define ST_MACHINE_HIDDEN_ALIAS(alias) ((alias)==ST_MACHINE_CONFIG_PARAMETER || (alias)==ST_MACHINE_TEMPO_PARAMETER)
struct core_machine_def {
    st_u32 type,params;const char *name,*short_name,*group;
    const struct core_machine_param *parameter;
    int (*on_load)(const struct core_machine_def *);
    st_u32 borrow,category,rank;
} __attribute__((aligned(4)));
/* Optional SMZ machine-ui-v1 directory. All callbacks belong to the retained
 * machine image. Rendering/idle run in the UI task; no IO or waits in draw. */
/* lo/hi: min/max per bin (a stereo sample: of L). UI API 8 (core 1.8)
 * appends channels and R's own bins; read them only when version >= 8. */
struct st_machine_wave {st_u32 code,frames,ready;short lo[96],hi[96];st_u32 channels;short lo_r[96],hi_r[96];};
/* Suggested frame budget for one visible waveform update. The core also
 * caps the byte count; a budget of zero only polls AUDIO's display records. */
#define ST_MACHINE_WAVE_IDLE_FRAMES 16384u
struct st_machine_cursor {st_u32 pointer,frames,position,active;};
/* Core 2.11: a digital track's display marks, published by its machine on
 * AUDIO and lent to MAIN (ui api->marks) while pointer and frames are the
 * slot's PCM. 16 marks of 16 bits whose meaning is the machine's; 0 = none.
 * SP GRAIN: one per grain (mods/grain-st/README.md). */
struct st_machine_marks {st_u32 pointer,frames;unsigned short mark[16];};
/* Compound value codec for native page transactions only; ordinary Sound
 * values and parameter locks remain separate scalar controls. */
struct st_machine_action_codec {
    st_u32 id;
    void (*range)(st_u32 *);
    st_u32 (*get)(void *proxy);
    st_u32 (*set)(void *proxy,st_u32 raw,st_u32 track,st_u32 flag7,st_u32 flag6);
};
/* AUDIO: a machine's update gets the track's 71 parameter words and hands the
 * native voice a changed copy of them; this is the copy. The row is only
 * word aligned on odd tracks, which the CPU's plain moves take. */
static __inline__ void st_machine_row_copy(unsigned short *to,const unsigned short *from)
{
#ifdef __mcoldfire__
    const unsigned short *end=from+70;
    __asm__ volatile("1:\n\t.rept 7\n\tmove.l (%0)+,(%1)+\n\t.endr\n\tcmpa.l %2,%0\n\tbne.s 1b\n\tmove.w (%0),(%1)"
                     :"+a"(from),"+a"(to):"a"(end):"cc","memory");
#else
    unsigned int i;for(i=0;i<71;i++)to[i]=from[i];
#endif
}
/* AUDIO: a playhead snapshot for MAIN's display (ui api->cursor). The record
 * {454c4301, fn} is at the pool service's +32. It is found through the ABI
 * directory's channel table (service + b80h, whose own record {454c4801,
 * table} is at +40), so it follows the service wherever the core puts it.
 * Until samplers 1.6.2 this looked at 42100770, the service's place before
 * core 2.2, so from core 2.2.0 to 2.6.x no playhead reached MAIN.
 * Core 2.8: track 8 + t is track t's second record (another oscillator of
 * the same voice); older cores ignore it. */
static __inline__ void st_machine_cursor_publish(st_u32 track,st_u32 pointer,st_u32 frames,st_u32 position,st_u32 active)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f50u,*service;
    if(api[0]!=0x454c5001u || !api[3])return;
    service=(const volatile st_u32 *)(api[3]-0xb80u);
    if(service[10]==0x454c4801u && service[11]==api[3] && service[8]==0x454c4301u)
        ((void (*)(st_u32,st_u32,st_u32,st_u32,st_u32))service[9])(track,pointer,frames,position,active);
}
/* AUDIO, core 2.11: track t's (0..7) display marks for MAIN (ui api->marks),
 * 16 of them, or null to clear. The record {454c4d01, fn} is at the pool
 * service's +48, found as the cursor record is; an older core has none and
 * this does nothing. MAIN reads them when its display asks (query 6), not
 * every block: a publish costs the copy of 10 words. */
static __inline__ void st_machine_marks_publish(st_u32 track,st_u32 pointer,st_u32 frames,const unsigned short *marks)
{
    const volatile st_u32 *api=(const volatile st_u32 *)0x40040f50u,*service;
    if(api[0]!=0x454c5001u || !api[3])return;
    service=(const volatile st_u32 *)(api[3]-0xb80u);
    if(service[10]==0x454c4801u && service[11]==api[3] && service[12]==0x454c4d01u)
        ((void (*)(st_u32,st_u32,st_u32,const unsigned short *))service[13])(track,pointer,frames,marks);
}
struct st_machine_ui_api {
    st_u32 version;
    const struct st_machine_wave *(*wave)(st_u32 slot);
    void (*wave_idle)(st_u32 slot,st_u32 budget);
    int (*sample_name)(st_u32 slot,char *out);
    const struct st_machine_cursor *(*cursor)(st_u32 track,st_u32 slot);
    /* Appended in API version 2. Read only when version >= 2. The format
     * callback can keep a control label fixed while naming its popup value. */
    st_u32 format_context;
    /* Version 3: explicit parameter edits still use native Sound/lock routing.
     * These calls are synchronous, UI-task only, and do not bypass native undo. */
    void (*edit)(void *view,st_u32 id,int delta,st_u32 knob);
    void (*clear)(void *view,st_u32 id,st_u32 whole_page,st_u32 knob);
    /* Retired in API 4: always declines registration. Kept at its ABI offset
     * so older input modules fail initialization cleanly. Subscribe to the
     * existing KEY/ENC events with ST_EV_VIEW instead. */
    int (*bind_input)(st_u32 type,int (*encoder)(void *,void *,st_u32),void (*key)(void *,void *));
    int (*bind_codec)(const struct st_machine_action_codec *);
    /* API 5: borrowed generic core services for file-owned UI modules.
     * API 6: host API 2; DRAW context follows each complete native view.
     * API 7: guarded ENC context follows the actual virtual resolver, including
     * SourcePageView. Selector/native edit guards run before any subscriber. */
    const struct st_machine_host_api *host;
    /* API 8 (core 1.8): a pool slot's channel count, 1 or 2 (2: stereo; its
     * wave has channels 2 and R's bins). Empty slots answer 1. */
    st_u32 (*sample_channels)(st_u32 slot);
    /* API 9 (core 2.8), UI task only: a canonical wavetable's level (0..8)
     * read from eMMC into out, every wave one after the other (2048 >> level
     * samples each), at most max waves. Returns the waves, or 0 (no
     * wavetable in the slot, pool busy, too many waves, IO error). Call it
     * when the slot changes, not every frame: it reads the card. */
    st_u32 (*wavetable_level)(st_u32 slot,st_u32 level,short *out,st_u32 max);
    /* API 9: the waves (1..64) of a canonical wavetable in a pool slot, or 0;
     * cheap, for lists (a slot list tags these WT). */
    st_u32 (*sample_wavetable)(st_u32 slot);
    /* API 9, UI task only: frames first..first+count of any loaded slot from
     * eMMC into out (a stereo sample's L); count 0 returns the slot's frames.
     * Returns the frames read, or 0. For displays; it reads the card. */
    st_u32 (*sample_read)(st_u32 slot,st_u32 first,st_u32 count,short *out);
    /* API 10 (core 2.11): track t's (0..7) display marks as AUDIO last
     * published them (st_machine_marks_publish), while they belong to this
     * slot's PCM; else null. Cheap; read them in idle and draw. */
    const struct st_machine_marks *(*marks)(st_u32 track,st_u32 slot);
};
#define ST_UI_FORMAT_POPUP 0u
#define ST_UI_FORMAT_CONTROL 1u
struct st_machine_dial {void *model;st_u32 id,raw,a,b;void *ctx;int x,y;};
struct st_machine_ui {
    st_u32 type,pages;
    /* pages * 8 parameter indices, ffffffff = empty. Core 1.8.1 rereads the
     * array on page lookup; idle may update a writable bank-owned array to
     * hide/restore controls for the current Sound. Control IDs/storage stay
     * fixed. Earlier cores snapshot the array when binding the bank. */
    const st_u32 *layout;
    void (*draw)(const struct st_machine_ui_api *,const struct core_machine_def *,void *view,void *ctx,st_u32 page);
    int (*idle)(const struct st_machine_ui_api *,const struct core_machine_def *,void *view,st_u32 page);
    int (*dial)(const struct st_machine_ui_api *,const struct core_machine_def *,st_u32 index,const struct st_machine_dial *);
    const char *(*format)(const struct st_machine_ui_api *,const struct core_machine_def *,st_u32 index,st_u32 raw);
    st_u32 (*policy)(st_u32 index); /* native encoder-policy alias, ffffffff = default */
} __attribute__((aligned(4)));
#define ST_MACHINE_NO_CALLBACK ((void *)0xffffffffu)
/* on_load: zero = success; nonzero rejects the whole bank. Only initialize
 * private machine memory; do not subscribe hooks or change firmware objects.
 * Use ST_MACHINE_NO_INIT when no MAIN initializer is needed. */
#define ST_MACHINE_NO_INIT ((int (*)(const struct core_machine_def *))0xffffffffu)
#define ST_MACHINE_PARAM(short_name,long_name,minimum,maximum,initial) \
    {short_name,long_name,minimum,maximum,initial,0x13}
#endif
