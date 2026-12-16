/* SPDX-License-Identifier: GPL-2.0-or-later
 * 128-step playback prototype (test only, never in a release bank). OS 1.42.
 *
 * Step 2 of the work order in docs/SEQ-128-STEPS-FEASIBILITY.md: tracks of
 * the playing pattern play 128 steps, steps 65..128 from a shadow copy of the
 * pattern, with no editing and no saving, to hear it and to measure MAIN.
 *
 * A SETTINGS row, SEQ 128, opens a list (the whole screen): UP/DOWN or ENC A
 * move, ENC B changes the value, YES acts, NO closes.
 *
 *  TRACKS  which tracks play 128 steps: one of 1..12 or ALL. Only tracks
 *          whose own length is 64 and with no Page Loop are taken.
 *  FILL    what steps 65..128 hold: COPY (a copy of steps 1..64 at the moment
 *          128 is turned on, with their locks) or EMPTY (no trigs).
 *  128     YES turns it on or off. On needs the playing pattern in per-track
 *          scale mode with a master length of INF or a multiple of 128.
 *  STEP    the step the first chosen track plays (1..128).
 *  B STEPS steps 65..128 handed to the trig preparation (it runs for every
 *          step of every track, with a trig or not), since the last YES.
 *
 * sites.s says what each code site replaces. They go in, over stock bytes
 * only, when 128 is turned on and come out when it is turned off.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/high-ram.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;

#define fw_invalidate ((void (*)(void *))0x400ffe22u)
#define fw_fillrect ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)
#define PATTERN_NOW (*(volatile u32 *)0x43bd8430u)
#define STEP_AT 0x43bd83fcu             /* step[t]: the step a track plays next */
#define LAST_AT 0x43bd8416u             /* last[t]: the step it plays */
#define LOOP_AT 0x43bd853cu             /* loop[t]: the Page Loop / A:B count */
#define PATTERNS 0x40a39b34u
#define PATTERN_SIZE 0x2138cu
#define TRACK_SIZE 0x499u
#define SHADOW ((u8 *)ST_HIGH_RAM_SEQ128)

#define LIST_LINES 10
#define KEY_YES 12
#define KEY_NO 13
#define KEY_UP 14
#define KEY_DOWN 15

extern void seq128_advance(void),seq128_trig_a(void),seq128_trig_b(void),seq128_trig_c(void),
    seq128_ui_copy(void),seq128_shown(void),seq128_label(void),seq128_sync(void);
extern u32 seq128_lock(void);
extern void seq128_unlock(u32),seq128_code16(u32,u32);

/* Read by sites.s. */
u32 seq128_pattern,seq128_mask,seq128_length=128,seq128_shadow,seq128_b_trigs;

static const struct st_machine_host_api *host;
static u32 open,cursor,top,dirty,swallowed,choice=1,fill,on,error;

/* ---- the sites ---- */
#define SITES 6u
static const struct {u32 at;u16 stock[3];} sites[SITES]={
    {0x4008d178u,{0x1232u,0x1800u,0x660cu}},   /* the advance's compares */
    {0x4008cf78u,{0x2f05u,0x42a7u,0x7396u}},
    {0x4008cf8cu,{0x2f05u,0x42a7u,0x7396u}},
    {0x4008c27cu,{0x2f00u,0x2f08u,0x2f39u}},
    {0x4008d230u,{0x139eu,0x0800u,0x2247u}},
    {0x4008b7beu,{0x41f9u,0x43bdu,0x8414u}}};
/* The code the stubs rely on (registers, returns), stock in OS 1.42. */
static const struct {u32 from,to,crc;} contexts[5]={
    {0x4008d14cu,0x4008d1c8u,0x1e3516f3u},     /* the advance */
    {0x4008cf72u,0x4008cfa4u,0xcc47c601u},     /* both trig pushes and calls */
    {0x4008c26au,0x4008c28eu,0xb810e12au},     /* the mid-pattern trig */
    {0x4008d1f8u,0x4008d24au,0x1be04482u},     /* the UI copy loop */
    {0x4008b7acu,0x4008b7cau,0xc43b9480u}};    /* the step the LEDs show */
