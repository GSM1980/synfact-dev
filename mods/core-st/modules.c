/* SPDX-License-Identifier: GPL-2.0-or-later
 * Optional SMZ modules join the ordinary event lists once, without a proxy
 * dispatcher or a per-event scan of modules. Only core-owned list references
 * are published; stock firmware and the file contain no runtime patch plan.
 */
#include <syntakt/modules.h>
#include <syntakt/native.h>
#include <syntakt/host.h>
#include "smz.h"
/* Core 2.12.3: boot, bind and interest changes only, so the file is compiled
 * for size; core_event_view runs per draw, key and encoder and stays CORE_HOT. */
#include "cold.h"
typedef st_u32 u32;
extern void *fw_malloc(u32);extern void fw_free(void *);
extern const struct st_machine_ui_api core_machine_ui_api;
extern void core_machine_input_reset(void);
extern void core_audio_idle_reset(void);
extern void core_event_publish(const u32 *);
#define VIEW_ENTRY 0x80000000u
#define EVENT(name) extern const u32 ev_##name[];extern const unsigned char core_##name##_table[];
EVENT(tick) EVENT(draw) EVENT(key) EVENT(enc) EVENT(settings)
EVENT(render_in) EVENT(render_out) EVENT(fs_route) EVENT(fs_write) EVENT(fs_written) EVENT(main_mix)
EVENT(track_send) EVENT(delay_in) EVENT(reverb_in) EVENT(fx_cv)
EVENT(pattern_menu) EVENT(reload_menu) EVENT(usb_main) EVENT(main_out)
extern const u32 ev_native[];
#define E(name) {ev_##name,core_##name##_table+2}
static struct {const u32 *list;const unsigned char *operand;} events[]={
    E(tick),E(draw),E(key),E(enc),E(settings),E(render_in),E(render_out),
    E(fs_route),E(fs_write),E(fs_written),E(main_mix),{ev_native,0},
    E(track_send),E(delay_in),E(reverb_in),E(fx_cv),E(pattern_menu),E(reload_menu),
    E(usb_main),E(main_out)};
typedef char event_table_size[sizeof events/sizeof events[0]==ST_EV_COUNT?1:-1];
/* One byte per native operation: zero replays stock immediately; 0x80 is the
 * original full-list traversal (every entry wants it, an entry past 32, or
 * before initialization). Core 2.6.1: any other value only says someone is
 * interested, and the dispatcher takes the entries from the operation's word
 * in core_native_routes, one bit per list entry (up to 32).
 * The assembly adapters still only test nonzero. A subscriber is
 * interested in every operation unless it narrowed itself (host API 5).
 * Bytes are published atomically with the native list, and fail open before
 * application initialization, so a subscriber can never miss an operation
 * it asked for (POLY's private commands travel as IMMEDIATE operations). */
#define NATIVE_WORDS ((ST_NATIVE_OPERATION_LIMIT+3)/4)
/* Reserved bytes 18/19 filter TYPE: 18 = digital tracks
 * 0..7 whose type cursor is dispatched, 19 nonzero = every cursor. Host API 5
 * mask bits 24..31 narrow a TYPE subscriber to those tracks (0 or 0xff: all).
 * native.s tests these bytes by address. */
#define NATIVE_TYPE_TRACKS ST_NATIVE_OPERATION_COUNT
typedef char native_type_bytes[ST_NATIVE_OPERATION_COUNT==18 && ST_NATIVE_NOTE_ACCEPT==20?1:-1];
#define NATIVE_BYTES_INIT {128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,0xff,1,128,128,128,128}
#define NATIVE_ROUTES_INIT {~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u,~0u}
typedef char native_routes_size[ST_NATIVE_OPERATION_LIMIT==24?1:-1];
#ifdef __mcoldfire__
/* The words sit 96 bytes before the bytes, so the dispatcher
 * reads an operation's word with the base it already holds for its byte
 * (native-routes.s), at no extra instruction. */
static struct {u32 routes[ST_NATIVE_OPERATION_LIMIT];unsigned char interest[4*NATIVE_WORDS];}
    native_table __attribute__((aligned(4)))={NATIVE_ROUTES_INIT,NATIVE_BYTES_INIT};
typedef char native_table_layout[__builtin_offsetof(__typeof__(native_table),interest)==96?1:-1];
__asm__(".globl core_native_routes\n.set core_native_routes,native_table\n"
        ".globl core_native_interest\n.set core_native_interest,native_table+96");
