/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host test for macros-st: the per-pattern record (persist.c) and the two
 * pages (ui.c). No firmware: the mutex and the native Bitmap calls are test
 * doubles, Kit slots are host buffers. Build 32-bit, as the parser check:
 *
 *   gcc -m32 -O2 -I elekloader/sdk/include -I mods/macros-st \
 *       tests/test_st_macros.c -o out/check/macros-test
 *   out/check/macros-test [out/check/macros]   # optional: writes .pbm pages
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void lock(void *m){(void)m;}
#define MACROS_MUTEX_LOCK lock
#define MACROS_MUTEX_UNLOCK lock
static void ctor(void *b,unsigned w,unsigned h,const void *p,const void *m){(void)b;(void)w;(void)h;(void)p;(void)m;}
static int blits;
static void blit(void *t,const void *b,int x,int y,unsigned f){(void)t;(void)b;(void)x;(void)y;(void)f;blits++;}
#define BITMAP_CTOR ctor
#define BLIT blit
#include "../mods/macros-st/persist.c"
#include "../mods/macros-st/ui.c"

/* Targets: a stand-in for the native slot labels. */
static const char *labels[71];
const char *macros_dest_label(u32 track,u32 slot){(void)track;return slot<=70?labels[slot]:0;}
static u32 mutes_now;
u32 macros_mutes(void){return mutes_now;}

static int changed[128];
static int kit_changed(unsigned k){assert(k<128);changed[k]++;return 1;}
static int prefs(unsigned k,unsigned *v,unsigned n,unsigned w){(void)k;(void)v;(void)n;(void)w;return 0;}
static unsigned zero(unsigned x){(void)x;return 0;}
static const struct st_persistence_api fake_persistence={20,zero,zero,zero,kit_changed,prefs};
static struct st_machine_host_api host;

