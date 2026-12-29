/* SPDX-License-Identifier: GPL-2.0-or-later
 * Sequencer probe (test only, never in a release bank). OS 1.42.
 *
 * Finds on the unit what the 128-step study (docs/SEQ-128-STEPS-FEASIBILITY.md)
 * could not read in the code. A SETTINGS row, SEQ PROBE, opens a list (the
 * whole screen, like System info): ENC A and UP/DOWN move, YES acts on the
 * row, ENC B changes the LED test's values, NO closes it.
 *
 *  SNAP A / SNAP B  memory before and after an action on the unit. Exact
 *      bytes of the playing pattern, the sequencer state (43bd8000, 2 KiB),
 *      the UI globals (444d8000, 64 KiB) and up to three watched 1 KiB
 *      blocks; a hash of every other 1 KiB block of MAIN RAM. A second copy
 *      of A, taken a moment after A, marks what changes by itself.
 *  TRACE  counts the calls of five stock functions and who made them: the
 *      LED setter, the track mirror copy (Track::updateMirror's body), the
 *      lock matrix's lane total and row count, and the named job queue.
 *  LED TEST  lights one LED id, to see which key it is.
 *  GAP SCAN  reads (never writes) the eMMC gap 03400200..0f400000 and lists
 *      each 512 KiB window that is not blank.
 *  HOLDUP  opt in: on the next power-off, after the stock has written its
 *      state image, write up to 128 numbered 32 KiB chunks to the gap's last
 *      4 MiB (0f000000..0f3fffff, which must be blank or the probe's own),
 *      then READ counts how many landed: the power-off margin.
 *
 * Buffers are in the unowned high RAM after Performance FX's windows
 * (47420000..4766ffff, syntakt/high-ram.h); the probe owns them only while it
 * runs. Code sites are written only after their stock bytes are checked.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/storage.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;

#define fw_invalidate ((void (*)(void *))0x400ffe22u)
#define fw_fillrect ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)
#define fw_led ((void (*)(void *,u32,u32,u32))0x40008220u)
#define fw_led_manager ((void *(*)(void))0x4016efa4u)
#define fw_chunk ((void (*)(u32,const void *))0x400bce58u)
#define DTIM (*(volatile u32 *)0xfc07000cu)
#define DTMR (*(volatile u16 *)0xfc070000u)
#define DTRR (*(volatile u32 *)0xfc070004u)
#define PATTERN_NOW (*(volatile u32 *)0x43bd8430u)
#define PATTERNS 0x40a39b34u
#define PATTERN_SIZE 0x2138cu

#define LIST_LINES 10
#define KEY_YES 12
#define KEY_NO 13
#define KEY_UP 14
#define KEY_DOWN 15

/* high RAM */
#define FINE_A ((u8 *)0x47420000u)
#define FINE_A2 ((u8 *)0x47460000u)
#define FINE_B ((u8 *)0x474a0000u)
#define FINE_MAX 0x40000u
#define HASH_A ((u32 *)0x474e0000u)
#define HASH_A2 ((u32 *)0x47560000u)
#define HASH_B ((u32 *)0x475e0000u)
#define SCAN_BUF ((u8 *)0x47660000u)
#define HOLD_BUF ((u32 *)0x47668000u)
#define RAM_FIRST 0x40000000u
#ifndef RAM_LAST
#define RAM_LAST 0x47420000u          /* hashed: [RAM_FIRST, RAM_LAST); a test may shorten it */
#endif
#define BLOCK 1024u
#define BLOCKS ((RAM_LAST-RAM_FIRST)/BLOCK)
#define HASH_PER_TICK 4096u
#define SETTLE_TICKS 30u

extern void seq_probe_t0(void),seq_probe_t1(void),seq_probe_t2(void),seq_probe_t3(void),seq_probe_t4(void),
    seq_probe_holdup_stub(void),seq_probe_label(void),seq_probe_sync(void);
extern u32 seq_probe_lock(void);
extern void seq_probe_unlock(u32),seq_probe_code16(u32,u32);

static const struct st_machine_host_api *host;
static u32 open,cursor,top,dirty,swallowed,tick_count,last_dtim,tick_ticks;