#define core_native_routes (native_table.routes)
#define core_native_interest (native_table.interest)
#else
unsigned char core_native_interest[4*NATIVE_WORDS] __attribute__((aligned(4)))=NATIVE_BYTES_INIT;
u32 core_native_routes[ST_NATIVE_OPERATION_LIMIT]=NATIVE_ROUTES_INIT;
#endif
/* Per subscriber: operation mask (host API 5) and page view class (API 6).
 * A full table leaves the newcomer at every operation and view (open). */
/* Cover the bank's module slots (CORE_SMZ_MODULES, 32 since core 2.6.1). The
 * assembler uses the exported array end, so its lookup cannot silently
 * retain an older capacity. */
#define NATIVE_SLOTS CORE_SMZ_MODULES
#define NATIVE_STRING_(n) #n
#define NATIVE_STRING(n) NATIVE_STRING_(n)
#define NATIVE_PAGE_OPS ((1u<<ST_NATIVE_PAGE_SYNC)|(1u<<ST_NATIVE_PAGE_NAV))
static struct {u32 fn,mask,view;} native_masks[NATIVE_SLOTS];
/* PAGE_SYNC/PAGE_NAV reach the dispatcher only for views whose vtable is this
 * word (machine-pages.c); 0 = every view. Nonzero only when every subscriber
 * of those operations declared the same view class. Published with the list. */
u32 core_native_page_view;
u32 core_relation_scope=~0u,core_relation_offsets=~0u;
static u32 relation_callback,relation_tracks,relation_offsets;

static u32 native_mask(u32 fn)
{
    u32 i;
#pragma GCC unroll 1
    for(i=0;i<NATIVE_SLOTS;i++)if(native_masks[i].fn==fn)return native_masks[i].mask;
    return ~0u;
}

static u32 relation_scope(const u32 *list)
{
    u32 fn,scope=~0u;
    if(!relation_callback)return scope;
    while((fn=*list++)) {
        if(fn==relation_callback)scope=relation_tracks;
        else if(native_mask(fn)&((1u<<ST_NATIVE_RELATION_MASK)|(1u<<ST_NATIVE_RELATION_EVENT)))return ~0u;
    }
    return scope;
}

static void relation_refresh(void)
{
    u32 scope=relation_scope(events[ST_EV_NATIVE].list);
    core_relation_scope=scope;
    core_relation_offsets=scope==~0u?~0u:relation_offsets;
}

void core_native_relation_scope(void (*callback)(void),u32 tracks,u32 offsets)
{
    relation_callback=(u32)callback;relation_tracks=tracks;relation_offsets=offsets;
    relation_refresh();
}
/* Ordered subscriber routes, one byte per operation; returns the page view
 * filter. Shared by startup, host API 5/6 and bind (cold). Reserved bytes
 * 18/19 retain TYPE track filtering. No new allocation or published pointer. */
#ifdef __mcoldfire__
/* Private aliases for resident assembly; these add no data or host API. */
__asm__(".globl core_native_masks\n.set core_native_masks,native_masks\n"
        ".globl core_native_masks_end\n.set core_native_masks_end,native_masks+" NATIVE_STRING(NATIVE_SLOTS) "*12\n"
        ".globl core_native_list\n.set core_native_list,events+88");
typedef char native_list_offset[ST_EV_NATIVE==11?1:-1];
extern u32 core_native_route_fill(unsigned char *,const u32 *);
#define native_fill core_native_route_fill
#else
__attribute__((noinline)) static u32 native_fill(unsigned char *out,const u32 *list)
{
    u32 fn,t=0,i,own,view,pv=0,any=0,bit=1,all=0;
    for(i=0;i<4*NATIVE_WORDS;i++)out[i]=0;
    while((fn=*list++)){
        own=~0u;view=0;
#pragma GCC unroll 1
        for(i=0;i<NATIVE_SLOTS;i++)if(native_masks[i].fn==fn){own=native_masks[i].mask;view=native_masks[i].view;break;}
        if(own>>ST_NATIVE_TYPE&1u)t|=own>>24 && own>>24!=0xffu?own>>24:0x100u;
        if(own&NATIVE_PAGE_OPS){if(!view || (pv && pv!=view))any=1;pv=view;}
        all|=bit;
        for(i=0;i<4*NATIVE_WORDS;i++,own>>=1)if(own&1u)out[i]|=(unsigned char)bit;
        if(bit<128u)bit<<=1;
    }
    if(all)for(i=0;i<4*NATIVE_WORDS;i++)if(out[i]==all)out[i]=128;
    out[NATIVE_TYPE_TRACKS]=(unsigned char)t;out[NATIVE_TYPE_TRACKS+1]=(unsigned char)(t>>8);
    return any?0:pv;
}
#endif
/* The words for bit-7 bytes (cold, as the bytes). Same masks and order as
 * native_fill: an unregistered subscriber wants every operation. */
