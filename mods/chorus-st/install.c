/* SPDX-License-Identifier: GPL-2.0-or-later
 * Hook the Chorus entries (sites.s), all or none: every site's
 * bytes must be stock first. Task context, module init, before any view.
 */
typedef unsigned int u32;
typedef unsigned char u8;
#include "ids.h"
extern void chorus_kit_entry(void),chorus_get_entry(void),chorus_set_entry(void),
    chorus_reverb_draw_entry(void),chorus_amp_entry(void),chorus_route_get_entry(void),
    chorus_route_draw_entry(void),chorus_route_key_entry(void),chorus_amp_parameter_entry(void);
extern u32 chorus_lock(void);
extern void chorus_unlock(u32),chorus_code16(u32,u32),chorus_sync(void);
static const struct {u32 at,bytes;u8 stock[10];void (*target)(void);} sites[]={
    {0x4000d870u,8,{0x2f,0x02,0x74,0x7c,0x22,0x2f,0x00,0x08},chorus_kit_entry},
    {0x4000d94au,10,{0x2f,0x02,0x22,0x2f,0x00,0x08,0x20,0x2f,0x00,0x0c},chorus_get_entry},
    {0x4000da32u,8,{0x2f,0x03,0x2f,0x02,0x22,0x2f,0x00,0x0c},chorus_set_entry},
    {0x40042ce0u,8,{0x4f,0xef,0xff,0xa0,0x48,0xd7,0x7c,0xfc},chorus_reverb_draw_entry},
    {0x40041e5cu,8,{0x72,0x55,0x28,0x00,0xb2,0x8e,0x6d,0x30},chorus_amp_entry},
    {0x4004bf86u,8,{0x4f,0xef,0xff,0xf0,0x48,0xd7,0x04,0x1c},chorus_route_get_entry},
    {0x4004c232u,8,{0x48,0x78,0x00,0x01,0x48,0x6a,0x00,0x04},chorus_route_draw_entry},
    {0x4004c5e2u,8,{0x72,0x24,0xb2,0x80,0x67,0x00,0x02,0x22},chorus_route_key_entry},
    {0x40041ae6u,8,{0x4f,0xef,0xff,0xe8,0x48,0xd7,0x0c,0x1c},chorus_amp_parameter_entry}};
#define ROUTE_LED_BRANCH (*(volatile const unsigned short *)0x4004c480u)
#define SITES (sizeof sites/sizeof sites[0])
/* OS 1.42: the destination picker and its inline labels read the native
 * 52-byte parameter records directly. ID 72 already maps to Sound slot 39.
 * The last four fields start at +0x24; leave the AMP group in place. */
struct destination {u32 flags; const char *name, *group, *label;};
#define SEND_RECORD (0x4022d83cu + 52u*CHORUS_SEND)
#define SEND_DEST ((volatile struct destination *)(SEND_RECORD + 0x24u))
#define SEND_OWNER (*(volatile const u32 *)SEND_RECORD)
#define SEND_SLOT (*(volatile const u32 *)(SEND_RECORD + 4u))
u32 chorus_shared_globals __attribute__((section(".data")))=0;
/* Returns 0 when installed, else 2: a site's bytes are not stock. */
u32 chorus_install(u32 routing)
{
    u32 i,j,sr,target,first=chorus_shared_globals?3u:0u,last=routing?SITES:5u;
    if((routing && ROUTE_LED_BRANCH!=0x6716u) || SEND_OWNER!=0x2du || SEND_SLOT!=0x27u || SEND_DEST->flags!=0 ||
       (u32)SEND_DEST->name!=0x40253cfcu ||
       (u32)SEND_DEST->group!=0x40253d07u ||
       (u32)SEND_DEST->label!=0x4025b094u)return 2;
    for(i=first;i<last;i++)for(j=0;j<sites[i].bytes;j++)
        if(((volatile const u8 *)sites[i].at)[j]!=sites[i].stock[j])return 2;
    sr=chorus_lock();
    for(i=first;i<last;i++){
        target=(u32)sites[i].target;
        chorus_code16(sites[i].at+2,target>>16);chorus_code16(sites[i].at+4,target&0xffffu);
        for(j=6;j<sites[i].bytes;j+=2)chorus_code16(sites[i].at+j,0x4e71);
        chorus_code16(sites[i].at,0x4ef9);              /* entry word last */
    }
    if(routing)chorus_code16(0x4004c480u,0x6712u);  /* Enable TRIG 13's native routing LED. */
    chorus_sync();
    SEND_DEST->name=CHORUS_SEND_LONG;
    SEND_DEST->label=CHORUS_SEND_SHORT;
    SEND_DEST->flags=0xe00u;    /* same destination masks as DEL and REV */
    chorus_unlock(sr);
    return 0;
}