static void zero(void *p,u32 n){u8 *q=p;while(n--)*q++=0;}
static void copy(void *d,const void *s,u32 n){u8 *a=d;const u8 *b=s;while(n--)*a++=*b++;}
static u32 be(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}

/* ---- code sites ---- */
#define TRACE_SITES 5u
static const struct {u32 at;u16 stock[3];void (*stub)(void);} sites[TRACE_SITES+1]={
    {0x40008220u,{0x4fefu,0xfff0u,0x48d7u},seq_probe_t0},   /* + 041c */
    {0x400a7e1au,{0x4fefu,0xffd4u,0x48d7u},seq_probe_t1},   /* + 7cfc */
    {0x400171a0u,{0x4fefu,0xffe8u,0x48d7u},seq_probe_t2},   /* + 047c */
    {0x400170eeu,{0x4fefu,0xfff4u,0x48d7u},seq_probe_t3},   /* + 040c */
    {0x400bdc48u,{0x4201u,0x4e56u,0xff8cu},seq_probe_t4},
    {0x400bd3fau,{0x223cu,0xf0f0u,0xf0f0u},seq_probe_holdup_stub}};
static const u16 site_tail[TRACE_SITES]={0x041cu,0x7cfcu,0x047cu,0x040cu,0};
static u32 be16(u32 at){return (u32)((const volatile u8 *)at)[0]<<8|((const volatile u8 *)at)[1];}
static u32 site_stock(u32 i)
{
    u32 k;
    for(k=0;k<3;k++)if(be16(sites[i].at+2*k)!=sites[i].stock[k])return 0;
    if(i<TRACE_SITES && site_tail[i] && be16(sites[i].at+6)!=site_tail[i])return 0;
    return 1;
}
static u32 site_ours(u32 i)
{
    u32 w=(u32)sites[i].stub;
    return be16(sites[i].at)==0x4ef9u && be16(sites[i].at+2)==w>>16 && be16(sites[i].at+4)==(w&0xffffu);
}
static void site_set(u32 i,u32 on)
{
    u32 at=sites[i].at,w=(u32)sites[i].stub;
    if(on){seq_probe_code16(at+2,w>>16);seq_probe_code16(at+4,w&0xffffu);seq_probe_code16(at,0x4ef9u);}
    else{seq_probe_code16(at,sites[i].stock[0]);seq_probe_code16(at+2,sites[i].stock[1]);
        seq_probe_code16(at+4,sites[i].stock[2]);}
}

/* ---- trace ---- */
#define CALLERS 8u
#define RING 16u
static u32 trace_on,trace_refused;
static u32 calls[TRACE_SITES],last_at[TRACE_SITES],min_gap[TRACE_SITES];
static u32 caller_at[TRACE_SITES][CALLERS],caller_n[TRACE_SITES][CALLERS];
static u32 ring[RING][4],ring_pos,ring_n;
static u32 led_calls[64],led_mode[64],led_pal[64],led_from[64];
void seq_probe_log(u32 site,const u32 *frame)
{
    u32 t=DTIM,k,id;
    if(site>=TRACE_SITES)return;
    calls[site]++;
    if(calls[site]>1 && t-last_at[site]<min_gap[site])min_gap[site]=t-last_at[site];
    last_at[site]=t;
    if(!site){
        id=frame[2];
        if(id<64){led_calls[id]++;led_mode[id]=frame[3];led_pal[id]=frame[4];led_from[id]=frame[0];}
        return;
    }
    for(k=0;k<CALLERS;k++){
        if(caller_at[site][k]==frame[0]){caller_n[site][k]++;break;}
        if(!caller_at[site][k]){caller_at[site][k]=frame[0];caller_n[site][k]=1;break;}
    }
    ring[ring_pos][0]=site;ring[ring_pos][1]=frame[0];ring[ring_pos][2]=frame[1];ring[ring_pos][3]=frame[2];
    ring_pos=(ring_pos+1)%RING;if(ring_n<RING)ring_n++;
}
/* Each site goes in only over its stock bytes; a site another mod already
 * took (LFO3 replaces the lane total and the row count, 2 and 3) is skipped
 * and shown as SKIP. Off puts back only the sites the probe put in. */