__attribute__((noinline)) static void native_routes(u32 *out,const u32 *list)
{
    u32 fn,own,op,index=0,all=0;
    for(op=0;op<ST_NATIVE_OPERATION_LIMIT;op++)out[op]=0;
    while((fn=*list++)){
        own=native_mask(fn);
        for(op=0;op<ST_NATIVE_OPERATION_LIMIT;op++)if(own>>op&1u)
            out[op]=index<32u?out[op]|1u<<index:~0u;
        if(index<32u)all|=1u<<index;
        index++;
    }
    for(op=0;op<ST_NATIVE_OPERATION_LIMIT;op++)
        if((all && out[op]==all) || op-ST_NATIVE_OPERATION_COUNT<2u)out[op]=~0u;
}
/* The encoder shares bit 7 past the seventh entry. Rewrite each interested
 * byte from its word: 0x80 the full traversal, otherwise nonzero (the first
 * seven's own bits, or 0x7f past them) for the word. TYPE bytes stay. */
__attribute__((noinline)) static void native_merge(unsigned char *bytes,const u32 *words)
{
    u32 op,w;
    for(op=0;op<ST_NATIVE_OPERATION_LIMIT;op++){
        if(op-ST_NATIVE_OPERATION_COUNT<2u || !bytes[op] || !(w=words[op]))continue;
        bytes[op]=(unsigned char)(w==~0u?128u:w>>7?127u:w);
    }
}
#ifdef __mcoldfire__
/* Core 2.12.3: the observe-only bridges of PUBLISH and TYPE (both type
 * cursors) only replay their stock bytes, once per audio block, while their
 * operation byte is 0. Then the core writes the stock bytes back at the site,
 * and links the bridge again (jmp, nop) as soon as the byte is nonzero: the
 * same instructions run either way. Only the aligned longs that change are
 * written, through core_event_publish (IRQs masked, D-cache pushed, I-cache
 * invalidated), with the bytes that decide them. Sites and stock bytes are
 * mod.json's patches; the linker installs the bridges in the file.
 * Core 2.14.0: rewriting code costs the next block a refilled I-cache and
 * drops the I-cache lock until it is applied again. So only startup and bind
 * (unlink=1) write the stock bytes back; a change at run time (host API 5/6,
 * e.g. a POLY mode switch) only links a bridge that is needed and leaves an
 * idle one linked until the next startup or bind. */
extern const char core_native_publish[],core_native_type[],core_native_src_type[];
static const struct {u32 site,stock[2];const char *bridge;u32 op;} native_hooks[]={
    {0x400a4b56u,{0x49f98000u,0x46884285u},core_native_publish,ST_NATIVE_PUBLISH},
    {0x400a4c46u,{0x7119e188u,0x3140003eu},core_native_type,ST_NATIVE_TYPE},
    {0x400a4d0eu,{0x712b0da0u,0x7225b280u},core_native_src_type,ST_NATIVE_TYPE}};
typedef char native_hook_ops[ST_NATIVE_PUBLISH==3 && ST_NATIVE_TYPE==4?1:-1];
#define NATIVE_HOOKS (sizeof native_hooks/sizeof native_hooks[0])
#define NATIVE_HOOK_PAIRS (3*NATIVE_HOOKS)
__attribute__((noinline)) static u32 *native_hook_pairs(u32 *q,const unsigned char *bytes,u32 unlink)
{
    u32 h,a,b,at,site,t,cur,v,want[2];
    for(h=0;h<NATIVE_HOOKS;h++){
        site=native_hooks[h].site;t=(u32)native_hooks[h].bridge;
        if(bytes[native_hooks[h].op]){want[0]=0x4ef90000u|t>>16;want[1]=t<<16|0x4e71u;}
        else if(!unlink)continue;
        else {want[0]=native_hooks[h].stock[0];want[1]=native_hooks[h].stock[1];}
        for(a=site&~3u;a<site+8u;a+=4){
            v=cur=*(const volatile u32 *)a;
            for(b=0;b<4;b++)if((at=a+b-site)<8u)
                v=(v&~(0xffu<<(24-8*b)))|(want[at>>2]>>(24-8*(at&3u))&0xffu)<<(24-8*b);
            if(v!=cur){*q++=a;*q++=v;}
        }
    }
    return q;
}
#else
#define NATIVE_HOOK_PAIRS 0
#define native_hook_pairs(q,bytes,unlink) (q)
#endif
/* Words first, then the bytes: a positive byte always finds a current word.
 * The sites follow the bytes; callers are serialized with the audio IRQ
 * (native_set), so a block sees either the old or the new pair. */