static u32 be16(u32 at){return (u32)((const volatile u8 *)at)[0]<<8|((const volatile u8 *)at)[1];}
static u32 crc32(u32 at,u32 end)
{
    u32 c=0xffffffffu,j;
    for(;at<end;at++){
        c^=*(const volatile u8 *)at;
        for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
    }
    return ~c;
}
static u32 stock_code(void)
{
    u32 i,k;
    for(i=0;i<SITES;i++)for(k=0;k<3;k++)if(be16(sites[i].at+2*k)!=sites[i].stock[k])return 0;
    for(i=0;i<5;i++)if(crc32(contexts[i].from,contexts[i].to)!=contexts[i].crc)return 0;
    return 1;
}
static void patch(u32 in)
{
    static void (*const stubs[SITES])(void)={seq128_advance,seq128_trig_a,seq128_trig_b,seq128_trig_c,
        seq128_ui_copy,seq128_shown};
    u32 i,w,at;
    for(i=0;i<SITES;i++){
        at=sites[i].at;w=(u32)stubs[i];
        if(in){
            seq128_code16(at+2,w>>16);seq128_code16(at+4,w&0xffffu);
            seq128_code16(at,0x4ef9u);         /* jmp abs.l, written last */
        }else{
            seq128_code16(at,sites[i].stock[0]);seq128_code16(at+2,sites[i].stock[1]);
            seq128_code16(at+4,sites[i].stock[2]);
        }
    }
    seq128_sync();
}