static u32 trace_installed;
static void trace_set(u32 on)
{
    u32 i,sr;
    if(on){
        trace_refused=0;
        for(i=0;i<TRACE_SITES;i++)if(!site_stock(i))trace_refused|=1u<<i;
        zero(calls,sizeof calls);zero(caller_at,sizeof caller_at);zero(caller_n,sizeof caller_n);
        zero(led_calls,sizeof led_calls);ring_pos=ring_n=0;
        for(i=0;i<TRACE_SITES;i++)min_gap[i]=0xffffffffu;
    }
    sr=seq_probe_lock();
    for(i=0;i<TRACE_SITES;i++){
        if(on && !(trace_refused&1u<<i)){site_set(i,1);trace_installed|=1u<<i;}
        else if(!on && trace_installed&1u<<i && site_ours(i)){site_set(i,0);trace_installed&=~(1u<<i);}
    }
    seq_probe_sync();seq_probe_unlock(sr);
    trace_on=on;
}

/* ---- snapshots ---- */
#define FINE_REGIONS 6u
#define WATCH 3u
#define RUNS 64u
#define COARSE 64u
static u32 region_at[FINE_REGIONS],region_len[FINE_REGIONS],regions,fine_bytes;
static u32 watch_at[WATCH],watches;
/* state: 0 none, 1 hashing A, 2 settling, 3 hashing A2, 4 A ready, 5 hashing B, 6 diff ready */
static u32 snap_state,hash_pos,settle;
static u32 run_at[RUNS],run_len[RUNS],run_old[RUNS],run_new[RUNS],runs,runs_more;
static u32 coarse_at[COARSE],coarses,coarse_more;
static void fine_copy(u8 *dst)
{
    u32 i;u8 *p=dst;
    for(i=0;i<regions;i++){copy(p,(const void *)region_at[i],region_len[i]);p+=region_len[i];}
}
static void regions_build(void)
{
    u32 p=PATTERN_NOW,i,n=0;
    regions=0;
    if(p>=PATTERNS && p<PATTERNS+128u*PATTERN_SIZE && !((p-PATTERNS)%PATTERN_SIZE)){
        region_at[regions]=p;region_len[regions++]=PATTERN_SIZE;}
    region_at[regions]=0x43bd8000u;region_len[regions++]=0x800u;
    region_at[regions]=0x444d8000u;region_len[regions++]=0x10000u;
    for(i=0;i<watches;i++){region_at[regions]=watch_at[i];region_len[regions++]=BLOCK;}
    for(i=0;i<regions;i++)n+=region_len[i];
    fine_bytes=n;
}
static u32 in_regions(u32 at)
{
    u32 i;
    for(i=0;i<regions;i++)if(at+BLOCK>region_at[i] && at<region_at[i]+region_len[i])return 1;
    return 0;
}
static u32 hash_block(const u32 *p)
{
    u32 h=0x811c9dc5u,i;
    for(i=0;i<BLOCK/4;i++)h=(h<<5|h>>27)^p[i];
    return h;
}
/* One tick of hashing into out; nonzero when done. */
static u32 hash_some(u32 *out)
{
    u32 end=hash_pos+HASH_PER_TICK;
    if(end>BLOCKS)end=BLOCKS;
    for(;hash_pos<end;hash_pos++)out[hash_pos]=hash_block((const u32 *)(RAM_FIRST+hash_pos*BLOCK));
    return hash_pos>=BLOCKS;
}
static u32 word_at(const u8 *p,u32 off,u32 len)
{
    u32 w=0,k;
    for(k=0;k<4;k++)w=w<<8|(off+k<len?p[off+k]:0);
    return w;
}
static void diff(void)
{
    u32 r,i,base=0,start,gap;
    runs=runs_more=coarses=coarse_more=0;
    for(r=0;r<regions;r++){
        const u8 *a=FINE_A+base,*a2=FINE_A2+base,*b=FINE_B+base;u32 len=region_len[r];
        for(i=0;i<len;){
            if(a[i]==b[i] || a[i]!=a2[i]){i++;continue;}
            start=i;gap=0;
            for(i++;i<len && gap<4;i++){
                if(a[i]!=b[i] && a[i]==a2[i])gap=0;else gap++;
            }
            if(runs<RUNS){run_at[runs]=region_at[r]+start;run_len[runs]=i-gap-start;
                run_old[runs]=word_at(a,start,len);run_new[runs]=word_at(b,start,len);runs++;}
            else runs_more++;
        }
        base+=len;
    }
    for(i=0;i<BLOCKS;i++){
        if(HASH_A[i]==HASH_B[i] || HASH_A[i]!=HASH_A2[i])continue;
        if(in_regions(RAM_FIRST+i*BLOCK))continue;
        if(coarses<COARSE)coarse_at[coarses++]=RAM_FIRST+i*BLOCK;else coarse_more++;
    }
}
static void snap_tick(void)
{
    switch(snap_state){
    case 1:if(hash_some(HASH_A)){snap_state=2;settle=SETTLE_TICKS;}dirty=1;break;
    case 2:if(!--settle){fine_copy(FINE_A2);hash_pos=0;snap_state=3;}break;
    case 3:if(hash_some(HASH_A2))snap_state=4;dirty=1;break;
    case 5:if(hash_some(HASH_B)){diff();snap_state=6;}dirty=1;break;
    }
}

