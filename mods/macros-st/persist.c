/* SPDX-License-Identifier: GPL-2.0-or-later
 * The macros saved with each pattern's Kit.
 *
 * Pattern k plays Kit k, so a pattern's macros live with Kit k, as
 * playhead-st's modes and COMP's controls do. A Kit is encoded into a
 * 1600h-byte slot of the project, of the power-cycle mirrors and of the
 * quick save/reload buffers; the native codec uses [0, 14d2h). The record
 * goes in the slot's tail at MACROS_RECORD, which the stock firmware never
 * reads: a project saved here opens on a stock unit, and a project without
 * the record opens with empty macros.
 *
 * The Kit lifecycle reaches this module as the core's parameter-provider
 * query 34 (host API 16; the slot capacity in args[5] from API 19), the path
 * COMP 1.1 uses. No firmware site is hooked here and no state-st service is
 * needed:
 *
 *   1 COPY   {dst, src, 1618h}  a Kit copied: its macros go with it
 *   2 NEW    {kit, 0, 1618h}    a Kit initialised: empty
 *   5 ENCODE {slot, kit, n}     a full slot gets the Kit's record
 *   6 DECODE {kit, slot, n}     the Kit gets the slot's record (none: empty)
 *
 * Only phase 1 (after the native call) is used. Kits outside the live array
 * (undo, clipboard, decode buffers) keep their macros in a small side table
 * keyed by address and checked against a hash of the Kit's bytes.
 *
 * Record PMC2 (0.2), 180 bytes, big-endian words:
 *   +0   'PMC2'
 *   +4   eight macro positions, 0..127
 *   +12  the bipolar macros (bit m), then three zero bytes
 *   +16  32 destinations (macro-major), 3 bytes each: track (0..11, FF none),
 *        slot (0..70), depth (signed, -64..63)
 *   +112 eight names, 8 bytes each: printable ASCII, NUL-padded
 *   +176 FNV-1a of bytes [0, 176)
 * PMC1 (0.1.x, 112 bytes: no bipolar byte, destinations at +12, hash of
 * [0, 108) at +108) still decodes, as unipolar macros without names.
 */
#include "macros.h"
#define DATA __attribute__((section(".data")))
#define KIT_SLOT 0x1600u
#define KIT_SLOTS 0x2e0200u
#define SAVE_BUFFER 0x40600554u
#define RELOAD_BUFFER 0x405fe354u
#define SIDE 16u
#define HASHED 176u
#define HASHED_V1 108u
struct macros_set macros_live[MACROS_KITS] DATA;
static struct {u32 address,hash;struct macros_set s;} side[SIDE] DATA;
static u32 side_next DATA=0;
static u32 mutex[4] DATA={0};
static u32 core_slots DATA=0;
static const struct st_persistence_api *persistence DATA=0;
static const unsigned char *const *bank_info DATA=0;
/* 0 unknown, 1 the tail range is ours, 2 shared with state-st: RAM only. */
static u32 tail DATA=0;
/* Deferred mirror re-encode: one bit per Kit, sent after a quiet moment. */
static u32 pending[MACROS_KITS/32] DATA={0};
static u32 quiet DATA=0;

/* Host tests replace the two native calls (tests/test_st_macros.c). */
#ifndef MACROS_MUTEX_LOCK
#define MACROS_MUTEX_LOCK ((void (*)(void *))0x40001980u)
#define MACROS_MUTEX_UNLOCK ((void (*)(void *))0x40001aa2u)
#endif
void macros_enter(void){MACROS_MUTEX_LOCK(mutex);}
void macros_leave(void){MACROS_MUTEX_UNLOCK(mutex);}

void macros_set_default(struct macros_set *s)
{
    u32 m,d,i;volatile u8 *v=s->value;
    s->bipolar=0;s->reserved[0]=s->reserved[1]=s->reserved[2]=0;
    for(m=0;m<MACROS_COUNT;m++){
        v[m]=0;
        for(i=0;i<MACROS_NAME;i++)((volatile char *)s->name[m])[i]=0;
        for(d=0;d<MACROS_DESTS;d++){
            volatile struct macros_dest *p=&s->dest[m][d];
            p->track=MACROS_NONE;p->slot=0;p->depth=0;p->reserved=0;
        }
    }
}
/* Byte copy: the freestanding build has no memcpy. */
void macros_set_copy(struct macros_set *d,const struct macros_set *s)
{
    u32 i;volatile u8 *o=(volatile u8 *)d;const volatile u8 *in=(const volatile u8 *)s;
    if(d==s)return;
    for(i=0;i<sizeof(*d);i++)o[i]=in[i];
}
static u32 is_default(const struct macros_set *s)
{
    u32 m,d;
    if(s->bipolar)return 0;
    for(m=0;m<MACROS_COUNT;m++){
        if(s->value[m] || s->name[m][0])return 0;
        for(d=0;d<MACROS_DESTS;d++)if(s->dest[m][d].track!=MACROS_NONE || s->dest[m][d].slot)return 0;
    }
    return 1;
}
u32 macros_kit_index(u32 kit)
{
    if(kit<MACROS_KIT_BASE || kit>=MACROS_KIT_BASE+MACROS_KITS*MACROS_KIT_BYTES ||
       (kit-MACROS_KIT_BASE)%MACROS_KIT_BYTES)return MACROS_KITS;
    return (kit-MACROS_KIT_BASE)/MACROS_KIT_BYTES;
}
u32 macros_active_kit(void){return macros_kit_index(*(const volatile u32 *)MACROS_KIT_PLAYING);}