/* ---- turning it on and off ---- */
enum {E_NONE,E_PATTERN,E_MODE,E_MASTER,E_TRACK,E_SITES};
static int s16(const u8 *p){return (short)((u16)p[0]<<8|p[1]);}
static u32 wanted(u32 t){return choice==13?t<12:t+1==choice;}
static u32 check(u32 p,u32 *mask)
{
    const u8 *pat=(const u8 *)p;int master;u32 t,m=0;
    if(p<PATTERNS || p>=PATTERNS+128*PATTERN_SIZE || (p-PATTERNS)%PATTERN_SIZE)return E_PATTERN;
    if(!pat[0x21379])return E_MODE;
    master=s16(pat+0x21374);
    if(master>1 && master%128)return E_MASTER;
    for(t=0;t<12;t++)
        if(wanted(t) && s16(pat+TRACK_SIZE*t+0x3c9)==64 && !pat[TRACK_SIZE*t+0x458])m|=1u<<t;
    if(!m)return E_TRACK;
    *mask=m;return E_NONE;
}
static void copy(u8 *d,const u8 *s,u32 n){while(n--)*d++=*s++;}
static void turn_on(void)
{
    u32 p=PATTERN_NOW,mask=0,t,k,sr;
    error=check(p,&mask);
    if(error)return;
    if(!stock_code()){error=E_SITES;return;}
    copy(SHADOW,(const u8 *)p,PATTERN_SIZE);
    if(fill)for(t=0;t<12;t++)if(mask>>t&1)for(k=0;k<0x80;k++)SHADOW[TRACK_SIZE*t+k]=0;
    seq128_shadow=(u32)SHADOW;seq128_pattern=p;seq128_mask=mask;seq128_b_trigs=0;
    sr=seq128_lock();patch(1);seq128_unlock(sr);
    on=1;
}
static void back_to_64(u32 at,u32 t){volatile u8 *c=(volatile u8 *)at+t;if(*c>=64 && *c<128)*c=(u8)(*c-64);}
static void turn_off(void)
{
    u32 sr=seq128_lock(),t;
    patch(0);
    /* A track past step 64 goes on from the same step of the first half. */
    if(PATTERN_NOW==seq128_pattern)
        for(t=0;t<12;t++)if(seq128_mask>>t&1){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
    seq128_unlock(sr);
    seq128_pattern=0;seq128_mask=0;on=0;
}

/* ---- text ---- */
static char *put(char *p,const char *s){while(*s)*p++=*s++;*p=0;return p;}
static char *dec(char *p,u32 n)
{
    char t[10];u32 k=0;
    do{t[k++]=(char)('0'+n%10);n/=10;}while(n);
    while(k)*p++=t[--k];
    *p=0;return p;
}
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
enum {R_TRACKS,R_FILL,R_ON,R_STEP,R_TRIGS,R_MODE,R_END};
static u32 first_track(void){u32 t;for(t=0;t<12;t++)if(seq128_mask>>t&1)return t;return 0;}
static void row_text(u32 row,char *o)
{
    static const char *const errors[]={"","NO PATTERN","NOT PER TRACK","MASTER LEN","NO 64-STEP TRK",
        "SITES NOT STOCK"};
    const u8 *pat=(const u8 *)PATTERN_NOW;u32 t,n;int master;
    switch(row){
    case R_TRACKS:o=put(o,"TRACKS ");if(choice==13)put(o,"ALL");else dec(o,choice);break;
    case R_FILL:put(o,fill?"FILL EMPTY":"FILL COPY");break;
    case R_ON:
        o=put(o,"128 ");
        if(on){o=put(o,"ON ");for(n=t=0;t<12;t++)n+=seq128_mask>>t&1;o=dec(o,n);put(o," TRK");}
        else if(error)put(o,errors[error]);
        else put(o,"OFF");
        break;
    case R_STEP:
        o=put(o,"STEP ");
        if(!on)put(o,"-");
        else{t=first_track();o=put(o,"T");o=dec(o,t+1);o=put(o," ");
            n=((volatile u8 *)LAST_AT)[t];if(n<128)dec(o,n+1);else put(o,"-");}
        break;
    case R_TRIGS:o=put(o,"B STEPS ");dec(o,seq128_b_trigs);break;
    default:
        if(check(PATTERN_NOW,&n)==E_PATTERN){put(o,"NO PATTERN");break;}
        o=put(o,pat[0x21379]?"PER TRACK ":"PATTERN ");
        master=s16(pat+0x21374);
        o=put(o,"M ");if(master<=1)put(o,"INF");else dec(o,(u32)master);
    }
}
static void move(int delta)
{
    if(delta<0){if(cursor)cursor--;}
    else if(delta>0 && cursor+1<R_END)cursor++;
    if(cursor<top)top=cursor;
    if(cursor>=top+LIST_LINES)top=cursor-LIST_LINES+1;
    dirty=1;
}
static void value(int delta)
{
    if(on)return;                       /* turn it off first */
    if(cursor==R_TRACKS){if(delta<0&&choice>1)choice--;else if(delta>0&&choice<13)choice++;}
    else if(cursor==R_FILL)fill=delta>0;
    else return;
    error=0;dirty=1;
}
static void yes(void)
{
    if(cursor==R_ON){if(on)turn_off();else turn_on();}
    else if(cursor==R_TRIGS)seq128_b_trigs=0;
    dirty=1;
}

/* ---- events ---- */
static u32 be(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
const char *seq128_label_text(void){return "SEQ 128";}
struct capture {void *data;u32 unused,manager,invoke;};
static void proto_select(const struct capture *fn)
{
    open=1;cursor=R_ON;top=0;dirty=1;
    if(fn->data)fw_invalidate((u8 *)fn->data+0x38);
}
static void proto_icon(const struct capture *fn,void *item,void *bmp,int x,int y)
{(void)fn;(void)item;(void)bmp;(void)x;(void)y;}
static void proto_change(const struct capture *fn,int amount){(void)fn;(void)amount;}
static void proto_settings(void *menu)
{
    static const void *row[]={seq128_label,proto_select,proto_icon,proto_change};
    host->additem(menu,row);
}
static int proto_key(void *brain,void *ev)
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
static int proto_enc(void *brain,void *ev)
{
    const u8 *e=ev;u32 encoder=be(e+12);int delta=(int)be(e+16);
    (void)brain;
    if(!open)return 0;
    if(encoder==1 && delta)move(delta>0?1:-1);
    else if(encoder==2 && delta)value(delta);
    return 1;
}
static void proto_tick(void *ctrl)
{
    if(open && (dirty || on)){dirty=0;((u8 *)ctrl)[0x20]=1;}
}
static void proto_draw(void *bmp,void *ctrl)
{
    char line[48];u32 k,row;int base;
    (void)ctrl;
    if(!open)return;
    fw_fillrect(bmp,0,0,127,63,0);
    for(k=0;k<LIST_LINES && top+k<R_END;k++){
        row=top+k;base=60-6*(int)k;
        row_text(row,line);
        if(row==cursor){fw_fillrect(bmp,0,base-5,127,base+1,1);draw_text(bmp,2,base,line,0);}
        else draw_text(bmp,2,base,line,1);
    }
}
static int proto_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6 || !api->ui->host || api->ui->host->version<12)return 1;
    host=api->ui->host;return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_SETTINGS,(void (*)(void))proto_settings},
    {ST_EV_TICK,(void (*)(void))proto_tick},
    {ST_EV_DRAW,(void (*)(void))proto_draw},
    {ST_EV_KEY,(void (*)(void))proto_key},
    {ST_EV_ENC,(void (*)(void))proto_enc}};
const struct st_smz_module seq128_module={"SEQ 128",proto_initialize,subscriptions,5};
