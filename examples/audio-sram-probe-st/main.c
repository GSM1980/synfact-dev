/* SPDX-License-Identifier: GPL-2.0-or-later
 * AUDIO SRAM probe, MAIN's side: SETTINGS > AUDIO SRAM TEST shows what the
 * AUDIO side measured (audio.c). While the page is open it asks for one page
 * of the report at a time, through the mailbox System info uses and by its
 * rules. No project data, storage or native sites. */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include "probe.h"
typedef unsigned int u32;
typedef unsigned char u8;
#define WIN ((volatile u32 *)0x10000800u)
#define KEY_NO 13
#define OWNER 2u                       /* System info's turn: the cursors wait */
#define WAITING 0x100u
#define fw_invalidate ((void (*)(void *))0x400ffe22u)
#define fw_fillrect ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)
static const struct st_machine_host_api *host;
static const struct st_machine_ui_api *ui;
static u32 report[ASP_PAGES*6],have,open,dirty,swallowed,seq,pending,page,age;

const char *asp_label_text(void){return "AUDIO SRAM TEST";}
extern void asp_label(void);
static void release(void){pending=0;if(*host->query_owner==OWNER)*host->query_owner=0;}
static void stop(void){release();*host->query_owner&=~WAITING;}
static void ask(void)
{
    static u32 wait,held;u32 i,head;
    if(pending){
        if(WIN[40]==ASP_REPLY+page && WIN[41]==pending && WIN[6]==(pending<<16|1u)){
            for(i=0;i<6;i++)if(report[6*page+i]!=WIN[42+i]){report[6*page+i]=WIN[42+i];dirty=1;}
            if(!(have>>page&1)){have|=1u<<page;dirty=1;}
            page=(page+1)%ASP_PAGES;release();
        }else if(++age>20)release();   /* lost: ask again */
        return;
    }
    if(++wait<8)return;                /* a page every eight ticks: the counters move */
    if(*host->pool_busy)return;
    if((*host->query_owner&255u)==1){  /* the cursors', as System info 1.3.2 */
        *host->query_owner|=WAITING;
        if(held>=12)ui->wave_idle(0,0);else held++;
        return;
    }
    held=0;
    if(*host->query_owner&255u)return; /* System info's: the next free tick */
    wait=0;
    *host->query_owner=OWNER;age=0;
    seq=(seq+1u)&65535u;if(!seq)seq=1;
    head=seq<<16|ASP_COMMAND;
    WIN[0]=0;WIN[40]=0;WIN[41]=0;WIN[6]=0;
    WIN[2]=page;WIN[3]=0;WIN[4]=ASP_QUERY+head+page;WIN[1]=head;
    __asm__ volatile("":::"memory");
    WIN[0]=ASP_QUERY;pending=seq;
}
struct capture {void *data;u32 unused,manager,invoke;};
static void asp_select(const struct capture *fn)
{
    open=1;dirty=1;have=0;page=0;
    if(fn->data)fw_invalidate((u8 *)fn->data+0x38);
}
static void asp_icon(const struct capture *fn,void *item,void *bmp,int x,int y)
{(void)fn;(void)item;fw_fillrect(bmp,x+2,y+2,x+6,y+6,1);}
static void asp_change(const struct capture *fn,int amount){(void)fn;(void)amount;}
static void asp_settings(void *menu)
{
    static const void *row[]={asp_label,asp_select,asp_icon,asp_change};
    host->additem(menu,row);
}
static u32 be(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static int asp_key(void *brain,void *ev)
{
    const u8 *e=ev;u32 key=be(e+12),flags=be(e+16);
    (void)brain;
    if(!(flags&1)){
        if(swallowed && key==swallowed){swallowed=0;return 1;}
        return open?1:0;
    }
    if(!open)return 0;
    if(key==KEY_NO){open=0;swallowed=KEY_NO;dirty=1;stop();}
    return 1;
}
static int asp_enc(void *brain,void *ev){(void)brain;(void)ev;return open?1:0;}
static void asp_tick(void *ctrl)
{
    if(open)ask();
    if(dirty){dirty=0;((u8 *)ctrl)[0x20]=1;}
}
/* 3x5 font: digits, A-Z, '/' and '.'; y grows upwards, base is the bottom row. */
static const u8 font[38][5]={
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
 {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
 {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
 {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
 {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
 {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
 {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
 {7,1,2,4,7},{1,1,2,4,4},{0,0,0,0,2}};
static const u8 *glyph(char c)
{
    if(c>='0'&&c<='9')return font[c-'0'];
    if(c>='A'&&c<='Z')return font[10+c-'A'];
    if(c=='/')return font[36];
    if(c=='.')return font[37];
    return 0;
}
static void text(void *bmp,int x,int base,const char *s)
{
    int r,c;const u8 *g;
    for(;*s && x<=124;s++){
        if(*s==' '){x+=3;continue;}
        g=glyph(*s);
        if(g)for(r=0;r<5;r++)for(c=0;c<3;c++)
            if(g[r]&(4u>>c))fw_fillrect(bmp,x+c,base-r,x+c,base-r,1);
        x+=4;
    }
}
static char *number(char *p,u32 n)
{
    char t[10];int k=0;
    do{t[k++]=(char)('0'+n%10);n/=10;}while(n);
    while(k)*p++=t[--k];
    return p;
}
static void value(void *bmp,int right,int base,u32 n)
{char s[12],*p=number(s,n);*p=0;text(bmp,right-4*(int)(p-s),base,s);}
static void hex(void *bmp,int x,int base,u32 n)
{char s[9];int i;for(i=0;i<8;i++)s[i]="0123456789ABCDEF"[n>>(28-4*i)&15];s[8]=0;text(bmp,x,base,s);}
/* 20 measurements in CPU cycles (two a timer tick) for 2 KB of code. */
static void asp_draw(void *bmp,void *ctrl)
{
    static const char *const mode[ASP_MODES]={"DDR EMPTY","DDR CACHED","SRAM 1ST","SRAM 2ND","SRAM OPEN"};
    static const char *const body[ASP_BODIES]={"REG","MAC","DDR","LOOP"};
    u32 m,b,i,t,s=report[ASP_STATE];
    (void)ctrl;
    if(!open)return;
    fw_fillrect(bmp,0,0,127,63,0);
    if(have!=(1u<<ASP_PAGES)-1){text(bmp,2,60,"AUDIO SRAM TEST");text(bmp,2,40,"NO ANSWER YET");return;}
    text(bmp,0,63,s&ASP_WRONG?"WRONG":!(s&ASP_RAN)?"NOT RUN":s&ASP_OPEN?"OK":"FAULT");
    if(!(s&ASP_TIMER))text(bmp,0,57,"NO TIMER");
    for(b=0;b<ASP_BODIES;b++)text(bmp,65+(int)b*21-(b==3?16:12),63,body[b]);
    for(m=0;m<ASP_MODES;m++){
        text(bmp,0,51-6*(int)m,mode[m]);
        for(b=0;b<ASP_BODIES;b++){
            i=m*ASP_BODIES+b;t=report[ASP_TICKS+i/2];t=i&1?t&0xffffu:t>>16;
            if(report[ASP_FAULTS]>>m&1)text(bmp,56+(int)b*21,51-6*(int)m,"X");
            else value(bmp,65+(int)b*21,51-6*(int)m,2*t);
        }
    }
    text(bmp,0,20,"LIVE");
    if(s&ASP_HOOKED && report[ASP_BLOCKS]){
        value(bmp,40,20,2*(report[ASP_LIVE]>>16));value(bmp,65,20,2*(report[ASP_LIVE]&0xffffu));
    }else text(bmp,24,20,"OFF");
    text(bmp,0,14,"BLOCKS");value(bmp,65,14,report[ASP_BLOCKS]);
    text(bmp,72,14,"ERRORS");value(bmp,127,14,report[ASP_ERRORS]);
    text(bmp,0,8,"ZONE");
    if(report[ASP_CHANGED])hex(bmp,24,8,report[ASP_CHANGED]);else text(bmp,24,8,"FREE");
    text(bmp,72,8,"NO EXIT");
}
static int asp_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6 || !api->ui->host || api->ui->host->version<12)return 1;
    ui=api->ui;host=api->ui->host;return 0;
}
static const struct st_smz_subscription asp_subscriptions[]={
    {ST_EV_SETTINGS,(void (*)(void))asp_settings},
    {ST_EV_TICK,(void (*)(void))asp_tick},
    {ST_EV_DRAW,(void (*)(void))asp_draw},
    {ST_EV_KEY,(void (*)(void))asp_key},
    {ST_EV_ENC,(void (*)(void))asp_enc}};
const struct st_smz_module audio_sram_probe_module={"AUDIO SRAM TEST",asp_initialize,asp_subscriptions,5};
