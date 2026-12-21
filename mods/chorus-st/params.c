/* SPDX-License-Identifier: GPL-2.0-or-later
 * Full Q8 chorus settings, stored inline in the Kit's linear FX record.
 * The power-off path (400bcf02) dumps the project RAM image raw and the
 * boot path restores it without the FX codecs, so the record must hold the
 * values themselves; a handle into file-owned RAM did not survive a reboot.
 * Seven 1.41-unused FX words carry one value each (0x8000|Q8, bit 15 clear =
 * default). Word 0 holds the atomically published routing word; the legacy
 * marker still identifies stored parameter values.
 * Each value is one aligned word, so
 * the IRQ never sees a partially updated setting. Copies, undo and the
 * MRAM dump copy plain values.
 */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;
#include "ids.h"
#include <syntakt/persist.h>
#define FIRST CHORUS_ID
#define MARK 0x4332u
#define VALID 0x8000u
#define KIT_FX_OFFSET 0xdceu
#define LIVE_KIT_BASE 0x41ad6134u
#define LIVE_KIT_SIZE 0x1618u
/* The seven existing settings retain full Q8. The two send controls use the
 * native 0..127 positions and share the marker word with the route bit. */
#define ROUTE_MASK 0x7fffu
static const u16 defaults[7]={0x7f00,0x2000,0,0x7f00,0,0,0x6400};
/* Working words 1a/24/27/29/2a/37/46: unused by 1.41 (docs/EMMC_STORAGE_1.41
 * section 6). Native publication 400a1d18 only copies/converts each into its
 * own entry; 0x38 is avoided because it starts a native copy segment. 0x1a/0x37
 * serialize only into raw words the chorus save codec overwrites, 0x46 is not
 * serialized, 24/27/29/2a round-trip and are rewritten by chorus_params_load.
 */
static const u8 slot[7]={0x1a,0x24,0x27,0x29,0x2a,0x37,0x46};
#define DATA __attribute__((section(".data")))
const struct st_persistence_api *chorus_persistence DATA=0;
static u32 marked(const volatile u16 *fx,u32 marker)
{
    return marker==MARK || ((marker&VALID) && (fx[slot[0]]&fx[slot[1]]&VALID));
}
u32 chorus_routing(const volatile u16 *fx)
{
    u32 marker=fx?fx[0]:0;
    if((marker&VALID) && (fx[slot[0]]&VALID) && (fx[slot[1]]&VALID))
        return marker&ROUTE_MASK;
    return CHORUS_ROUTE_POST;
}
/* Also hot.c's, when the Kit's record or one of its words changed. */
void chorus_decode(const u16 *fx,u16 *out)
{
    const volatile u16 *source=fx;
    u32 i,word;
    u32 valid=source && marked(source,source[0]);
    for (i=0;i<7;i++) {
        word=valid?source[slot[i]]:0;
        out[i]=(word&VALID) && (word&0x7fffu)<=0x7f00u?(u16)(word&0x7fffu):defaults[i];
    }
}
static void store(u16 *fx,const u16 *values,u32 routing)
{
    volatile u16 *dest=fx;
    u32 i;
    /* Values first, marker last: until then readers see defaults or the
     * previous routing. The two send gains and PRE/POST change together. */
    for (i=0;i<7;i++) dest[slot[i]]=(u16)(VALID|values[i]);
    dest[0]=(u16)(VALID|routing);
}
static u16 *model_fx(void *model)
{
    /* The native global-parameter model is a compact GlobalParams object,
     * not a Sound with a 0x62-byte header. Its bytes must not hold our tags.
     * Native 400a34a4 publishes the current Kit at 800030b8 and its linear
     * 71-word FX record at kit+0xdce. The latter is what the FX codecs own.
     */
    u8 *kit=*(u8 *volatile *)0x800030b8u;
    (void)model;
    return kit?(u16 *)(kit+KIT_FX_OFFSET):*(u16 *volatile *)0x800030bcu;
}
/* The two sends and PRE/POST are Kit controls. An FX lock publishes its
 * own working record, but has no Chorus send or routing fields of its own. */
