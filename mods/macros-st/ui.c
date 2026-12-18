/* SPDX-License-Identifier: GPL-2.0-or-later
 * The PERFORMANCE pages, laid out after the Analog Four MKII's PERFORMANCE
 * mode (its manual, section 9.3): the PERFORMANCE page (mute status, eight
 * macro knobs with short names, the last macro turned and the pattern), the
 * SETUP menu (CONFIGURE, RENAME), the macro lists, MODULATION SETUP (the
 * macro's value bar, four columns of track, parameter, depth knob and depth)
 * and the naming page. All drawing is this module's own: two pixel fonts
 * (5x7 and 3x5), lines and knob dials.
 *
 * Drawn into a borrowed native Bitmap with our own pixels and mask (as
 * playhead-st's selector: MACHINE-REFERENCE.md section 8). Pixels are
 * column-major: two words per column, y = 0 in bit 31 of the first, y = 63
 * in bit 0 of the second. In this file y counts from the TOP row (0) down;
 * put() converts. Rendered only when something changes; one blit per frame.
 */
#include "macros.h"
#define DATA __attribute__((section(".data")))
/* Host tests replace the two native calls (tests/test_st_macros.c). */
#ifndef BITMAP_CTOR
#define BITMAP_CTOR ((void (*)(void *,u32,u32,const void *,const void *))0x400f72beu)
#define BLIT ((void (*)(void *,const void *,int,int,u32))0x400f8f70u)
#endif
struct macros_view macros_ui DATA={0,0,0,0,MACROS_KITS,1,0,0,0,0,0,{0}};
u32 macros_pixels[256] DATA;
#define pixels macros_pixels
static u32 mask[256] DATA,bitmap[8] DATA,ready DATA=0;

/* ---- pixels ---- */
static void put(int x,int y,u32 ink)
{
    u32 b;
    if(x<0 || x>127 || y<0 || y>63)return;
    y=63-y;b=0x80000000u>>(y&31);
    if(ink==2)pixels[2*x+(y>>5)]^=b;
    else if(ink)pixels[2*x+(y>>5)]|=b;else pixels[2*x+(y>>5)]&=~b;
}
static void hline(int x0,int x1,int y,u32 ink){for(;x0<=x1;x0++)put(x0,y,ink);}
static void vline(int x,int y0,int y1,u32 ink){for(;y0<=y1;y0++)put(x,y0,ink);}
static void fill(int x0,int y0,int x1,int y1,u32 ink){for(;y0<=y1;y0++)hline(x0,x1,y0,ink);}
static void box(int x0,int y0,int x1,int y1){hline(x0,x1,y0,1);hline(x0,x1,y1,1);vline(x0,y0,y1,1);vline(x1,y0,y1,1);}
static void dotted(int x,int y0,int y1){for(;y0<=y1;y0+=2)put(x,y0,1);}

