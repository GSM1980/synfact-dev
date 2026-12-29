/* SPDX-License-Identifier: GPL-2.0-or-later
 * The digital track filters, MAIN side: TYPE's range (parameter 62, stock
 * maximum 7), its label and its graph on the FLTR page; the icons and TYPE's
 * order are in pictures.c, BASE/WDTH's RESO in q.c. AUDIO does the rest (audio.c); the value is the Sound's own TYPE word,
 * so Kits, Sounds and copies carry it as they do the stock types. An OS
 * without the module shows and plays the new types as OFF.
 *
 * The analog tracks' TYPE is parameter 61 and the FX block's 135: not
 * touched. Every site must hold its stock value first; if one does not, the
 * module installs nothing. */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include "filter.h"
typedef st_u32 u32;
typedef int s32;
#define TYPE_MAX (*(volatile u32 *)0x4022e4e0u)        /* parameter 62: record + 0x0c */
#define TYPE_SLOT (*(volatile const u32 *)0x4022e4d8u)
#define TYPE_FORMAT (*(volatile u32 *)0x41ba1e9cu)     /* parameter 62's text function */
#define GRAPH_CALL 0x400426feu                         /* jsr 4003a674 */
#define CODE16(a) (*(volatile const unsigned short *)(a))
#define STOCK_FORMAT 0x40078248u
#define STOCK_GRAPH 0x4003a674u
#define LINE ((void (*)(void *,s32,s32,s32,s32,s32))0x400f78bcu)   /* bitmap, x0, y0, x1, y1, on */
extern u32 filter_lock(void);
#define LABEL_CALL 0x40042364u                         /* FLTR 2: jsr 400f8bd0, a cell's name */
#define WIDTH_CALL 0x4004239eu                         /* FLTR 2: jsr 4003a974, the base-width graph */
#define STOCK_WIDTH 0x4003a974u
#define CELL_KIND 0x400424d4u                          /* FLTR 2: cmpi.l #137,d2, icon or graph */
#define RELATIVE 0x4001231eu                           /* movea.l 48(sp),a2; move.l 52(sp),d4 */
#define TYPE_DIAL (*(volatile u32 *)0x41ba1eacu)       /* parameter 62's icon function */
#define STOCK_DIAL 0x40070b3au
#define STOCK_LABEL 0x400f8bd0u
extern void filter_unlock(u32),filter_code16(u32,u32),filter_sync(void),filter_cell_label(void),filter_cell_kind(void),filter_relative(void);
extern void filter_type_dial(void *,s32,void *,s32,s32,u32),filter_width_graph(void *,void *,s32,s32,s32,s32);
extern u32 filter_q_ready(void);
extern void filter_q_install(const struct st_machine_host_api *);
extern int filter_native(u32,const u32 *,u32 *);

static const char names[FILTER_END-FILTER_FIRST][5]={
    "BP","NO","LP1","HP1","HP4","OB4","OB2","COMB","VOWL","BANK","FOLD","CRSH","RING","PHAS","FLNG"};

/* The parameter's text: value is the Sound word, out the caller's buffer. */
s32 filter_label(void *unused,s32 value,char *out)
{
    s32 type=value>>8,n=0;
    if(type<FILTER_FIRST || type>FILTER_LAST)
        return ((s32 (*)(void *,s32,char *))STOCK_FORMAT)(unused,value,out);
    for(;n<4 && names[type-FILTER_FIRST][n];n++)out[n]=names[type-FILTER_FIRST][n];
    out[n]=0;
    return n;
}