static u32 fnv(const volatile u8 *p,u32 n){u32 h=0x811c9dc5u;while(n--)h=(h^*p++)*0x1000193u;return h;}
static u32 kit_hash(u32 kit){return fnv((const volatile u8 *)kit,MACROS_KIT_BYTES);}
static u32 be32(const volatile u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static void put32(volatile u8 *p,u32 v){p[0]=(u8)(v>>24);p[1]=(u8)(v>>16);p[2]=(u8)(v>>8);p[3]=(u8)v;}

/* A Kit's macros: the live table, the side table, or empty. */
static void set_of(u32 kit,struct macros_set *out)
{
    u32 k=macros_kit_index(kit),i;
    if(k<MACROS_KITS){macros_set_copy(out,&macros_live[k]);return;}
    for(i=0;i<SIDE;i++)if(kit && side[i].address==kit){
        if(side[i].hash==kit_hash(kit)){macros_set_copy(out,&side[i].s);return;}
        side[i].address=0;break;
    }
    macros_set_default(out);
}
static void forget(u32 begin,u32 bytes)
{u32 i;for(i=0;i<SIDE;i++)if(side[i].address-begin<bytes)side[i].address=0;}
static void store(u32 kit,const struct macros_set *s)
{
    u32 k=macros_kit_index(kit),i;
    if(k<MACROS_KITS){macros_set_copy(&macros_live[k],s);return;}
    forget(kit,1);
    if(!kit || is_default(s))return;
    i=side_next++%SIDE;
    side[i].address=kit;side[i].hash=kit_hash(kit);macros_set_copy(&side[i].s,s);
}

/* A slot of a project container (+2e0200h + k * 1600h, k < 128). */
static u32 in_container(u32 p,u32 base)
{u32 off=p-(base+KIT_SLOTS);return base && p>=base+KIT_SLOTS && off<MACROS_KITS*KIT_SLOT && !(off%KIT_SLOT);}
/* The fixed full slots COMP and Playhead also recognise: the two working
 * caches, the boot/project image and the quick save/reload buffers. */
static u32 known_slot(u32 p)
{
    static const u32 bases[3]={0x43c0dfc0u,0x43ff45d0u,0x40653514u};u32 i;
    if(p==SAVE_BUFFER || p==RELOAD_BUFFER)return 1;
    for(i=0;i<3;i++)if(in_container(p,bases[i]))return 1;
    return 0;
}
static u32 full_slot(u32 p,u32 capacity)
{return p && (known_slot(p) || (core_slots && capacity==KIT_SLOT));}
/* [14e0h, 1550h) is LFO3's trailer wherever the state-st service is in the
 * bank (it comes with lfo3-st, arp-st and playhead-st). The bank's mod list
 * (host API 12: 40-byte records, the id in the first 24 bytes) says whether
 * it is; with it there, the macros are kept in RAM and the slot is never
 * touched. Without a list the range is taken as ours. */
static u32 same_id(const unsigned char *r,const char *id)
{u32 i;for(i=0;i<24 && id[i];i++)if(r[i]!=(unsigned char)id[i])return 0;return i<24 && !r[i];}
static u32 tail_ours(void)
{
    static const char *const owners[4]={"state-st","lfo3-st","arp-st","playhead-st"};
    const unsigned char *r;u32 i,n;
    if(tail)return tail==1;
    tail=1;
    if(bank_info && (r=*bank_info))
        for(n=0;n<64 && r[0];n++,r+=40)
            for(i=0;i<4;i++)if(same_id(r,owners[i]))tail=2;
    return tail==1;
}

static void encode(u32 slot,u32 kit)
{
    volatile u8 *r=(volatile u8 *)(slot+MACROS_RECORD);struct macros_set s;u32 m,d,i;
    set_of(kit,&s);
    for(i=0;i<MACROS_RECORD_BYTES;i++)r[i]=0;
    if(is_default(&s))return;                   /* no record: empty macros */
    put32(r,MACROS_MAGIC);
    for(m=0;m<MACROS_COUNT;m++)r[4+m]=s.value[m];
    r[12]=s.bipolar;
    for(m=0,i=16;m<MACROS_COUNT;m++)for(d=0;d<MACROS_DESTS;d++,i+=3){
        r[i]=s.dest[m][d].track;r[i+1]=s.dest[m][d].slot;r[i+2]=(u8)s.dest[m][d].depth;
    }
    for(m=0,i=112;m<MACROS_COUNT;m++)for(d=0;d<MACROS_NAME;d++,i++)r[i]=(u8)s.name[m][d];
    put32(r+HASHED,fnv(r,HASHED));
}
/* The destinations at `at`: 32 x 3 bytes, all in range. */
static u32 dests_valid(const volatile u8 *r,u32 at)
{
    u32 i;s32 depth;
    for(i=at;i<at+96u;i+=3){
        depth=(s8)r[i+2];
        if((r[i]>=MACROS_TRACKS && r[i]!=MACROS_NONE) || r[i+1]>MACROS_SLOTS ||
           depth<MACROS_DEPTH_MIN || depth>MACROS_DEPTH_MAX)return 0;
    }
    return 1;
}
static void dests_read(const volatile u8 *r,u32 at,struct macros_set *s)
{
    u32 m,d,i;
    for(m=0,i=at;m<MACROS_COUNT;m++)for(d=0;d<MACROS_DESTS;d++,i+=3){
        s->dest[m][d].track=r[i];s->dest[m][d].slot=r[i+1];s->dest[m][d].depth=(s8)r[i+2];
    }
}
static u32 decode(u32 slot,struct macros_set *s)
{
    const volatile u8 *r=(const volatile u8 *)(slot+MACROS_RECORD);u32 m,i,v2;u8 c;
    macros_set_default(s);
    v2=be32(r)==MACROS_MAGIC;
    if(v2){if(be32(r+HASHED)!=fnv(r,HASHED) || r[13] || r[14] || r[15])return 0;}
    else if(be32(r)!=MACROS_MAGIC_V1 || be32(r+HASHED_V1)!=fnv(r,HASHED_V1))return 0;
    for(m=0;m<MACROS_COUNT;m++)if(r[4+m]>MACROS_VALUE_MAX)return 0;
    if(!dests_valid(r,v2?16u:12u))return 0;
    if(v2)for(i=112;i<HASHED;i++){c=r[i];if(c && (c<0x20u || c>0x7eu))return 0;}
    for(m=0;m<MACROS_COUNT;m++)s->value[m]=r[4+m];
    dests_read(r,v2?16u:12u,s);
    if(v2){
        s->bipolar=r[12];
        for(m=0,i=112;m<MACROS_COUNT;m++){u32 d;for(d=0;d<MACROS_NAME;d++,i++)s->name[m][d]=(char)r[i];}
    }
    return 1;
}
static void meta(const u32 *a)
{
    struct macros_set s;
    if(!a[4])return;                            /* phase 1: after the native call */
    switch(a[0]){
    case 1:if(a[3]==MACROS_KIT_BYTES){set_of(a[2],&s);store(a[1],&s);}break;
    case 2:if(a[3]==MACROS_KIT_BYTES){macros_set_default(&s);store(a[1],&s);}break;
    case 5:if((a[3]&255u) && full_slot(a[1],a[5]) && tail_ours())encode(a[1],a[2]);break;
    case 6:
        if(!(a[3]&255u))break;
        /* Shared tail (RAM only), not a full slot, no or bad record: empty. */
        if(!tail_ours() || !full_slot(a[2],a[5]) || !decode(a[2],&s))macros_set_default(&s);
        store(a[1],&s);break;
    }
}
/* Every other query is declined at once: the core then asks the next
 * provider or keeps the stock path. */
int macros_query(u32 q,u32 *a,void *out,u32 *value)
{
    (void)out;(void)value;
    if(q!=34 || !a)return 0;
    macros_enter();meta(a);macros_leave();
    return 0;                                   /* an observer */
}

void macros_mark_changed(u32 k)
{if(k<MACROS_KITS){pending[k>>5]|=1u<<(k&31u);quiet=0;}}
/* Once the macros have been still for half a second, the native
 * KitActive::kitChanged (host API 20) re-encodes each changed Kit into its
 * mirrors, the copies that survive a power cycle without a project save. */
void macros_persist_tick(void)
{
    u32 w,b;
    if(++quiet<15u)return;
    for(w=0;w<MACROS_KITS/32;w++)while(pending[w]){
        b=(u32)__builtin_ctz(pending[w]);pending[w]&=~(1u<<b);
        if(persistence)persistence->kit_changed(w*32u+b);
    }
}
void macros_persist_init(const struct st_machine_host_api *host)
{
    u32 k;
    for(k=0;k<MACROS_KITS;k++)macros_set_default(&macros_live[k]);
    for(k=0;k<SIDE;k++)side[k].address=0;
    side_next=0;quiet=0;
    for(k=0;k<MACROS_KITS/32;k++)pending[k]=0;
    core_slots=host && host->version>=19;
    persistence=host && host->version>=20?host->persistence:0;
    bank_info=host && host->version>=12?host->bank_info:0;
    tail=0;
}