/* ---- the eMMC gap ---- */
#define GAP_FIRST 0x03400200u
#ifndef GAP_END
#define GAP_END 0x0f400000u              /* a test may shorten the scan */
#endif
#define GAP_BASE 0x03400000u
#define WINDOW 0x80000u
#define WINDOWS ((GAP_END-GAP_BASE)/WINDOW)
#define CHUNK 0x8000u
#define USED_LIST 48u
static u32 scan_on,scan_at,scan_done,scan_error,used_count;
static u8 used[WINDOWS];
static u32 used_at[USED_LIST],used_word[USED_LIST],used_listed;
static int card_read(u32 byte,u32 bytes,void *to)
{
    const struct st_storage_io *io=host->storage;
    if(!io || !io->read || !io->sectors || !io->sectors())return -1;
    return io->read(byte>>9,bytes,to);
}
static u32 blank(const u8 *p,u32 n,u32 *first)
{
    u32 i;u8 v=p[0];
    if(v && v!=0xffu){*first=0;return 0;}
    for(i=1;i<n;i++)if(p[i]!=v){*first=i&~3u;return 0;}
    return 1;
}
static void scan_tick(void)
{
    u32 n,w,first;
    if(!scan_on)return;
    n=scan_at==GAP_FIRST?CHUNK-0x200u:CHUNK;
    if(card_read(scan_at,n,SCAN_BUF)){scan_error++;scan_on=0;dirty=1;return;}
    if(!blank(SCAN_BUF,n,&first)){
        w=(scan_at-GAP_BASE)/WINDOW;
        if(!used[w]){used[w]=1;used_count++;
            if(used_listed<USED_LIST){used_at[used_listed]=scan_at+first;used_word[used_listed]=be(SCAN_BUF+first);used_listed++;}}
    }
    scan_at+=n;
    if(scan_at>=GAP_END){scan_on=0;scan_done=1;}
    if(!(tick_count&7u))dirty=1;
}
static void scan_start(void)
{
    zero(used,sizeof used);used_count=used_listed=0;scan_at=GAP_FIRST;scan_done=0;scan_error=0;scan_on=1;
}

