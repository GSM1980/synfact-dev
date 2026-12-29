/* SPDX-License-Identifier: GPL-2.0-or-later
 * What the FLTR pages show of the module beyond the stock's own drawing: the
 * new types' icons, the icon of BASE/WDTH's RESO and its peaks on the
 * base-width graph. And TYPE's order on the knob, with OFF after the new
 * types: its value stays the stock's 7, so saved Sounds keep it. */
#include <syntakt/modules.h>
#include "filter.h"
#include "icons.h"
typedef st_u32 u32;
typedef int s32;
#define BITMAP ((void (*)(void *,s32,s32,const u32 *,const u32 *))0x400f72beu)
#define BLIT ((void (*)(void *,void *,s32,s32,u32))0x400f8f70u)
#define LINE ((void (*)(void *,s32,s32,s32,s32,s32))0x400f78bcu)   /* bitmap, x0, y0, x1, y1, on */
#define VALUE ((s32 (*)(void *,u32,unsigned char *))0x40039160u)   /* view, ID, its flag: as each cell */
#define STOCK_WIDTH_GRAPH ((void (*)(void *,void *,s32,s32,s32,s32))0x4003a974u)
#define STOCK_TYPE_DIAL ((void (*)(void *,s32,void *,s32,s32,u32))0x40070b3au)
#define Q_KNOB 6
#define W 21
#define H 17
#define OFF 7
#define ROW(y) (0x80000000u>>(H-1-(y)))                /* y from the top */

static u32 bitmap[7] __attribute__((section(".data")))={0};
static u32 mask[W] __attribute__((section(".data")))={0};
static void blit(void *frame,const u32 *bits,s32 x,s32 y)
{
    u32 i;
    for(i=0;i<W;i++)mask[i]=0xffff8000u;
    BITMAP(bitmap,W,H,bits,mask);
    BLIT(frame,bitmap,x,y,0);
}
/* TYPE's dial: its record's own function, for the new types. */
void filter_type_dial(void *self,s32 raw,void *frame,s32 x,s32 y,u32 state)
{
    s32 type=raw>>8;
    if(type<FILTER_FIRST || type>FILTER_LAST)STOCK_TYPE_DIAL(self,raw,frame,x,y,state);
    else blit(frame,filter_icons[type-FILTER_FIRST],x,y);
}
static s32 distance(s32 a,s32 b){return a>b?a-b:b-a;}
/* BASE/WDTH's RESO: the filter's band in a frame like TYPE's, its two edges
 * growing into peaks that rise and sharpen with the value, 0 to 8 dots. */
void filter_q_dial(void *frame,s32 raw,s32 x,s32 y)
{
    u32 bits[W];s32 i,h,was=0,now,a,b,d,k;
    raw=raw<0?0:raw>0x7f00?0x7f00:raw;
    h=(raw*8+0x7eff)/0x7f00;
    bits[0]=bits[1]=bits[19]=bits[20]=0;
    bits[2]=bits[18]=0x7fff0000u;                      /* the sides, rounded corners */
    for(i=0;i<15;i++){
        bits[3+i]=ROW(0)|ROW(16);
        now=i<4?2*(i-4):i>10?2*(10-i):0;               /* the band, 0 its top */
        d=distance(i,4);k=distance(i,10);if(k<d)d=k;
        a=h-d*(1+h/3);
        if(a>now)now=a;
        if(now<-4)now=-4;
        if(!i)was=now;
        a=was<now?was+1:now;b=was>now?was-1:now;       /* joined to the last column */
        if(a>b){k=a;a=b;b=k;}
        for(k=a;k<=b;k++)bits[3+i]|=ROW(10-k);
        was=now;
    }
    blit(frame,bits,x,y);
}
/* The base-width graph (view, frame, cell x, cell y, BASE, WDTH), then a peak
 * on each cutoff in use, to 5 dots at the most. The stock draws the band's top
 * at 44-27*y, its edges falling one dot a column. */
void filter_width_graph(void *view,void *frame,s32 x,s32 y,s32 base,s32 width)
{
    unsigned char flag;s32 q,h,i,left=26*x+20,top=44-27*y,low,high,was=0,drawn=0;
    STOCK_WIDTH_GRAPH(view,frame,x,y,base,width);
    q=VALUE(view,FILTER_Q_ID,&flag);                   /* a held trig shows its locks only, as the stock's cells */
    if(q<0x100 || (!flag && !(*(s32 (***)(void *,s32))view)[236/4](view,Q_KNOB)))return;
    if(q>0x7f00)q=0x7f00;
    h=(q*5+0x7eff)/0x7f00;
    low=left+base*52/32768;high=low+width*52/32768;
    for(i=left+1;i<left+51;i++){
        s32 band=i<low?i-low:i>high?high-i:0,now=band,a;
        if(base>=0x100 && (a=h-2*distance(i,low))>now)now=a;
        if(base+width<0x7f00 && (a=h-2*distance(i,high))>now)now=a;
        if(now>band || drawn){
            if(now>band)LINE(frame,i,top+band,i,top+band,0);
            if(!drawn)was=now>was?was:now;
            a=was<now?was+1:was>now?was-1:now;
            if(now>=-9)LINE(frame,i,top+a,i,top+now,1);
            drawn=now>band;
        }
        was=now;
    }
}
/* The knob's step: LP HP EQ1..5, the new types, OFF. */
s32 filter_type_step(s32 value,s32 delta)
{
    s32 type=value>>8,at=type<OFF?type:type==OFF || type>FILTER_LAST?FILTER_LAST:type-1;
    value=(at<0?0:at<<8|(value&255))+delta;
    if(value<0)value=0;
    if(value>FILTER_LAST<<8)value=FILTER_LAST<<8;
    at=value>>8;
    return (at<OFF?at:at==FILTER_LAST?OFF:at+1)<<8|(value&255);
}
