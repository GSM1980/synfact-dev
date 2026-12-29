/* Actual System info C; only the native clock/UI boundaries are doubled. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
static unsigned int snapshots,peaks,peak_longest=95,peak_on=1,invalidations,draws;
static unsigned int core_pool_busy[1]={1},core_pool_query_owner[1];
static void core_clock_snapshot(unsigned int *out)
{snapshots++;out[0]=snapshots*100000u;out[1]=snapshots*20000u;out[2]=0;}
/* Host API 24: 1000 MAIN audio interrupts per 100000 timer ticks, so a period
 * of 100 ticks; the longest starts over at each call. */
static int clock_peak(unsigned int *out)
{if(!peak_on)return 0;peaks++;out[0]=peaks*100000u;out[1]=peaks*1000u;out[2]=peak_longest;return 1;}
#define SI_CLOCK_PEAK(out) clock_peak(out)
static void core_additem(void *menu,const void *row){(void)menu;(void)row;}
static void fw_invalidate(void *view){(void)view;invalidations++;}
static void fw_fillrect(void *b,int a,int c,int d,int e,unsigned int f)
{(void)b;(void)a;(void)c;(void)d;(void)e;(void)f;draws++;}
static void fw_bitmap_ctor(void *b,unsigned int w,unsigned int h,const void *i,const void *m)
{(void)b;(void)w;(void)h;(void)i;(void)m;}
static void fw_bitmap_dtor(void *b){(void)b;}
static void fw_blit(void *a,const void *b,int x,int y,unsigned int m)
{(void)a;(void)b;(void)x;(void)y;(void)m;}
static void si_label(void){}
/* The core's cursor tick: collects the reply of a query left out (collect_after
 * calls later) and, with the waiting bit set, posts no new one. */