/* ---- the power-off hold-up test ---- */
#define HOLD_FIRST 0x0f000000u
#define HOLD_CHUNKS 128u
#define HOLD_MAGIC 0x53514855u             /* "SQHU" */
static u32 hold_armed,hold_run,hold_refused,hold_read,hold_n,hold_last_ok,hold_ticks,hold_seen_run;
static u32 hold_pattern(u32 run,u32 i){return (i*0x9e3779b1u)^run;}
void seq_probe_holdup(void)
{
    u32 i;
    if(!hold_armed)return;
    for(i=0;i<HOLD_CHUNKS;i++){
        HOLD_BUF[0]=HOLD_MAGIC;HOLD_BUF[1]=hold_run;HOLD_BUF[2]=i;HOLD_BUF[3]=DTIM;
        fw_chunk((HOLD_FIRST>>9)+i*(CHUNK>>9),HOLD_BUF);
    }
}
/* 1 refused: scan not done; 2 the area holds other data; 3 code not stock; 4 read error */
static void hold_arm(u32 on)
{
    u32 i,sr,first;
    if(!on){
        if(hold_armed && site_ours(TRACE_SITES)){
            sr=seq_probe_lock();site_set(TRACE_SITES,0);seq_probe_sync();seq_probe_unlock(sr);}
        hold_armed=0;return;
    }
    if(!scan_done){hold_refused=1;return;}
    for(i=0;i<HOLD_CHUNKS;i++){
        if(card_read(HOLD_FIRST+i*CHUNK,512,SCAN_BUF)){hold_refused=4;return;}
        if(be(SCAN_BUF)!=HOLD_MAGIC && !blank(SCAN_BUF,512,&first)){hold_refused=2;return;}
    }
    if(!site_stock(TRACE_SITES)){hold_refused=3;return;}
    hold_refused=0;hold_run=DTIM|1u;
    for(i=4;i<CHUNK/4;i++)HOLD_BUF[i]=hold_pattern(hold_run,i);
    hold_armed=1;
    sr=seq_probe_lock();site_set(TRACE_SITES,1);seq_probe_sync();seq_probe_unlock(sr);
}
static void hold_check(void)
{
    u32 i,t0=0,t1=0,*w=(u32 *)SCAN_BUF;
    hold_n=0;hold_last_ok=0;hold_ticks=0;hold_seen_run=0;hold_read=1;
    for(i=0;i<HOLD_CHUNKS;i++){
        if(card_read(HOLD_FIRST+i*CHUNK,512,SCAN_BUF)){hold_read=2;return;}
        if(w[0]!=HOLD_MAGIC || w[2]!=i)break;
        if(!i){hold_seen_run=w[1];t0=w[3];}
        else if(w[1]!=hold_seen_run)break;
        t1=w[3];hold_n++;
    }
    hold_ticks=t1-t0;
    if(!hold_n)return;
    if(card_read(HOLD_FIRST+(hold_n-1)*CHUNK,CHUNK,SCAN_BUF)){hold_read=2;return;}
    hold_last_ok=1;
    for(i=4;i<CHUNK/4;i++)if(w[i]!=hold_pattern(hold_seen_run,i)){hold_last_ok=0;break;}
}

/* ---- LED test ---- */
static u32 led_id=40,led_test_mode=1,led_test_pal=20;