u32 chorus_kit_routing(void)
{
    return chorus_routing(model_fx(0));
}
s32 chorus_param_get(void *model,u32 id)
{
    u16 values[7];
    if(id==CHORUS_INPUT_SEND || id==CHORUS_FX_SEND){
        u32 shift=id==CHORUS_INPUT_SEND?0:7;
        return (s32)(((chorus_routing(model_fx(model))>>shift)&127u)<<8);
    }
    if (id<FIRST || id>=FIRST+7) return 0;
    chorus_decode(model_fx(model),values);
    return values[id-FIRST];
}
static void edit(u16 *fx,const u16 *values,u32 routing)
{
    u16 *playing=*(u16 *volatile *)0x800030bcu;
    u8 *ui=*(u8 *volatile *)0x444e2334u;
    store(fx,values,routing);
    /* A playing lock may select a separate working FX record. Preserve its
     * native FX locks and publish only Chorus's words to it. */
    if(playing && playing!=fx)store(playing,values,routing);
    if(ui)ui[96]=1;
}
s32 chorus_param_set(void *model,u32 id,s32 raw)
{
    u16 values[7],*fx=model_fx(model);
    u32 routing,shift;
    if(!fx)return -1;
    if (raw<0) raw=0;
    if (raw>0x7f00) raw=0x7f00;
    routing=chorus_routing(fx);
    if(id==CHORUS_FX_SEND && !(routing&CHORUS_ROUTE_POST))return -1;
    if(id==CHORUS_INPUT_SEND || id==CHORUS_FX_SEND){
        shift=id==CHORUS_INPUT_SEND?0:7;
        u32 next=(routing&~(127u<<shift))|(((u32)(raw+128)>>8)<<shift);
        if(next!=routing){
            chorus_decode(fx,values);
            edit(fx,values,next);
        }
        return 0;
    }
    if(id<FIRST || id>=FIRST+7)return -1;
    chorus_decode(fx,values);
    if (values[id-FIRST]==(u16)raw && marked(fx,fx[0])) return 0;
    values[id-FIRST]=(u16)raw;
    edit(fx,values,routing);
    return 0;
}
/* Page reload (1.3.8). The stock "Reload Page" (4001e412) decodes the saved
 * Kit into a temporary record, where query 29 restores the Chorus words,
 * then copies one native slot word per control: the Chorus controls have no
 * native slot, so their values never reached the live Kit. While the chorus
 * page reloads, keep the values decoded into a record other than the live
 * one and publish them when the page action ends. The sends and PRE/POST
 * are not on the page and keep their live values. */
static u32 reload_depth DATA=0,reload_armed DATA=0,reload_ready DATA=0;
static u16 reload_values[8] DATA={0};
void chorus_reload_begin(u32 chorus_page)
{
    if(!reload_depth++){reload_armed=chorus_page;reload_ready=0;}
}
void chorus_reload_decoded(const u16 *fx)
{
    if(reload_armed && fx && fx!=model_fx(0)){chorus_decode(fx,reload_values);reload_ready=1;}
}
void chorus_reload_end(void)
{
    u16 *fx;
    if(!reload_depth || --reload_depth)return;
    if(reload_armed && reload_ready && (fx=model_fx(0))!=0)edit(fx,reload_values,chorus_routing(fx));
    reload_armed=0;reload_ready=0;
}
u32 chorus_route_pre(void)
{
    return !(chorus_kit_routing()&CHORUS_ROUTE_POST);
}
void chorus_toggle_route(void)
{
    u16 values[7],*fx=model_fx(0);
    u32 offset;
    if(!fx)return;
    chorus_decode(fx,values);
    edit(fx,values,chorus_routing(fx)^CHORUS_ROUTE_POST);
    /* Update the native Kit mirrors that the project restores at boot. */
    offset=(u32)fx-(LIVE_KIT_BASE+KIT_FX_OFFSET);
    if(chorus_persistence && offset<128u*LIVE_KIT_SIZE && !(offset%LIVE_KIT_SIZE))
        chorus_persistence->kit_changed(offset/LIVE_KIT_SIZE);
}
/* FX v2 has 69 serialized words, three unused words (4,6c,8c),
 * then eight explicitly zeroed extension bytes (94..9b). The seven
 * settings fit exactly, with one tag bit per word. Geometry stays 9c.
 * The serialized layout of every earlier Synfact chorus.
 */
static const u8 serialized[7]={4,0x6c,0x8c,0x94,0x96,0x98,0x9a};
static const u8 tag[7]={1,0,1,0,0,1,1};
/* OS 1.42's v2 FX codec reads/writes through 0x8c, then its encoder
 * zeroes 0x94..0x9b. The three intervening words are skipped by both.
 * The old Chorus record remains readable, including by Chorus 1.2. */
#define ROUTING_OFFSET 0x8eu
#define ROUTING_TAG 0x4352u
void chorus_params_save(u8 *raw,const u16 *fx)
{
    u16 v[7];
    u32 i,routing=chorus_routing(fx);
    u16 *extra=(u16 *)(raw+ROUTING_OFFSET);
    chorus_decode(fx,v);
    for (i=0;i<7;i++) *(u16 *)(raw+serialized[i])=(u16)(v[i]|((u32)tag[i]<<15));
    extra[0]=ROUTING_TAG;
    extra[1]=(u16)routing;
    extra[2]=(u16)~routing;
}
void chorus_params_load(u16 *fx,const u8 *raw)
{
    volatile u16 *dest=fx;
    u16 v[7];u32 i;
    for (i=0;i<7;i++) {
        u32 word=*(const u16 *)(raw+serialized[i]);
        if ((word>>15)!=tag[i] || (word&32767u)>0x7f00u) break;
        v[i]=(u16)(word&32767u);
    }
    if (i==7) {
        const u16 *extra=(const u16 *)(raw+ROUTING_OFFSET);
        u32 routing=extra[1];
        if(extra[0]!=ROUTING_TAG || routing>ROUTE_MASK || (routing^extra[2])!=0xffffu)routing=CHORUS_ROUTE_POST;
        dest[0]=0;
        store(fx,v,routing);
        return;
    }
    /* Legacy/invalid: defaults, and no native leftovers in the value words. */
    dest[0]=0;
    for (i=0;i<7;i++) dest[slot[i]]=0;
}