static u32 native_refresh(u32 unlink)
{
    u32 view,pairs[2*NATIVE_HOOK_PAIRS+1],*q;
    native_routes(core_native_routes,events[ST_EV_NATIVE].list);
    view=native_fill(core_native_interest,events[ST_EV_NATIVE].list);
    native_merge(core_native_interest,core_native_routes);
    relation_refresh();
    q=native_hook_pairs(pairs,core_native_interest,unlink);
    if(q!=pairs){*q=0;core_event_publish(pairs);}
    return view;
}
void core_native_initialize(void)
{core_native_page_view=native_refresh(1);}
/* Host API 5/6. Call from the subscriber's init, its audio IRQ or an
 * IRQ-masked section. A new slot starts at every operation and view; a full
 * table ignores the newcomer's narrowing (open). field: 1 mask, 2 view. */
__attribute__((noinline)) static void native_set(void (*callback)(void),u32 value,u32 field)
{
    u32 i,*e=0,*slot=0;
#pragma GCC unroll 1
    for(i=0;i<NATIVE_SLOTS;i++){
        u32 *x=&native_masks[i].fn;
        if(*x==(u32)callback){e=x;break;}
        if(!*x && !slot)slot=x;
    }
    if(!e){if(!slot)return;e=slot;e[0]=(u32)callback;e[1]=~0u;e[2]=0;}
    if(e[field]==value)return;
    e[field]=value;
    core_native_page_view=native_refresh(0);
}
void core_native_interest_set(void (*callback)(void),u32 mask){native_set(callback,mask,1);}
void core_native_page_view_set(void (*callback)(void),u32 vtable){native_set(callback,vtable,2);}
#ifndef __mcoldfire__
int core_event_native(u32 operation,const u32 *args,u32 *result)
{
    const u32 *p=events[ST_EV_NATIVE].list;u32 fn,bits=core_native_interest[operation];
    if(!(bits&128u) && operation-ST_NATIVE_OPERATION_COUNT>=2u)bits=core_native_routes[operation];
    else bits=~0u;
    if(bits==~0u){
        while((fn=*p++))if(((int (*)(u32,const u32 *,u32 *))fn)(operation,args,result))return 1;
        return 0;
    }
    while(bits && (fn=*p++)){
        if((bits&1u) && ((int (*)(u32,const u32 *,u32 *))fn)(operation,args,result))return 1;
        bits>>=1;
    }
    return 0;
}
#endif
u32 core_module_count,core_module_subscriptions;
const struct st_modulation_cache *volatile core_modulation_cache;
extern volatile u32 core_pitch_active;
extern void core_pitch_begin(u32 *,u32);
extern u32 core_pitch_finish(u32);
/* STATE, LFO3 and MODULATION SKIP have a read-only boot preflight and
 * initialize after the ordinary modules. Chorus updates the native Sound
 * descriptor and falls back to native controls on refusal. Run its infallible
 * initializer last so a rejected bank cannot expose CHO without its mixer
 * subscribers. Subscription order stays in the bank's original order. */
static u32 module_init_phase(const char *name)
{
    u32 phase=*name=='C'?2u:1u;
    const char *wanted=phase==2?"CHORUS":*name=='L'?"LFO3":*name=='S'?"STATE":"MODULATION SKIP";
    while(*name && *name==*wanted){name++;wanted++;}
    return *name==*wanted?phase:0;
}
/* Reuse the published collection, selecting only subscribers that requested
 * its native-view context. No module scan, input registry or retained view. */
