/* SPDX-License-Identifier: GPL-2.0-or-later
 * Diagnostic only: which parts of MAIN's SRAM change, per USB mode.
 *
 * It only READS SRAM. From the first UI tick it keeps a copy of all 64 KB of
 * MAIN SRAM in DDR and, 4 KB per tick, marks each 64-byte cell that ever
 * changed and each that ever held a nonzero word. The USB controller writes
 * its queues and buffers by DMA, so a cell the CPU or the DMA wrote between
 * two looks shows as changed; a write that leaves the same value does not.
 *
 * SETTINGS > USB SRAM MAP opens the map:
 *   page 1: all 64 KB, a cell = 256 bytes, a row = 8 KB (0x80000000 at the top);
 *   page 2: the USB areas, a cell = 64 bytes, a row = 2 KB:
 *           4 rows from 0x80000000, then 9 rows from 0x80008000.
 * A filled square changed; a hollow one held data but never changed; empty
 * stayed zero. UP/DOWN or PAGE switch pages, YES starts over, NO closes.
 * No machines, project data, storage, native sites or device IO.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define SRAM ((const volatile u32 *)0x80000000u)
#define WORDS 16384u                /* 64 KB */
#define CELLS 1024u                 /* 64-byte cells */
#define CELLS_PER_TICK 64u          /* 4 KB a tick: a full pass in 16 ticks */
#define KEY_YES 12
#define KEY_NO 13
#define KEY_UP 14
#define KEY_DOWN 15
#define KEY_PAGE 18
#define fw_invalidate ((void (*)(void *))0x400ffe22u)
#define fw_fillrect ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)

static const struct st_machine_host_api *host;
static u32 shadow[WORDS];
static u32 changed[CELLS/32],nonzero[CELLS/32];
static u32 next_cell,primed,passes,open,page,dirty,swallowed;

const char *usp_label_text(void){return "USB SRAM MAP";}
extern void usp_label(void);

static void restart(void)
{
    u32 i;
    for(i=0;i<CELLS/32;i++)changed[i]=nonzero[i]=0;
    next_cell=0;primed=0;passes=0;dirty=1;
}
static void sweep(void)
{
    u32 n,cell,w,v,any,diff;
    for(n=0;n<CELLS_PER_TICK;n++){
        cell=next_cell;any=0;diff=0;
        for(w=cell*16;w<cell*16+16;w++){
            v=SRAM[w];any|=v;
            if(primed && v!=shadow[w])diff=1;
            shadow[w]=v;
        }
        if(any)nonzero[cell>>5]|=1u<<(cell&31);
        if(diff)changed[cell>>5]|=1u<<(cell&31);
        if(++next_cell==CELLS){next_cell=0;primed=1;passes++;if(open)dirty=1;}
    }
}
static u32 bit(const u32 *b,u32 cell){return b[cell>>5]>>(cell&31)&1u;}

struct capture {void *data;u32 unused,manager,invoke;};
static void usp_select(const struct capture *fn)
{
    open=1;page=0;dirty=1;
    if(fn->data)fw_invalidate((u8 *)fn->data+0x38);
}
static void usp_icon(const struct capture *fn,void *item,void *bmp,int x,int y)
{(void)fn;(void)item;fw_fillrect(bmp,x+2,y+2,x+6,y+6,1);}
static void usp_change(const struct capture *fn,int amount){(void)fn;(void)amount;}
static void usp_settings(void *menu)
{
    static const void *row[]={usp_label,usp_select,usp_icon,usp_change};
    host->additem(menu,row);
}

static u32 be(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static int usp_key(void *brain,void *ev)
{
    const u8 *e=ev;u32 key=be(e+12),flags=be(e+16);
    (void)brain;
    if(!(flags&1)){
        if(swallowed && key==swallowed){swallowed=0;return 1;}
        return open?1:0;
    }
    if(!open)return 0;
    if(key==KEY_YES)restart();
    else if(key==KEY_NO){open=0;swallowed=KEY_NO;dirty=1;}
    else if(key==KEY_UP || key==KEY_DOWN || key==KEY_PAGE){page^=1;dirty=1;}
    return 1;
}
static int usp_enc(void *brain,void *ev){(void)brain;(void)ev;return open?1:0;}
static void usp_tick(void *ctrl)
{
    sweep();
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
/* One cell at column col of the row whose top is y: 3x3, a 4-pixel pitch. */
static void cell(void *bmp,int col,int y,u32 chg,u32 nz)
{
    int x=col*4;
    if(chg)fw_fillrect(bmp,x,y-2,x+2,y,1);
    else if(nz){fw_fillrect(bmp,x,y-2,x+2,y,1);fw_fillrect(bmp,x+1,y-1,x+1,y-1,0);}
}
/* Draw rows of 32 cells, each `group` 64-byte cells wide, from cell `first`. */
static u32 rows(void *bmp,int y,u32 first,u32 nrows,u32 group)
{
    u32 r,c,k,at,chg,nz,count=0;
    for(r=0;r<nrows;r++)for(c=0;c<32;c++){
        at=first+(r*32+c)*group;chg=nz=0;
        for(k=0;k<group && at+k<CELLS;k++){chg|=bit(changed,at+k);nz|=bit(nonzero,at+k);}
        count+=chg;
        cell(bmp,(int)c,y-(int)(4*r),chg,nz);
    }
    return count;
}
static void usp_draw(void *bmp,void *ctrl)
{
    char line[40],*p;u32 a,b;
    (void)ctrl;
    if(!open)return;
    fw_fillrect(bmp,0,0,127,63,0);
    if(!page){
        a=rows(bmp,56,0,8,4);
        p=line;p=number(p,a);*p=0;
        text(bmp,0,63,"ALL 256B ROW 8K CHG");text(bmp,80,63,line);
    }else{
        a=rows(bmp,56,0,4,1);                 /* 0x80000000..0x80002000 */
        b=rows(bmp,39,512,9,1);               /* 0x80008000..0x8000c800 */
        p=line;p=number(p,a);*p++='/';p=number(p,b);*p=0;
        text(bmp,0,63,"USB 64B ROW 2K CHG");text(bmp,76,63,line);
    }
    p=line;p=number(p,passes);*p=0;
    text(bmp,0,4,"PASS");text(bmp,20,4,line);
    text(bmp,52,4,"YES NEW NO EXIT");
}

static int usp_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6 || !api->ui->host || api->ui->host->version<12)return 1;
    host=api->ui->host;restart();
    return 0;
}
static const struct st_smz_subscription usp_subscriptions[]={
    {ST_EV_SETTINGS,(void (*)(void))usp_settings},
    {ST_EV_TICK,(void (*)(void))usp_tick},
    {ST_EV_DRAW,(void (*)(void))usp_draw},
    {ST_EV_KEY,(void (*)(void))usp_key},
    {ST_EV_ENC,(void (*)(void))usp_enc}};
const struct st_smz_module usb_sram_probe_module={"USB SRAM PROBE",usp_initialize,usp_subscriptions,5};
