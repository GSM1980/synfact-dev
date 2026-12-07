/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "engine.h"

/* Same native Bitmap API and pixel layout as the Playhead selector. */
#define BITMAP_CTOR ((void (*)(void *,br_u32,br_u32,const void *,const void *))0x400f72beu)
#define BLIT ((void (*)(void *,const void *,int,int,br_u32))0x400f8f70u)

struct knob {
    const char *label;
    const char *const *values;
};

static const char *const sizes[]={"1/4","1/8","1/16","1/32","1/64"};
static const char *const cuts[]={"2","4","8"};
static const char *const order[]={"ORIG","SWAP","ROT"};
static const char *const flip[]={"OFF","ONE","ALT","ALL"};
static const char *const pace[]={"50%","75%","100%","125%","150%"};
static const char *const dust[]={"OFF","16B","12B","8B"};
static const char *const tail[]={"16","32","64","128"};
static const char *const bits[]={"4","6","8","10","12","14","16","18","20","22","24"};
static const char *const hold[]={"1","2","4","8","16"};
static const char *const duty[]={"25%","38%","50%","63%","75%","88%","100%"};
static const char *const hits[]={"1","2","3","4"};
static const char *const ramp[]={"FLAT","SOFT","MED","HARD"};
static const char *const direction[]={"BACK","BOUNCE","FWD"};
static const char *const names[]={"SCATTER","BRAKE","CRUSH GATE","SPINBACK"};
static const struct knob knobs[4][4]={
    {{"SIZE",sizes},{"CUTS",cuts},{"ORDER",order},{"FLIP",flip}},
    {{"TIME",sizes},{"PACE",pace},{"DUST",dust},{"TAIL",tail}},
    {{"BITS",bits},{"HOLD",hold},{"DUTY",duty},{"HITS",hits}},
    {{"SIZE",sizes},{"RATE",pace},{"RAMP",ramp},{"DIR",direction}}
};

static br_u32 pixels[256],mask[256],source[8],cached_mode,cached_settings;
static const unsigned char font[39][5]={
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
    {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
    {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
    {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},{1,1,2,4,4},{5,1,2,4,5},{0,0,7,0,0}
};

static void pixel(int x,int y)
{pixels[2*x+(y>>5)]|=0x80000000u>>(y&31);}

static void text(int x,int y,const char *label)
{
    for(;*label;label++,x+=4){
        unsigned char ch=(unsigned char)*label;
        int index;
        if(ch>='0' && ch<='9')index=ch-'0';
        else if(ch>='A' && ch<='Z')index=10+ch-'A';
        else if(ch=='/')index=36;
        else if(ch=='%')index=37;
        else if(ch=='-')index=38;
        else continue;
        for(int row=0;row<5;row++)for(int col=0;col<3;col++)
            if(font[index][row]&(4u>>col))pixel(x+col,y-row);
    }
}

static void centered(int x,int y,const char *label)
{
    int n=0;
    while(label[n])n++;
    text(x-2*n+1,y,label);
}

static void knob_face(int x,br_u32 mode,br_u32 index,br_u32 value)
{
    static const signed char pointers[13][2]={
        {-5,-5},{-7,-3},{-7,0},{-7,3},{-5,5},{-3,7},{0,7},
        {3,7},{5,5},{7,3},{7,0},{7,-3},{5,-5}
    };
    const struct knob *knob=&knobs[mode-1][index];
    br_u32 limit=br_control_limit(mode,index);
    const signed char *p=pointers[(value*12+limit/2)/limit];
    centered(x,47,knob->label);
    centered(x,17,knob->values[value]);
    for(int i=-9;i<=9;i++)for(int j=-9;j<=9;j++){
        int radius=i*i+j*j;
        if(radius>=65 && radius<=86)pixel(x+i,31+j);
    }
    for(int i=0;i<=8;i++){
        pixel(x+p[0]*i/8,31+p[1]*i/8);
        pixel(x+p[0]*i/8+1,31+p[1]*i/8);
    }
}

void br_ui_draw(void *bitmap,br_u32 mode,br_u32 settings)
{
    static const char *const trigs[]={"13","14","15","16"};
    if(!cached_mode){
        for(int i=0;i<256;i++)mask[i]=~0u;
        BITMAP_CTOR(source,128,64,pixels,mask);
    }
    if(cached_mode!=mode){
        for(int i=0;i<256;i++)pixels[i]=0;
        text(5,60,names[mode-1]);
        text(106,60,"T");
        text(114,60,trigs[mode-1]);
        for(int x=4;x<124;x++){pixel(x,52);pixel(x,10);}
        text(5,7,"A-D EDIT");
        text(94,7,"NO EXIT");
    }
    for(br_u32 i=0;i<4;i++){
        br_u32 value=br_knob(settings,i);
        if(cached_mode==mode && value==br_knob(cached_settings,i))continue;
        int left=(int)(32*i),x=left+15;
        /* Clear just the knob body, preserving the shared header and footer. */
        for(int col=left;col<left+32;col++){
            pixels[2*col]&=0xffe00000u;
            pixels[2*col+1]&=0x00001fffu;
        }
        knob_face(x,mode,i,value);
    }
    cached_mode=mode;
    cached_settings=settings;
    BLIT(bitmap,source,0,0,0);
}