#define LIVE(k) (MACROS_KIT_BASE+(k)*MACROS_KIT_BYTES)
static void q34(u32 kind,u32 a,u32 b,u32 n,u32 capacity)
{u32 args[6]={kind,a,b,n,1,capacity};assert(macros_query(34,args,0,0)==0);}
static int same(const struct macros_set *x,const struct macros_set *y){return !memcmp(x,y,sizeof *x);}
static void fill_set(struct macros_set *s,u32 seed)
{
    u32 m,d;macros_set_default(s);
    for(m=0;m<8;m++){
        s->value[m]=(u8)((seed*7+m*13)%128);
        for(d=0;d<4;d++)if((m+d+seed)%3){
            s->dest[m][d].track=(u8)((m*4+d+seed)%12);
            s->dest[m][d].slot=(u8)(1+(m*5+d*11+seed)%70);
            s->dest[m][d].depth=(s8)((int)((m*17+d*29+seed)%128)-64);
        }
    }
    s->bipolar=(u8)(0x5au^seed);
    {static const char *const n[8]={"BIG DROP","OVERDRV","GRITTY","WOBBLER","FILTER","","LEAD","ROOM"};
     for(m=0;m<8;m++){u32 i;for(i=0;i<8 && n[m][i];i++)s->name[m][i]=n[m][i];}}
}
static void write_pbm(const char *path)
{
    FILE *f=fopen(path,"wb");int x,y;assert(f);
    fprintf(f,"P1\n128 64\n");
    for(y=63;y>=0;y--){
        for(x=0;x<128;x++){
            u32 w=macros_pixels[2*x+(y>>5)];
            fputc(w&(0x80000000u>>(y&31))?'1':'0',f);
        }
        fputc('\n',f);
    }
    fclose(f);
}
int main(int argc,char **argv)
{
    static u8 slot[0x1600],slot2[0x1600],side_kit[MACROS_KIT_BYTES];
    struct macros_set a,b;u32 i;char path[256];
    host.version=25;host.persistence=&fake_persistence;
    macros_persist_init(&host);

    /* Defaults: every live Kit is empty; an empty Kit leaves no record. */
    macros_set_default(&a);assert(same(&macros_live[0],&a) && same(&macros_live[127],&a));
    memset(slot,0x55,sizeof slot);
    q34(5,(u32)slot,LIVE(9),1,0x1600);
    for(i=0;i<MACROS_RECORD_BYTES;i++)assert(slot[MACROS_RECORD+i]==0);
    assert(slot[MACROS_RECORD-1]==0x55 && slot[MACROS_RECORD+MACROS_RECORD_BYTES]==0x55); /* neighbours kept */

    /* Encode Kit 3, decode into Kit 7: the same macros. */
    fill_set(&a,3);macros_set_copy(&macros_live[3],&a);
    q34(5,(u32)slot,LIVE(3),1,0x1600);
    assert(be32(slot+MACROS_RECORD)==MACROS_MAGIC);
    assert(slot[MACROS_RECORD-1]==0x55 && slot[MACROS_RECORD+MACROS_RECORD_BYTES]==0x55);
    q34(6,LIVE(7),(u32)slot,1,0x1600);
    assert(same(&macros_live[7],&a));

    /* Not a full slot (no capacity, not a known buffer): never written or read. */
    memset(slot2,0x55,sizeof slot2);
    q34(5,(u32)slot2,LIVE(3),1,0);
    assert(slot2[MACROS_RECORD]==0x55);
    q34(6,LIVE(8),(u32)slot,1,0);
    macros_set_default(&b);assert(same(&macros_live[8],&b));

    /* A failed native codec (result 0) changes nothing. */
    q34(6,LIVE(9),(u32)slot,0,0x1600);assert(same(&macros_live[9],&b));

    /* Damaged record or out-of-range field: empty macros. */
    slot[MACROS_RECORD+20]^=1;q34(6,LIVE(10),(u32)slot,1,0x1600);assert(same(&macros_live[10],&b));
    slot[MACROS_RECORD+20]^=1;q34(6,LIVE(10),(u32)slot,1,0x1600);assert(same(&macros_live[10],&a));
    q34(5,(u32)slot,LIVE(3),1,0x1600);
    slot[MACROS_RECORD+4]=200;put32(slot+MACROS_RECORD+176,fnv(slot+MACROS_RECORD,176));
    q34(6,LIVE(11),(u32)slot,1,0x1600);assert(same(&macros_live[11],&b));
    /* A name with a control character, or a nonzero reserved byte: empty. */
    q34(5,(u32)slot,LIVE(3),1,0x1600);
    slot[MACROS_RECORD+112+3]=7;put32(slot+MACROS_RECORD+176,fnv(slot+MACROS_RECORD,176));
    q34(6,LIVE(11),(u32)slot,1,0x1600);assert(same(&macros_live[11],&b));
    q34(5,(u32)slot,LIVE(3),1,0x1600);
    slot[MACROS_RECORD+13]=1;put32(slot+MACROS_RECORD+176,fnv(slot+MACROS_RECORD,176));
    q34(6,LIVE(11),(u32)slot,1,0x1600);assert(same(&macros_live[11],&b));
    /* The record stops before COMP's [15d0h, 15e0h). */
    assert(MACROS_RECORD+MACROS_RECORD_BYTES<=0x15d0u);
    /* A 0.1.x record (PMC1, 112 bytes) still loads: unipolar, no names. */
    {
        struct macros_set v1;u32 m,d,k;volatile u8 *r=slot+MACROS_RECORD;
        memset(slot+MACROS_RECORD,0,MACROS_RECORD_BYTES);
        macros_set_copy(&v1,&a);v1.bipolar=0;memset(v1.name,0,sizeof v1.name);
        put32(r,0x504d4331u);
        for(m=0;m<8;m++)r[4+m]=v1.value[m];
        for(m=0,k=12;m<8;m++)for(d=0;d<4;d++,k+=3){r[k]=v1.dest[m][d].track;r[k+1]=v1.dest[m][d].slot;r[k+2]=(u8)v1.dest[m][d].depth;}
        put32(r+108,fnv(r,108));
        q34(6,LIVE(15),(u32)slot,1,0x1600);assert(same(&macros_live[15],&v1));
        r[50]^=1;q34(6,LIVE(15),(u32)slot,1,0x1600);assert(same(&macros_live[15],&b));
        q34(5,(u32)slot,LIVE(3),1,0x1600);                /* written back as PMC2 */
        assert(be32(r)==MACROS_MAGIC);
    }

    /* NEW clears; COPY live -> side buffer -> live keeps the macros. */
    q34(2,LIVE(7),0,MACROS_KIT_BYTES,0);assert(same(&macros_live[7],&b));
    memset(side_kit,0x33,sizeof side_kit);
    q34(1,(u32)side_kit,LIVE(3),MACROS_KIT_BYTES,0);
    q34(1,LIVE(12),(u32)side_kit,MACROS_KIT_BYTES,0);assert(same(&macros_live[12],&a));
    /* The side Kit changed under us: its entry is stale, so empty. */
    side_kit[100]^=1;q34(1,LIVE(13),(u32)side_kit,MACROS_KIT_BYTES,0);assert(same(&macros_live[13],&b));
    /* A short copy (not a whole Kit) is ignored. */
    q34(1,LIVE(14),LIVE(3),0x123,0);assert(same(&macros_live[14],&b));

    /* Other queries are declined. */
    {u32 args[6]={0};u32 v=0;assert(macros_query(18,args,0,&v)==0 && v==0);}

    /* Mirror re-encode: once per changed Kit, after half a second of quiet. */
    macros_mark_changed(5);macros_mark_changed(5);macros_mark_changed(40);
    for(i=0;i<14;i++)macros_persist_tick();
    assert(!changed[5] && !changed[40]);
    macros_persist_tick();
    assert(changed[5]==1 && changed[40]==1);
    for(i=0;i<30;i++)macros_persist_tick();
    assert(changed[5]==1);

    /* A bank with the state-st service: its LFO3 trailer owns the range, so
     * the slot is never written and a decode gives empty macros. */
    {
        static unsigned char list[3*40];static const unsigned char *head=list;
        memcpy(list,"macros-st",9);memcpy(list+40,"state-st",8);
        host.bank_info=&head;macros_persist_init(&host);
        macros_set_copy(&macros_live[3],&a);
        memset(slot2,0x55,sizeof slot2);
        q34(5,(u32)slot2,LIVE(3),1,0x1600);
        for(i=0;i<MACROS_RECORD_BYTES;i++)assert(slot2[MACROS_RECORD+i]==0x55);
        q34(6,LIVE(3),(u32)slot,1,0x1600);assert(same(&macros_live[3],&b));
        /* Without it ("state-stx" is another id), the range is ours again. */
        memcpy(list+40,"state-stx",9);macros_persist_init(&host);
        macros_set_copy(&macros_live[3],&a);
        q34(5,(u32)slot2,LIVE(3),1,0x1600);assert(be32(slot2+MACROS_RECORD)==MACROS_MAGIC);
        host.bank_info=0;macros_persist_init(&host);macros_set_copy(&macros_live[3],&a);
    }

    /* Pages: every page with names, labels, values, bipolar macros and mutes. */
    {
        static const char *const lab[]={"FREQ","RES","DEC","TUNE","LEV","DEL","REV","DRV"};
        static const struct {u32 page,macro,row,column,track_mode,last,cursor;const char *name;} views[]={
            {MACROS_PAGE_PERF,0,0,0,0,0,0,"perf"},
            {MACROS_PAGE_SETUP,0,0,0,0,0,0,"setup"},
            {MACROS_PAGE_CONFIG,0,1,0,0,0,0,"config"},
            {MACROS_PAGE_RENAME,0,6,0,0,0,0,"rename-list"},
            {MACROS_PAGE_MOD,0,0,1,0,0,0,"modulation"},
            {MACROS_PAGE_MOD,1,0,2,4,0,0,"modulation-bipolar"},
            {MACROS_PAGE_NAME,3,0,0,0,0,2,"name"}};
        u32 v;
        for(i=1;i<=70;i++)labels[i]=lab[i%8];
        macros_set_copy(&macros_live[3],&a);
        macros_live[3].bipolar=0x02;macros_live[3].value[0]=40;macros_live[3].value[1]=90;macros_live[3].value[6]=127;
        macros_live[3].dest[0][0].track=0;macros_live[3].dest[0][0].slot=1;macros_live[3].dest[0][0].depth=17;
        macros_live[3].dest[0][1].track=0;macros_live[3].dest[0][1].slot=2;macros_live[3].dest[0][1].depth=33;
        macros_live[3].dest[0][2].track=11;macros_live[3].dest[0][2].slot=6;macros_live[3].dest[0][2].depth=-24;
        macros_live[3].dest[0][3].track=MACROS_NONE;macros_live[3].dest[0][3].slot=0;macros_live[3].dest[0][3].depth=0;
        mutes_now=(1u<<2)|(1u<<9);
        memcpy(macros_ui.edit,"WOBBLER ",8);
        macros_ui.kit=3;
        for(v=0;v<sizeof views/sizeof views[0];v++){
            u32 lit=0;
            macros_ui.page=views[v].page;macros_ui.macro=views[v].macro;macros_ui.row=views[v].row;
            macros_ui.column=views[v].column;macros_ui.track_mode=views[v].track_mode;
            macros_ui.last=views[v].last;macros_ui.cursor=views[v].cursor;
            macros_render();
            for(i=0;i<256;i++)lit+=__builtin_popcount(macros_pixels[i]);
            assert(lit>150 && lit<7000);
            if(argc>1){snprintf(path,sizeof path,"%s-%s.pbm",argv[1],views[v].name);write_pbm(path);}
        }
    }
    macros_ui.kit=MACROS_KITS;macros_render();      /* no playing Kit: empty page, no crash */
    macros_ui.dirty=1;macros_blit(0);assert(blits==1);

    printf("PASS: macros-st record round trip, slot bounds, damaged/short/failed codecs, copies, mirror re-encode, shared-tail guard, pages\n");
    return 0;
}
