/* SPDX-License-Identifier: GPL-2.0-or-later
 * MASHUP's knob page (Performance FX page 2): while a MASHUP key is on, the
 * screen shows the six knobs on encoders A-F.
 *
 *   PITCH DOWN | 1/8 REV
 *   ----------------------------------------
 *    FILTER   CRUSH    GATE     STEP          A B C D
 *    LP30     OFF      100%     2
 *    [===|]   [    ]   [=====]  [=   ]
 *    REV CH   MIX
 *    0%       70%                             E F
 *   ----------------------------------------
 *   PAGE 2  UP        L2             NO EXIT
 *
 * The top line is the effect that plays, a bar, and what modifies it
 * (mu_shown, mu_modifiers); with no effect on, the arrow set shown
 * ("SET UP"). The footer names the arrow whose set the effect plays with.
 * The knob turned last is framed. y counts up from the bottom row (0) to the
 * top (63), as in the Bitmap's column words.
 */
#include "mashup.h"

#define BITMAP_CTOR ((void (*)(void *,br_u32,br_u32,const void *,const void *))0x400f72beu)
#define BLIT ((void (*)(void *,const void *,int,int,br_u32))0x400f8f70u)

static br_u32 pixels[256],mask[256],source[8],made;
/* 3x5: digits, A-Z, '/', '%', '-', '+'. */
static const unsigned char font[40][5]={
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
    {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
    {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
    {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},{1,1,2,4,4},{5,1,2,4,5},{0,0,7,0,0},{0,2,7,2,0}
};
static const char *const labels[MU_KNOBS]={"FILTER","CRUSH","STEP","GATE","REV CH","MIX"};
static const char *const arrows[MU_ARROWS]={"UP","DOWN","LEFT","RIGHT"};

static void pixel(int x,int y)
{if(x>=0 && x<128 && y>=0 && y<64)pixels[2*x+(y>>5)]|=0x80000000u>>(y&31);}
static int text(int x,int y,const char *s)
{
    for(;*s;s++,x+=4){
        unsigned char ch=(unsigned char)*s;
        int index;
        if(ch>='0' && ch<='9')index=ch-'0';
        else if(ch>='A' && ch<='Z')index=10+ch-'A';
        else if(ch=='/')index=36;
        else if(ch=='%')index=37;
        else if(ch=='-')index=38;
        else if(ch=='+')index=39;
        else continue;
        for(int row=0;row<5;row++)for(int col=0;col<3;col++)
            if(font[index][row]&(4u>>col))pixel(x+col,y-row);
    }
    return x;
}
static char *number(char *p,br_s32 v,int sign)
{
    char digits[4];int n=0;br_u32 d=(br_u32)(v<0?-v:v);
    if(v<0)*p++='-';
    else if(sign && v)*p++='+';
    do digits[n++]=(char)('0'+d%10);while((d/=10) && n<4);
    while(n)*p++=digits[--n];
    *p=0;
    return p;
}
static void value_text(char *p,br_u32 knob,br_s32 v)
{
    switch(knob){
    case 0:if(!v){p[0]='O';p[1]='F';p[2]='F';p[3]=0;return;}    /* FILTER */
           p[0]=v<0?'L':'H';p[1]='P';number(p+2,v<0?-v:v,0);return;
    case 1:if(!v){p[0]='O';p[1]='F';p[2]='F';p[3]=0;return;}    /* CRUSH */
           number(p,v,0);return;
    case 2:number(p,v,0);return;                    /* STEP, semitones */
    default:p=number(p,v,0);p[0]='%';p[1]=0;return; /* GATE, REV CHANCE, MIX */
    }
}
/* One knob in a 32 x 20 cell (left empty when the knob does not act) whose top row is y: label, value, a gauge
 * (from the middle for FILTER), a frame when it was turned last. */
static void cell(br_u32 knob,int left,int y,int framed)
{
    char value[8];
    br_s32 v=mu_knob_value(knob),lo=mu_knob_lo[knob],span=mu_knob_hi[knob]-lo;
    int x0=left+3,w=26,at=x0+(int)((v-lo)*(w-1)/span),from=knob==0?x0+(w-1)/2:x0;
    text(left+3,y-2,labels[knob]);
    value_text(value,knob,v);
    text(left+3,y-9,value);
    for(int x=x0;x<x0+w;x++)pixel(x,y-17);         /* the scale */
    for(int x=at<from?at:from;x<=(at<from?from:at);x++){pixel(x,y-16);pixel(x,y-15);}
    pixel(at,y-14);pixel(at,y-18);                  /* the pointer */
    if(framed){
        for(int x=left;x<left+32;x++){pixel(x,y);pixel(x,y-20);}
        for(int j=y-20;j<=y;j++){pixel(left,j);pixel(left+31,j);}
    }
}

void mu_ui_draw(void *bitmap,br_u32 last,br_u32 page,br_u32 latched)
{
    char foot[7]="PAGE 1",count[3]="L1";
    const char *name=mu_shown(),*mods=mu_modifiers();
    br_s32 set=mu_set();
    br_u32 k;
    int x;
    if(!made){
        for(int i=0;i<256;i++)mask[i]=~0u;
        BITMAP_CTOR(source,128,64,pixels,mask);
        made=1;
    }
    for(int i=0;i<256;i++)pixels[i]=0;
    if(!name && set>=0){x=text(5,60,"SET");text(x+4,60,arrows[set]);}
    else x=text(5,60,name?name:"MASHUP");
    if(name && *mods){                  /* EFFECT | MODIFIERS */
        for(int y=55;y<=61;y++)pixel(x+1,y);
        text(x+5,60,mods);
    }
    for(int x=4;x<124;x++){pixel(x,53);pixel(x,9);}
    for(k=0;k<MU_KNOBS;k++)if(mu_knob_used(k)){
        br_u32 slot=MU_KNOB_SLOT(k);
        cell(k,32*(int)(slot&3u),slot<4u?52:31,k+1==last);
    }
    foot[5]=(char)('1'+page);
    text(5,6,foot);
    if(name && set>=0)text(34,6,arrows[set]);
    if(latched){count[1]=(char)('0'+(latched>9?9:latched));text(60,6,count);}
    text(94,6,"NO EXIT");
    BLIT(bitmap,source,0,0,0);
}