#define COLUMNS 50                                     /* inside the frame; the 0 dB line at 8 of 1..15 */
static s32 distance(s32 a,s32 b){return a>b?a-b:b-a;}
/* A peak or tooth: h at its centre, down by one per w quarter columns. */
static s32 peak(s32 d,s32 h,s32 w){return h-4*d/w;}
/* The curve's height at column i, -7..7: c is FREQ's column, r RESO 0..15. */
static s32 height(u32 type,s32 i,s32 c,s32 r)
{
    s32 d=distance(i,c),y=0,b,k;
    switch(type){
    case FILTER_BP:return peak(d,1+r/3,12-r/2);
    case FILTER_NOTCH:y=-peak(d,7,2+r/3);return y>0?0:y;
    case FILTER_LP1:return i>c?-(d+2)/3:0;
    case FILTER_HP1:return i<c?-(d+2)/3:0;
    case FILTER_HP4:
    case FILTER_OB4:
    case FILTER_OB2:
        k=type==FILTER_HP4?c-i:i-c;
        if(k>0)return r/2-(type==FILTER_OB2?k:2*k);
        y=peak(d,r/2,4);return y<0?0:y;
    case FILTER_COMB:
        k=14-c*11/COLUMNS;d=i%k;if(d>k-d)d=k-d;
        return r/2-(r*2*d)/k;
    case FILTER_VOWEL:
        y=peak(distance(i,8+c/5),6,3+(15-r)/3);
        b=peak(distance(i,20+c/3),5,3+(15-r)/3);if(b>y)y=b;
        b=peak(distance(i,42),3,3+(15-r)/3);return b>y?b:y;
    case FILTER_BANK:
        for(k=0,y=-7;k<4;k++){b=peak(distance(i,3+c/4+k*10),5,3+(15-r)/3);if(b>y)y=b;}
        return y;
    case FILTER_FOLD:                                  /* the transfer: more folds, biased */
        k=(i-24)*(8+c)/12+r+7;k%=28;if(k<0)k+=28;
        return k<14?k-7:21-k;
    case FILTER_CRUSH:                                 /* a held slope */
        k=1+(COLUMNS-1-c)/5;i-=i%k;y=i*15/COLUMNS-7;
        k=1+r/4;return y<0?-(-y/k*k):y/k*k;
    case FILTER_RING:                                  /* a tone inside its envelope */
        k=12-c/5;d=i%k*4/k;b=distance(i,25)*r/50;y=7-b;
        return d==0?0:d==1?y:d==2?0:-y;
    case FILTER_PHASER:
        d=distance(i,i<17?9:i<33?25:41);
        y=-peak(d,1+r/2,3+c/16);return y>0?0:y;
    default:                                           /* FLANGER: the teeth close up */
        k=12-i/6;d=(i*i/60+c/4)%k;if(d>k-d)d=k-d;
        return r/4+1-(r+4)*d/k;
    }
}
/* FLTR's graph (view, bitmap, cell x, cell y, FREQ, RESO, type). The new
 * types take the stock's flat line, then their own curve over it. The bitmap's
 * y grows upwards; cells are 26 x 27. */
void filter_graph(void *view,void *bitmap,s32 x,s32 y,s32 freq,s32 reso,s32 type)
{
    s32 i,c,r,was=0,left=26*x+21,line=42-27*y;
    u32 mine=type>=FILTER_FIRST && type<=FILTER_LAST;
    ((void (*)(void *,void *,s32,s32,s32,s32,s32))STOCK_GRAPH)(view,bitmap,x,y,freq,reso,mine?7:type);
    if(!mine)return;
    freq=freq<0?0:freq>0x7f00?0x7f00:freq;reso=reso<0?0:reso>0x7f00?0x7f00:reso;
    c=freq*(COLUMNS-1)/0x7f00;r=reso*15/0x7f00;
    LINE(bitmap,left,line,left+COLUMNS-1,line,0);
    for(i=0;i<COLUMNS;i++){
        s32 h=height((u32)type,i,c,r),a,b;
        h=h>7?7:h<-7?-7:h;
        if(!i)was=h;
        a=was<h?was+1:h;b=was>h?was-1:h;               /* joined to the last column */
        LINE(bitmap,left+i,line+a,left+i,line+b,1);
        was=h;
    }
}

static u32 calls(u32 site,u32 target)
{return CODE16(site)==0x4eb9u && CODE16(site+2)==target>>16 && CODE16(site+4)==(target&0xffffu);}
static void call(u32 site,u32 target){filter_code16(site+2,target>>16);filter_code16(site+4,target&0xffffu);}
static void jump(u32 site,u32 target){filter_code16(site,0x4ef9u);call(site,target);}
static u32 stock_code(u32 site,u32 a,u32 b)
{return (CODE16(site)<<16|CODE16(site+2))==a && (CODE16(site+4)<<16|CODE16(site+6))==b;}
static int initialize(const struct st_smz_api *api)
{
    const struct st_machine_host_api *h;u32 sr;
    /* Host API 31: the core runs the bank's AUDIO initializer (audio.c). */
    if(!api || !api->ui || !(h=api->ui->host) || h->version<31)return 1;
    if(TYPE_MAX!=0x700u || TYPE_SLOT!=0x1bu || TYPE_FORMAT!=STOCK_FORMAT || !calls(GRAPH_CALL,STOCK_GRAPH) ||
       !calls(LABEL_CALL,STOCK_LABEL) || !calls(WIDTH_CALL,STOCK_WIDTH) || TYPE_DIAL!=STOCK_DIAL ||
       !stock_code(CELL_KIND,0x0c820000u,0x008967e6u) || !stock_code(RELATIVE,0x246f0030u,0x282f0034u) ||
       !filter_q_ready())return 1;
    sr=filter_lock();
    call(GRAPH_CALL,(u32)filter_graph);call(LABEL_CALL,(u32)filter_cell_label);
    call(WIDTH_CALL,(u32)filter_width_graph);jump(CELL_KIND,(u32)filter_cell_kind);jump(RELATIVE,(u32)filter_relative);
    filter_sync();
    TYPE_FORMAT=(u32)filter_label;TYPE_DIAL=(u32)filter_type_dial;
    TYPE_MAX=(u32)FILTER_LAST<<8;
    filter_unlock(sr);
    filter_q_install(h);
    return 0;
}
static const struct st_smz_subscription subscriptions[]={{ST_EV_NATIVE,(void (*)(void))filter_native}};
const struct st_smz_module filter_module={"DIGITAL FILTERS",initialize,subscriptions,1};