CORE_HOT int core_event_view(u32 event,void *view,void *data,u32 id)
{
    const u32 *p=events[event].list;u32 fn,mask=VIEW_ENTRY,wanted=VIEW_ENTRY;int taken;
    int consuming=event==ST_EV_ENC || (event==ST_EV_KEY && id==1);
    if(event==ST_EV_KEY){mask|=1u;wanted|=id==1;}
    while((fn=*p++))if((fn&mask)==wanted){
        if(consuming){
            taken=((int (*)(void *,void *,u32))(fn&~(VIEW_ENTRY|1u)))(view,data,id);
            if(taken)return taken;
        }else ((void (*)(void *,void *,u32))(fn&~VIEW_ENTRY))(view,data,id);
    }
    return 0;
}
int core_modules_bind(const struct st_smz_module *mods,u32 count)
{
    u32 i,j,k,e,phase,old[ST_EV_COUNT],add[ST_EV_COUNT],used=0,total=0,n=0;
    u32 patches[4*ST_EV_COUNT+2*NATIVE_WORDS+2*ST_NATIVE_OPERATION_LIMIT+2*NATIVE_HOOK_PAIRS+9];
    u32 *memory,*dst,*lists[ST_EV_COUNT];struct st_smz_api api={1,&core_machine_ui_api};
    core_machine_input_reset();
    core_audio_idle_reset();
    core_modulation_cache=0;
    for(e=0;e<ST_EV_COUNT;e++){old[e]=add[e]=0;while(events[e].list[old[e]])old[e]++;}
    for(i=0;i<count;i++)for(j=0;j<mods[i].count;j++)add[ST_EV_INDEX(mods[i].subscriptions[j].event)]++;
    for(e=0;e<ST_EV_COUNT;e++)if(add[e])total+=old[e]+add[e]+1;
    memory=(total+count)?fw_malloc((total+count)*4):0;
    if((total+count) && (u32)memory<0x40000000u)return 0;
    core_pitch_begin(memory?memory+total:0,count);
    for(phase=0;phase<3;phase++)for(i=0;i<count;i++){
        if(module_init_phase(mods[i].name)!=phase)continue;
        /* Legacy initializers may require exactly version 1. Only a module
         * explicitly requesting native-view events needs service version 2. */
        api.version=1;
        for(j=0;j<mods[i].count;j++){
            e=mods[i].subscriptions[j].event;
            if(e&ST_EV_VIEW && api.version<2)api.version=2;
            if(e&ST_EV_PRE || e==ST_EV_NATIVE)api.version=3;
        }
        if((u32)mods[i].init!=0xffffffffu && mods[i].init(&api)){
            core_machine_input_reset();core_audio_idle_reset();core_modulation_cache=0;
            core_pitch_finish(0);
            if(memory)fw_free(memory);return 0;}
    }
    for(e=0;e<ST_EV_COUNT;e++)if(add[e]){
        dst=memory+used;if(events[e].operand){patches[n++]=(u32)events[e].operand;patches[n++]=(u32)dst;}
        lists[e]=dst;
        for(k=0;k<old[e];k++)*dst++=events[e].list[k];
        for(i=0;i<count;i++)for(j=0;j<mods[i].count;j++)
            if(ST_EV_INDEX(mods[i].subscriptions[j].event)==e)
                *dst++=(u32)mods[i].subscriptions[j].callback |
                    (mods[i].subscriptions[j].event&ST_EV_VIEW?VIEW_ENTRY:0) |
                    (mods[i].subscriptions[j].event&ST_EV_PRE?1u:0);
        *dst++=0;used=(u32)(dst-memory);
        patches[n++]=(u32)&events[e].list;patches[n++]=(u32)lists[e];
        core_module_subscriptions+=add[e];
    }
    {union {unsigned char b[4*NATIVE_WORDS];u32 w[NATIVE_WORDS];} next;u32 wide[ST_NATIVE_OPERATION_LIMIT];
     const u32 *list=add[ST_EV_NATIVE]?lists[ST_EV_NATIVE]:events[ST_EV_NATIVE].list;
     u32 view,scope,*q=patches+n;
     native_routes(wide,list);view=native_fill(next.b,list);native_merge(next.b,wide);
#pragma GCC unroll 1
     for(i=0;i<ST_NATIVE_OPERATION_LIMIT;i++){*q++=(u32)(core_native_routes+i);*q++=wide[i];}
#pragma GCC unroll 1
     for(i=0;i<NATIVE_WORDS;i++){*q++=(u32)(core_native_interest+4*i);*q++=next.w[i];}
     *q++=(u32)&core_native_page_view;*q++=view;
     scope=relation_scope(list);
     *q++=(u32)&core_relation_scope;*q++=scope;
     *q++=(u32)&core_relation_offsets;*q++=scope==~0u?~0u:relation_offsets;
     q=native_hook_pairs(q,next.b,1);n=(u32)(q-patches);}
    patches[n++]=(u32)&core_pitch_active;patches[n++]=core_pitch_finish(1);
    patches[n]=0;core_event_publish(patches);
    /* Both C context/native lists and assembly operands publish inside the
     * SAME IRQ exclusion. A new render subscriber must never observe an old
     * native list while processing its private synchronous command. */
    core_module_count=count;return 1;
}