static unsigned int collects,collect_after=1;
static void collect(void)
{if((core_pool_query_owner[0]&255u)==1 && ++collects>=collect_after)core_pool_query_owner[0]&=0x100u;}
#define SI_COLLECT_CURSORS() collect()
/* The mod lists (host API 12): zero-terminated 40-byte records, core first. */
static unsigned char core_list[3*40],bank_list[2*40];
static const unsigned char *bank_ptr;
#define SI_CORE_INFO core_list
#define SI_BANK_INFO bank_ptr
#define ST_SYSTEM_INFO_MODULE 1
#include "../out/system-info-tests/system-info-under-test.c"
static unsigned char ctrl[64];
static unsigned int step(void)
{ctrl[0x20]=0;si_tick(ctrl);return ctrl[0x20];}
static void put_be(unsigned char *p,unsigned int v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static int key(unsigned int k,unsigned int flags){unsigned char e[24];memset(e,0,sizeof e);put_be(e+12,k);put_be(e+16,flags);return si_key(0,e);}
static int enc(unsigned int which,int delta){unsigned char e[24];memset(e,0,sizeof e);put_be(e+12,which);put_be(e+16,(unsigned int)delta);return si_enc(0,e);}
/* Opens the list, presses YES on METERS, then NO closes it (press and release). */
static void toggle_meters(void){struct capture toggle={0};si_select(&toggle);key(KEY_YES,1);key(KEY_NO,1);key(KEY_NO,0);}
int main(void)
{
    unsigned int i,paints=0,before,generation;struct capture toggle={0};
    assert(VirtualAlloc((void *)0x10000000u,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==(void *)0x10000000u);
    memcpy(core_list,"core",4);memcpy(core_list+24,"1.1",3);
    memcpy(bank_list,"arp-st",6);memcpy(bank_list+24,"1.1",3);bank_ptr=bank_list;
    assert(!step() && !snapshots);toggle_meters();assert(enabled && !list_open);
    /* First paint is immediate, even though the first measurement is later. */
    assert(step() && !strcmp(line,"M--% MPK--% / A--% APK--%"));
    for(i=2;i<=1800;i++)paints+=!!step();
    /* One line now: it repaints once, when the first readings arrive. */
    assert(snapshots==60 && peaks==60 && paints==1);
    assert(values[0]==80 && values[1]==95 && !strcmp(line,"M80% MPK95% / A--% APK--%"));
    peak_longest=130;update();assert(values[1]==130); /* a late MAIN interrupt reads above 100 */
    peak_longest=95;update();
    ctrl[0x20]=7;si_tick(ctrl);assert(ctrl[0x20]==7); /* Keep native invalidations. */
    before=draws;si_draw(0,0);assert(draws>before);before=draws;
    si_draw(0,0);assert(draws>before); /* Never suppress a requested native draw. */
    values[0]=values[2]=100;values[1]=values[3]=999;assert(format());
    assert(!strcmp(line,"M100% MPK999% / A100% APK999%") && strlen(line)<sizeof(line));
    assert(!format());values[1]=values[3]=UNKNOWN;assert(format());
    assert(!strcmp(line,"M100% MPK--% / A100% APK--%"));
    /* The longest line fits the header: its last glyph starts at x 124. */
    {int x=20;const char *s="M100% MPK999% / A100% APK999%";for(;s[1];s++)x+=*s==' '?2:4;assert(x==124 && glyph(*s));}
    assert(glyph('/')==font[40]);
    /* Polling/acceptance of the AUDIO query still occurs between UI updates. */
    core_pool_busy[0]=0;step();generation=pending;assert(generation && core_pool_query_owner[0]==2);
    step();assert(pending==generation && audio_age==1);
    WIN[40]=REPLY_MAGIC;WIN[41]=generation;WIN[6]=generation<<16|1u;
    for(i=0;i<6;i++)WIN[42+i]=100+i;
    step();assert(!pending && !core_pool_query_owner[0] && audio[0]==100 && audio[4]==104 && audio[5]==105);
    /* That first reply only primes (1.3.1: a reading needs the blocks after it). */
    assert(audio_primed && !window[2]);
    /* Core 2.11, PK: the longest block over one block period (elapsed / blocks). */
    audio_primed=1;audio_previous[0]=0;audio_previous[1]=0;audio_previous[2]=0;audio_previous[3]=1;audio_age=0;
    audio[0]=65000;audio[1]=100000;audio[2]=0x48000000u;audio[3]=1000;audio[4]=1;audio[5]=98;
    take_reply();update();assert(values[2]==65 && values[3]==98);
    audio_previous[0]=0;audio_previous[1]=0;audio_previous[2]=0;audio[3]=1000;audio[5]=150;
    take_reply();update();assert(values[3]==150);
    /* 1.3.1: every reply in a window counts. Two replies, 500 blocks each:
     * A is the mean over both, APK the longer of their two longest. */
    audio[0]=65000+20000;audio[1]=100000+50000;audio[3]=1500;audio[5]=120;take_reply();
    audio[0]=85000+40000;audio[1]=150000+50000;audio[3]=2000;audio[5]=90;take_reply();
    update();assert(values[2]==60 && values[3]==120*1000/(100000/100));
    /* No reply in a window: the reading holds, then reads -- (AUDIO_HOLD). */
    for(i=1;i<AUDIO_HOLD;i++){update();assert(values[2]==60);}
    update();assert(values[2]==UNKNOWN && values[3]==UNKNOWN);
    /* A new epoch (core 2.15: AUDIO's timing restarted) never spans the gap. */
    audio[0]=999999;audio[1]=999999;audio[3]=9000;audio[4]=2;audio[5]=500;take_reply();
    assert(audio_primed && !window[2]);
    audio[0]+=30000;audio[1]+=100000;audio[3]+=1000;audio[5]=95;take_reply();
    update();assert(values[2]==30 && values[3]==95);
    /* An older core's reply carries on = 1 every time: it reads as one epoch. */
    audio[4]=0;take_reply();assert(!audio_primed);audio[4]=2;
    /* A core before 2.12 (host API 23) has no clock_peak: MPK stays --. */
    peak_on=0;update();assert(values[1]==UNKNOWN && values[0]==80);peak_on=1;
    step();assert(pending && pending!=generation);
    /* 1.3.1 (core 2.15): the sample cursors hold the mailbox; ask for the next
     * turn, then take it as soon as they leave it. */
    WIN[40]=REPLY_MAGIC;WIN[41]=pending;WIN[6]=pending<<16|1u;step();assert(!pending && !core_pool_query_owner[0]);
    core_pool_query_owner[0]=1;step();assert(!pending && core_pool_query_owner[0]==(1u|OWNER_WAITING));
    step();assert(core_pool_query_owner[0]==(1u|OWNER_WAITING));
    core_pool_query_owner[0]=OWNER_WAITING;step();assert(pending && core_pool_query_owner[0]==2);
    /* 1.3.2: a sampler page left with its query out. Nobody else collects it:
     * after CURSOR_TURN ticks System info does, then takes its turn. */
    for(collect_after=1;collect_after<=9;collect_after+=8){
        pending=0;collects=0;core_pool_query_owner[0]=1;
        for(i=0;i<CURSOR_TURN;i++){step();assert(!collects && core_pool_query_owner[0]==(1u|OWNER_WAITING));}
        for(i=0;i<collect_after;i++){assert(!pending);step();}
        assert(collects==collect_after && core_pool_query_owner[0]==OWNER_WAITING);
        step();assert(pending && core_pool_query_owner[0]==2 && !cursor_wait);
    }
    /* A page in view gives it up in time: never collected from here. */
    pending=0;collects=0;core_pool_query_owner[0]=1;for(i=0;i<9;i++)step();
    core_pool_query_owner[0]=OWNER_WAITING;step();assert(pending && !collects && !cursor_wait);
    /* OFF never leaves the request behind. */
    core_pool_query_owner[0]=1u|OWNER_WAITING;pending=0;toggle_meters();assert(core_pool_query_owner[0]==1);
    toggle_meters();core_pool_query_owner[0]=0;step();assert(pending && core_pool_query_owner[0]==2);
    /* OFF requests one removal paint and cancels its own mailbox lease. */
    toggle_meters();assert(!enabled && !pending && !core_pool_query_owner[0]);
    assert(step());before=snapshots;
    for(i=0;i<120;i++)assert(!step());
    assert(snapshots==before);before=draws;si_draw(0,0);assert(draws==before);
    core_pool_busy[0]=1;toggle_meters();assert(step());
    assert(!strcmp(line,"M--% MPK--% / A--% APK--%"));
    /* The list: METERS, the core, then each bank mod; ENC A and the arrows move the cursor,
     * YES on METERS toggles it, NO closes. Its screen paints. */
    {char text_line[48];
    si_select(&toggle);assert(list_open && rows()==3 && cursor==0);
    assert(enabled);row_text(0,text_line);assert(!strcmp(text_line,"METERS ON"));
    row_text(1,text_line);assert(!strcmp(text_line,"CORE 1.1"));
    row_text(2,text_line);assert(!strcmp(text_line,"ARP-ST 1.1"));
    assert(enc(1,1)==1 && cursor==1);assert(key(KEY_DOWN,1)==1 && cursor==2);
    assert(key(KEY_DOWN,1)==1 && cursor==2);assert(enc(1,-1)==1 && cursor==1);
    assert(key(KEY_YES,1)==1 && enabled);       /* YES off METERS changes nothing */
    before=draws;si_draw(0,0);assert(draws>before);
    assert(key(KEY_NO,1)==1 && !list_open);assert(key(KEY_NO,0)==1);assert(key(KEY_YES,0)==0);
    assert(enc(1,1)==0);
    }
    puts("PASS: 1800 ticks / 60 measurement windows / 1 redraw request for steady readings; one line M% MPK% / A% APK%, MAIN and AUDIO peaks, first paint, OFF cleanup, 100%/999%, AUDIO polling and native redraws retained; 1.3.1: every reply counts, held readings, epochs, the cursors' turn");
}