/* ---- fonts: this module's own glyphs ---- */
/* 5x7, rows top to bottom, bit 4 the left column; advance 6. */
static const char font_l_chars[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-+./:()[]_*#";
static const u8 font_l[][7]={
 {0x0e,0x11,0x13,0x15,0x19,0x11,0x0e},{0x04,0x0c,0x04,0x04,0x04,0x04,0x0e},
 {0x0e,0x11,0x01,0x02,0x04,0x08,0x1f},{0x1f,0x02,0x04,0x02,0x01,0x11,0x0e},
 {0x02,0x06,0x0a,0x12,0x1f,0x02,0x02},{0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e},
 {0x06,0x08,0x10,0x1e,0x11,0x11,0x0e},{0x1f,0x01,0x02,0x04,0x08,0x08,0x08},
 {0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e},{0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c},
 {0x0e,0x11,0x11,0x11,0x1f,0x11,0x11},{0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e},
 {0x0e,0x11,0x10,0x10,0x10,0x11,0x0e},{0x1c,0x12,0x11,0x11,0x11,0x12,0x1c},
 {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},{0x1f,0x10,0x10,0x1e,0x10,0x10,0x10},
 {0x0e,0x11,0x10,0x17,0x11,0x11,0x0f},{0x11,0x11,0x11,0x1f,0x11,0x11,0x11},
 {0x0e,0x04,0x04,0x04,0x04,0x04,0x0e},{0x07,0x02,0x02,0x02,0x02,0x12,0x0c},
 {0x11,0x12,0x14,0x18,0x14,0x12,0x11},{0x10,0x10,0x10,0x10,0x10,0x10,0x1f},
 {0x11,0x1b,0x15,0x15,0x11,0x11,0x11},{0x11,0x11,0x19,0x15,0x13,0x11,0x11},
 {0x0e,0x11,0x11,0x11,0x11,0x11,0x0e},{0x1e,0x11,0x11,0x1e,0x10,0x10,0x10},
 {0x0e,0x11,0x11,0x11,0x15,0x12,0x0d},{0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},
 {0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e},{0x1f,0x04,0x04,0x04,0x04,0x04,0x04},
 {0x11,0x11,0x11,0x11,0x11,0x11,0x0e},{0x11,0x11,0x11,0x11,0x11,0x0a,0x04},
 {0x11,0x11,0x11,0x15,0x15,0x15,0x0a},{0x11,0x11,0x0a,0x04,0x0a,0x11,0x11},
 {0x11,0x11,0x11,0x0a,0x04,0x04,0x04},{0x1f,0x01,0x02,0x04,0x08,0x10,0x1f},
 {0x00,0x00,0x00,0x1f,0x00,0x00,0x00},{0x00,0x04,0x04,0x1f,0x04,0x04,0x00},
 {0x00,0x00,0x00,0x00,0x00,0x0c,0x0c},{0x01,0x01,0x02,0x04,0x08,0x10,0x10},
 {0x00,0x0c,0x0c,0x00,0x0c,0x0c,0x00},{0x02,0x04,0x08,0x08,0x08,0x04,0x02},
 {0x08,0x04,0x02,0x02,0x02,0x04,0x08},{0x0e,0x08,0x08,0x08,0x08,0x08,0x0e},
 {0x0e,0x02,0x02,0x02,0x02,0x02,0x0e},{0x00,0x00,0x00,0x00,0x00,0x00,0x1f},
 {0x00,0x04,0x15,0x0e,0x15,0x04,0x00},{0x0a,0x0a,0x1f,0x0a,0x1f,0x0a,0x0a}};
/* 3x5, bit 2 the left column; advance 4. */
static const char font_s_chars[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+/-.:()";
static const u8 font_s[][5]={
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
 {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
 {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
 {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
 {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
 {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
 {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
 {7,1,2,4,7},{0,2,7,2,0},{1,1,2,4,4},{0,0,7,0,0},{0,0,0,0,2},{0,2,0,2,0},
 {1,2,2,2,1},{4,2,2,2,4}};
static int glyph(const char *set,char c)
{
    int i;if(c>='a' && c<='z')c=(char)(c-32);
    for(i=0;set[i];i++)if(set[i]==c)return i;
    return -1;
}
static u32 len(const char *s){u32 n=0;while(s && s[n])n++;return n;}
/* Text with its top row at y; ink 1 lit, 0 dark (on an inverted bar). */
static int text_l(int x,int y,const char *s,u32 ink)
{
    int g,r,c;
    for(;s && *s;s++,x+=6){
        if((g=glyph(font_l_chars,*s))<0)continue;
        for(r=0;r<7;r++)for(c=0;c<5;c++)if(font_l[g][r]&(0x10>>c))put(x+c,y+r,ink);
    }
    return x;
}
static int text_s(int x,int y,const char *s,u32 ink)
{
    int g,r,c;
    for(;s && *s;s++,x+=4){
        if((g=glyph(font_s_chars,*s))<0)continue;
        for(r=0;r<5;r++)for(c=0;c<3;c++)if(font_s[g][r]&(4>>c))put(x+c,y+r,ink);
    }
    return x;
}
static void text_s_centre(int cx,int y,const char *s,u32 ink){text_s(cx-(int)(4*len(s)-1)/2,y,s,ink);}
static void text_l_centre(int cx,int y,const char *s,u32 ink){text_l(cx-(int)(6*len(s)-1)/2,y,s,ink);}
static char *number(char *p,s32 v,u32 sign)
{
    char d[4];u32 n=0,u;
    if(v<0){*p++='-';u=(u32)-v;}else{if(sign && v)*p++='+';u=(u32)v;}
    do{d[n++]=(char)('0'+u%10u);u/=10u;}while(u && n<4u);
    while(n)*p++=d[--n];
    *p=0;return p;
}

/* ---- a knob dial: radius 7, pointer over 270 degrees ---- */
static void dial(int cx,int cy,int r,s32 v,s32 lo,s32 hi)
{
    /* circle of radius r (midpoint), pointer r - 1 long */
    int x=r,y=0,e=1-x,i,dx,dy,step,px,py;
    while(x>=y){
        put(cx+x,cy+y,1);put(cx+y,cy+x,1);put(cx-y,cy+x,1);put(cx-x,cy+y,1);
        put(cx-x,cy-y,1);put(cx-y,cy-x,1);put(cx+y,cy-x,1);put(cx+x,cy-y,1);
        y++;if(e<0)e+=2*y+1;else{x--;e+=2*(y-x)+1;}
    }
    if(v<lo)v=lo;
    if(v>hi)v=hi;
    step=(int)((v-lo)*54+(hi-lo)/2)/(int)(hi-lo>0?hi-lo:1);
    /* angle: 225 deg at lo, -45 deg at hi (screen: 0 deg right, up positive) */
    {
        /* cos/sin x64 of 225 - 5 * step degrees (step 0..54): 225 at the
         * low end, 90 (up) at step 27, -45 at the high end */
        static const signed char c64[55]={-45,-49,-52,-55,-58,-60,-62,-63,-64,-64,-64,-63,-62,-60,-58,-55,-52,-49,-45,-41,-37,-32,-27,-22,-17,-11,-6,0,6,11,17,22,27,32,37,41,45,49,52,55,58,60,62,63,64,64,64,63,62,60,58,55,52,49,45};
        static const signed char s64[55]={-45,-41,-37,-32,-27,-22,-17,-11,-6,0,6,11,17,22,27,32,37,41,45,49,52,55,58,60,62,63,64,64,64,63,62,60,58,55,52,49,45,41,37,32,27,22,17,11,6,0,-6,-11,-17,-22,-27,-32,-37,-41,-45};
        dx=c64[step];dy=-s64[step];
    }
    for(i=1;i<r;i++){px=cx+(dx*i+(dx<0?-32:32))/64;py=cy+(dy*i+(dy<0?-32:32))/64;put(px,py,1);}
}

/* ---- names ---- */
void macros_name(const struct macros_set *s,u32 m,char *out)
{
    u32 i,n=0;
    for(i=0;i<MACROS_NAME && s->name[m][i];i++)out[n++]=s->name[m][i];
    while(n && out[n-1]==' ')n--;
    if(!n){out[0]='M';out[1]='A';out[2]='C';out[3]='R';out[4]='O';out[5]=' ';out[6]=(char)('1'+m);n=7;}
    out[n]=0;
}
/* The first three characters, as the A4's knob labels (BIG for BIG DROP). */
void macros_short_name(const struct macros_set *s,u32 m,char *out)
{
    u32 i,n=0;
    for(i=0;i<MACROS_NAME && s->name[m][i] && n<3;i++)if(s->name[m][i]!=' ' || n)out[n++]=s->name[m][i];
    while(n && out[n-1]==' ')n--;
    if(!n){out[0]='M';out[1]=(char)('1'+m);n=2;}
    out[n]=0;
}
static void pattern_name(char *p,u32 k)
{
    if(k>=MACROS_KITS){p[0]='-';p[1]='-';p[2]='-';p[3]=0;return;}
    p[0]=(char)('A'+k/16u);p[1]=(char)('0'+(k%16u+1u)/10u);p[2]=(char)('0'+(k%16u+1u)%10u);p[3]=0;
}
static void value_text(char *p,const struct macros_set *s,u32 m)
{
    if(s->bipolar&(1u<<m))number(p,(s32)s->value[m]-64,1);
    else number(p,(s32)s->value[m],0);
}
static s32 value_signed(const struct macros_set *s,u32 m)
{return s->bipolar&(1u<<m)?(s32)s->value[m]-64:(s32)s->value[m];}

/* ---- PERFORMANCE ---- */
static void page_perf(const struct macros_set *s)
{
    u32 m,t,mutes=macros_mutes();int cx,cy;char buf[24],*p;
    /* MUTE: one box per track, a minus for a muted one (A4 9.3.4's marks) */
    text_s(2,1,"MUTE:",1);
    for(t=0;t<13u;t++){
        cx=24+(int)t*7;
        if(mutes&(1u<<t))hline(cx+1,cx+3,3,1);else box(cx,1,cx+4,5);
    }
    text_s(117,1,"FX",1);
    hline(0,127,8,1);
    for(m=0;m<MACROS_COUNT;m++){
        cx=16+(int)(m&3u)*32;cy=m<4u?17:37;
        if(s->bipolar&(1u<<m)){dial(cx,cy,6,(s32)s->value[m]-64,-64,63);put(cx-8,cy-7,1);put(cx+8,cy-7,1);}
        else dial(cx,cy,6,s->value[m],0,127);
        macros_short_name(s,m,buf);text_s_centre(cx,cy+8,buf,1);
    }
    hline(0,127,54,1);
    m=macros_ui.last<MACROS_COUNT?macros_ui.last:0;
    macros_name(s,m,buf);p=buf+len(buf);*p++=':';value_text(p,s,m);
    text_l(1,56,buf,1);
    pattern_name(buf,macros_ui.kit);
    fill(101,55,127,63,1);text_l(104,56,buf,0);
}

/* ---- SETUP, CONFIGURE and RENAME lists ---- */
static void title_panel(const char *title)
{
    text_l(2,2,title,1);hline(0,40,11,1);
}
static void list_row(int y,const char *s,u32 selected)
{
    if(selected)fill(44,y-1,121,y+7,1);
    text_l(46,y,s,selected?0:1);
}
static void page_setup(void)
{
    title_panel("PERF.");
    list_row(3,"CONFIGURE",macros_ui.row==0);
    list_row(14,"RENAME",macros_ui.row==1);
    text_s(2,58,"YES: OPEN   NO: BACK",1);
}
static void page_list(const struct macros_set *s,const char *title)
{
    u32 top,i,m;char buf[16];
    title_panel(title);
    top=macros_ui.row<5u?0:macros_ui.row-4u;
    for(i=0;i<5u;i++){
        m=top+i;if(m>=MACROS_COUNT)break;
        if(m==macros_ui.row)fill(44,1+11*(int)i,121,10+11*(int)i,1);
        /* the knob letter in a small box, as the A4's circled letters */
        buf[0]=(char)('A'+m);buf[1]=0;
        fill(46,2+11*(int)i,52,10+11*(int)i,m==macros_ui.row?0:1);
        text_s(48,4+11*(int)i,buf,m==macros_ui.row?1:0);
        macros_name(s,m,buf);text_l(56,3+11*(int)i,buf,m==macros_ui.row?0:1);
    }
    /* scroll bar */
    vline(125,1,54,1);
    fill(124,1+(int)top*54/MACROS_COUNT,126,(int)(top+5u)*54/MACROS_COUNT,1);
    text_s(2,58,"YES: OPEN   NO: BACK",1);
}

/* ---- MODULATION SETUP ---- */
static void page_mod(const struct macros_set *s)
{
    u32 c,m=macros_ui.macro,bip=(s->bipolar>>m)&1u;int x0,cx,h;char buf[16];const struct macros_dest *d;
    text_s_centre(64,1,"MODULATION SETUP",1);
    macros_name(s,m,buf);text_s_centre(64,8,buf,1);
    /* the macro's value: a bar (from the middle when bipolar) and its number */
    text_s_centre(10,16,bip?"BIP":"UNI",1);
    box(6,23,13,51);
    h=(int)s->value[m]*26/127;
    if(bip){if(h>=13)fill(8,37-(h-13),11,37,1);else fill(8,37,11,37+(13-h),1);hline(5,14,37,1);}
    else if(h)fill(8,50-h+1,11,50,1);
    value_text(buf,s,m);text_s_centre(10,57,buf,1);
    for(c=0;c<MACROS_DESTS;c++){
        x0=22+(int)c*26;cx=x0+13;d=&s->dest[m][c];
        dotted(x0-1,15,63);
        /* track */
        if(d->track<MACROS_TRACKS){buf[0]='T';number(buf+1,(s32)d->track+1,0);}
        else{buf[0]='-';buf[1]='-';buf[2]=0;}
        if(macros_ui.track_mode&(1u<<c)){fill(x0+1,15,x0+24,21,1);text_s_centre(cx,16,buf,0);}
        else text_s_centre(cx,16,buf,1);
        /* parameter */
        if(d->track<MACROS_TRACKS && d->slot){
            const char *l=macros_dest_label(d->track,d->slot);u32 i;
            for(i=0;l && l[i] && i<6u;i++)buf[i]=l[i];
            buf[i]=0;
            if(!i){buf[0]='?';buf[1]=0;}
        }else{buf[0]='-';buf[1]='-';buf[2]=0;}
        if(c==macros_ui.column && !(macros_ui.track_mode&(1u<<c))){fill(x0+1,23,x0+24,29,1);text_s_centre(cx,24,buf,0);}
        else text_s_centre(cx,24,buf,1);
        /* depth: a bipolar knob and its number */
        dial(cx,40,7,d->depth,MACROS_DEPTH_MIN,MACROS_DEPTH_MAX);put(cx,31,1);
        number(buf,d->depth,1);text_s_centre(cx,57,buf,1);
    }
}

/* ---- naming ---- */
static void page_name(void)
{
    u32 i;char buf[2]={0,0},title[16]={'R','E','N','A','M','E',' ','M','A','C','R','O',' ',0};
    title[13]=(char)('A'+macros_ui.macro);title[14]=0;
    text_l_centre(64,3,title,1);
    hline(0,127,12,1);
    for(i=0;i<MACROS_NAME;i++){
        int x=40+(int)i*6;
        buf[0]=macros_ui.edit[i]?macros_ui.edit[i]:' ';
        if(i==macros_ui.cursor){fill(x-1,22,x+5,30,1);text_l(x,23,buf,0);}
        else{text_l(x,23,buf,1);hline(x,x+4,31,1);}
    }
    text_s(2,40,"UP/DOWN OR A: CHARACTER",1);
    text_s(2,47,"LEFT/RIGHT OR B: POSITION",1);
    text_s(2,56,"YES: SAVE    NO: CANCEL",1);
}

void macros_render(void)
{
    u32 i,k=macros_ui.kit;
    static struct macros_set empty DATA;
    const struct macros_set *s;
    if(!ready){
        for(i=0;i<128u;i++){mask[2*i]=0xffffffffu;mask[2*i+1u]=0xffffffffu;}
        BITMAP_CTOR(bitmap,128,64,pixels,mask);ready=1;
    }
    if(k<MACROS_KITS)s=&macros_live[k];
    else{macros_set_default(&empty);s=&empty;}
    for(i=0;i<256u;i++)pixels[i]=0;
    switch(macros_ui.page){
    case MACROS_PAGE_SETUP:page_setup();break;
    case MACROS_PAGE_CONFIG:page_list(s,"SETUP");break;
    case MACROS_PAGE_RENAME:page_list(s,"RENAME");break;
    case MACROS_PAGE_MOD:page_mod(s);break;
    case MACROS_PAGE_NAME:page_name();break;
    default:page_perf(s);break;
    }
    (void)value_signed;
    macros_ui.dirty=0;
}
void macros_blit(void *target)
{
    if(macros_ui.dirty || !ready)macros_render();
    BLIT(target,bitmap,0,0,0);
}