/* ---- text ---- */
static char *put(char *p,const char *s){while(*s)*p++=*s++;*p=0;return p;}
static char *hex(char *p,u32 n,u32 digits)
{
    int s;for(s=(int)digits*4-4;s>=0;s-=4)*p++="0123456789ABCDEF"[(n>>s)&15];
    *p=0;return p;
}
static char *dec(char *p,u32 n)
{
    char t[10];u32 k=0;
    do{t[k++]=(char)('0'+n%10);n/=10;}while(n);
    while(k)*p++=t[--k];
    *p=0;return p;
}
static char upper(char c){return c>='a' && c<='z'?(char)(c-32):c;}
static const u8 font[41][5]={
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
 {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
 {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
 {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
 {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
 {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
 {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
 {7,1,2,4,7},
 {0,0,7,0,0},{5,1,2,4,5},{0,2,0,2,0},{0,0,0,0,2},{1,1,2,4,4}};
static const u8 *glyph(char c)
{
    if(c>='0'&&c<='9')return font[c-'0'];
    c=upper(c);
    if(c>='A'&&c<='Z')return font[10+c-'A'];
    switch(c){case '-':return font[36];case '%':return font[37];
    case ':':return font[38];case '.':return font[39];case '/':return font[40];
    default:return 0;}
}
static void draw_text(void *bmp,int x,int base,const char *s,u32 ink)
{
    int r,c;const u8 *g;
    while(*s && x<=124){if(*s==' '){s++;x+=4;continue;}
        g=glyph(*s++);if(g)for(r=0;r<5;r++)for(c=0;c<3;c++)
        if(g[r]&(4u>>c))fw_fillrect(bmp,x+c,base-r,x+c,base-r,ink);
        x+=4;}
}

/* ---- the list ---- */
enum {R_SNAP_A,R_SNAP_B,R_RUN,R_BLOCK,R_TRACE,R_MIRROR,R_JOBS,R_LANES,R_CALLER,R_RING,R_LED,
      R_LED_ID,R_LED_MODE,R_LED_PAL,R_SCAN,R_USED,R_HOLD,R_HOLD_READ,R_TIMER,R_END};
static u32 callers_listed(u32 *site_of,u32 *slot_of,u32 want)
{
    u32 s,k,n=0;
    for(s=1;s<TRACE_SITES;s++)for(k=0;k<CALLERS && caller_at[s][k];k++){
        if(n==want && site_of){*site_of=s;*slot_of=k;}
        n++;
    }
    return n;
}
static u32 leds_listed(u32 want)
{
    u32 id,n=0;
    for(id=17;id<64;id++)if(led_calls[id]){if(n==want)return id;n++;}
    return want==0xffffffffu?n:64;
}
static u32 kind_count(u32 kind)
{
    switch(kind){
    case R_RUN:return snap_state==6?runs:0;
    case R_BLOCK:return snap_state==6?coarses:0;
    case R_CALLER:return callers_listed(0,0,0xffffffffu);
    case R_RING:return ring_n;
    case R_LED:return leds_listed(0xffffffffu);
    case R_USED:return used_listed;
    default:return 1;
    }
}
static u32 row_kind(u32 row,u32 *index)
{
    u32 k,n;
    for(k=0;k<R_END;k++){n=kind_count(k);if(row<n){*index=row;return k;}row-=n;}
    *index=0;return R_END;
}
static u32 rows(void){u32 k,n=0;for(k=0;k<R_END;k++)n+=kind_count(k);return n;}
static const char *snap_text(void)
{
    switch(snap_state){
    case 0:return "-";case 1:case 3:return "HASHING";case 2:return "SETTLING";
    case 4:return "A READY";case 5:return "HASHING B";default:return "DIFF READY";}
}
static void row_text(u32 row,char *o)
{
    u32 i,k=row_kind(row,&i),s,slot,id;char *p=o;
    *p=0;
    switch(k){
    case R_SNAP_A:p=put(p,"SNAP A ");p=put(p,snap_text());if(snap_state)p=put(p," "),p=dec(p,fine_bytes/1024u),p=put(p,"K");break;
    case R_SNAP_B:p=put(p,"SNAP B ");if(snap_state==6){p=put(p,"RUNS ");p=dec(p,runs+runs_more);p=put(p," BLK ");p=dec(p,coarses+coarse_more);}
        else p=put(p,snap_state==4?"READY":"NEEDS A");break;
    case R_RUN:p=hex(p,run_at[i],8);p=put(p," ");p=dec(p,run_len[i]);p=put(p," ");p=hex(p,run_old[i],8);
        p=put(p," ");p=hex(p,run_new[i],8);break;
    case R_BLOCK:{u32 w;p=put(p,"BLK ");p=hex(p,coarse_at[i],8);
        for(w=0;w<watches;w++)if(watch_at[w]==coarse_at[i])p=put(p," WATCHED");break;}
    case R_TRACE:p=put(p,"TRACE ");p=put(p,trace_on?"ON":"OFF");
        if(trace_refused){u32 k;p=put(p," SKIP");
            for(k=0;k<TRACE_SITES;k++)if(trace_refused&1u<<k){p=put(p," ");p=dec(p,k);}}break;
    case R_MIRROR:p=put(p,"TRKMIR ");p=dec(p,calls[1]);p=put(p," MIN ");p=dec(p,calls[1]>1?min_gap[1]:0);break;
    case R_JOBS:p=put(p,"JOBS ");p=dec(p,calls[4]);p=put(p," MIN ");p=dec(p,calls[4]>1?min_gap[4]:0);break;
    case R_LANES:p=put(p,"LANES ");p=dec(p,calls[2]);p=put(p," ROWS ");p=dec(p,calls[3]);
        p=put(p," LED ");p=dec(p,calls[0]);break;
    case R_CALLER:s=slot=0;callers_listed(&s,&slot,i);p=put(p,"S");p=dec(p,s);p=put(p," ");
        p=hex(p,caller_at[s][slot],8);p=put(p," ");p=dec(p,caller_n[s][slot]);break;
    case R_RING:{u32 *e=ring[(ring_pos+RING-ring_n+i)%RING];
        p=put(p,"R");p=dec(p,e[0]);p=put(p," ");p=hex(p,e[1],8);p=put(p," ");p=hex(p,e[2],8);
        p=put(p," ");p=hex(p,e[3],8);break;}
    case R_LED:id=leds_listed(i);p=put(p,"LED ");p=dec(p,id);p=put(p," M");p=dec(p,led_mode[id]);
        p=put(p," P");p=dec(p,led_pal[id]);p=put(p," ");p=hex(p,led_from[id],8);p=put(p," ");
        p=dec(p,led_calls[id]);break;
    case R_LED_ID:p=put(p,"LED TEST ID ");p=dec(p,led_id);break;
    case R_LED_MODE:p=put(p,"LED TEST MODE ");p=dec(p,led_test_mode);break;
    case R_LED_PAL:p=put(p,"LED TEST PALETTE ");p=dec(p,led_test_pal);break;
    case R_SCAN:p=put(p,"GAP SCAN ");
        if(scan_error)p=put(p,"READ ERROR");
        else if(scan_on||scan_done){p=dec(p,(scan_at-GAP_BASE)>>20);p=put(p,"/192M USED ");p=dec(p,used_count);}
        else p=put(p,"-");break;
    case R_USED:p=put(p,"USED ");p=hex(p,used_at[i],8);p=put(p," ");p=hex(p,used_word[i],8);break;
    case R_HOLD:p=put(p,"HOLDUP ");
        if(hold_armed)p=put(p,"ARMED");
        else switch(hold_refused){case 1:p=put(p,"SCAN FIRST");break;case 2:p=put(p,"AREA NOT BLANK");break;
            case 3:p=put(p,"NOT STOCK");break;case 4:p=put(p,"READ ERROR");break;default:p=put(p,"OFF");}
        break;
    case R_HOLD_READ:p=put(p,"HOLDUP READ ");
        if(hold_read==1){p=dec(p,hold_n);p=put(p,hold_last_ok?" OK ":" PART ");p=dec(p,hold_ticks);}
        else if(hold_read==2)p=put(p,"ERROR");else p=put(p,"-");break;
    case R_TIMER:p=put(p,"DTMR ");p=hex(p,DTMR,4);p=put(p," RR ");p=hex(p,DTRR,8);p=put(p," T ");
        p=dec(p,tick_ticks);break;
    }
    *p=0;
}
static void move(int delta)
{
    u32 n=rows();
    if(delta<0){if(cursor)cursor--;}
    else if(delta>0 && cursor+1<n)cursor++;
    if(cursor<top)top=cursor;
    if(cursor>=top+LIST_LINES)top=cursor-LIST_LINES+1;
    dirty=1;
}
static void yes(void)
{
    u32 i,k=row_kind(cursor,&i),w;
    switch(k){
    case R_SNAP_A:if(snap_state==1||snap_state==2||snap_state==3||snap_state==5)break;
        regions_build();if(fine_bytes>FINE_MAX)break;
        fine_copy(FINE_A);hash_pos=0;snap_state=1;break;
    case R_SNAP_B:if(snap_state!=4 && snap_state!=6)break;
        fine_copy(FINE_B);hash_pos=0;snap_state=5;break;
    case R_BLOCK:
        for(w=0;w<watches;w++)if(watch_at[w]==coarse_at[i]){watch_at[w]=watch_at[--watches];return;}
        if(watches<WATCH)watch_at[watches++]=coarse_at[i];
        break;
    case R_TRACE:trace_set(!trace_on);break;
    case R_LED_ID:case R_LED_MODE:case R_LED_PAL:fw_led(fw_led_manager(),led_id,led_test_mode,led_test_pal);break;
    case R_SCAN:if(scan_on)scan_on=0;else scan_start();break;
    case R_HOLD:hold_arm(!hold_armed);break;
    case R_HOLD_READ:hold_check();break;
    }
    dirty=1;
}
static void value(int delta)
{
    u32 i,k=row_kind(cursor,&i);
    if(k==R_LED_ID){if(delta<0&&led_id)led_id--;else if(delta>0&&led_id<63)led_id++;}
    else if(k==R_LED_MODE){if(delta<0&&led_test_mode)led_test_mode--;else if(delta>0&&led_test_mode<15)led_test_mode++;}
    else if(k==R_LED_PAL){if(delta<0&&led_test_pal)led_test_pal--;else if(delta>0&&led_test_pal<63)led_test_pal++;}
    else return;
    dirty=1;
}

/* ---- events ---- */
const char *seq_probe_label_text(void){return "SEQ PROBE";}
struct capture {void *data;u32 unused,manager,invoke;};
static void probe_select(const struct capture *fn)
{
    open=1;cursor=0;top=0;dirty=1;
    if(fn->data)fw_invalidate((u8 *)fn->data+0x38);
}
static void probe_icon(const struct capture *fn,void *item,void *bmp,int x,int y)
{(void)fn;(void)item;(void)bmp;(void)x;(void)y;}
static void probe_change(const struct capture *fn,int amount){(void)fn;(void)amount;}
static void probe_settings(void *menu)
{
    static const void *row[]={seq_probe_label,probe_select,probe_icon,probe_change};
    host->additem(menu,row);
}
static int probe_key(void *brain,void *ev)
{
    const u8 *e=ev;u32 key=be(e+12),flags=be(e+16);
    (void)brain;
    if(!(flags&1)){
        if(swallowed && key==swallowed){swallowed=0;return 1;}
        return open?1:0;
    }
    if(!open)return 0;
    if(key==KEY_YES)yes();
    else if(key==KEY_NO){open=0;swallowed=KEY_NO;dirty=1;}
    else if(key==KEY_UP)move(-1);
    else if(key==KEY_DOWN)move(1);
    return 1;
}
static int probe_enc(void *brain,void *ev)
{
    const u8 *e=ev;u32 encoder=be(e+12);int delta=(int)be(e+16);
    (void)brain;
    if(!open)return 0;
    if(encoder==1 && delta)move(delta>0?1:-1);
    else if(encoder==2 && delta)value(delta);
    return 1;
}
static void probe_tick(void *ctrl)
{
    u32 t=DTIM;
    if(last_dtim)tick_ticks=t-last_dtim;
    last_dtim=t;tick_count++;
    snap_tick();scan_tick();
    if(dirty && open){dirty=0;((u8 *)ctrl)[0x20]=1;}
}
static void probe_draw(void *bmp,void *ctrl)
{
    char line[48];u32 n,k,row;int base;
    (void)ctrl;
    if(!open)return;
    n=rows();
    fw_fillrect(bmp,0,0,127,63,0);
    for(k=0;k<LIST_LINES && top+k<n;k++){
        row=top+k;base=60-6*(int)k;
        row_text(row,line);
        if(row==cursor){fw_fillrect(bmp,0,base-5,127,base+1,1);draw_text(bmp,2,base,line,0);}
        else draw_text(bmp,2,base,line,1);
    }
}
static int probe_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6 || !api->ui->host || api->ui->host->version<12)return 1;
    host=api->ui->host;return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_SETTINGS,(void (*)(void))probe_settings},
    {ST_EV_TICK,(void (*)(void))probe_tick},
    {ST_EV_DRAW,(void (*)(void))probe_draw},
    {ST_EV_KEY,(void (*)(void))probe_key},
    {ST_EV_ENC,(void (*)(void))probe_enc}};
const struct st_smz_module seq_probe_module={"SEQ PROBE",probe_initialize,subscriptions,5};
