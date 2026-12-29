/* SPDX-License-Identifier: GPL-2.0-or-later
 * FM TONE against itself, in analog-emu's cfbench (tests/test_st_fm_same.py).
 * check_op: operators.s against the imported kernels it stands for, one block at a
 * time on random operator states. same_run: one track of the whole engine through a
 * random score; the hash of its output and state, for two versions. Never in a bank. */
typedef unsigned u32;typedef int s32;typedef unsigned short u16;typedef unsigned char u8;
#define CONTEXT ((u32 *)0x80000570u)
#define VOICE ((u32 *)0x80000000u)
static u32 seed;
static u32 rnd(void){seed=seed*1664525u+1013904223u;return seed>>8;}
static u32 word(void){return rnd()<<16^rnd();}
static void set_macsr(u32 v){__asm__ volatile("move.l %0,%%macsr"::"d"(v):"cc");}
static u32 clear_acc(void)
{u32 a,b,c,d;__asm__ volatile("movclr.l %%acc0,%0\n\tmovclr.l %%acc1,%1\n\tmovclr.l %%acc2,%2\n\tmovclr.l %%acc3,%3":"=d"(a),"=d"(b),"=d"(c),"=d"(d)::"cc");return (a|b|c|d)!=0;}
extern const s32 fm_waves[];
static u16 extended[20],params[64];
const void *same_extended(const void *p){(void)p;return extended;}
void fm_update(s32 pitch,void *voice,void *p);void fm_render(void *out,void *voice);
static s32 out[34];
#ifdef FM_OPERATORS
struct op {u32 op;s32 g1,g2;s32 *in1,*in2,*out,*raw;};
typedef void kernel(u32,const struct op *);
extern kernel fm_op_mod_one,fm_op_mod_two,fm_op_fb_one,fm_op_fb_two;
extern u8 fm_core[],fm_kernels[];                            /* the imported ones: operators.s */
static kernel *const ours[4]={fm_op_mod_one,fm_op_mod_two,fm_op_fb_one,fm_op_fb_two};
static const u16 theirs[4]={0x4d4,0x874,0xbd0,0x1e4};
static s32 in[2][34],wild[2][257],got[2][2][34];
static u32 from[98],left[2][98];
u32 seen[16];                                      /* still, one and two inputs, ramps... */
u32 seen_count(u32 i){return seen[i&15];}
static s32 gain(void)
{switch(rnd()&7){case 0:case 1:case 2:return 0;case 3:return 0x7fffffff;case 4:return (s32)(rnd()&63);case 5:return (s32)word();default:return (s32)(word()>>1);}}
static s32 near(s32 v){switch(rnd()&3){case 0:return v;case 1:return v>=0x7ffffff0?v:v+(s32)(rnd()&15);default:return gain();}}
static u32 wave(void){return rnd()&7?(u32)(fm_waves+257*(rnd()%26)):(u32)wild[rnd()&1];}
/* differing words << 16 | cases */
u32 check_op(u32 which,u32 cases,u32 start)
{
    u32 k,i,j,bad=0,t,o,*c,*s,mode;static struct op p;
    seed=start;for(i=0;i<16;i++)seen[i]=0;
    for(k=0;k<cases;k++){
        t=rnd()&7;o=rnd()&3;c=(u32 *)((u8 *)CONTEXT+0x708*t);s=c+22*o;
        for(i=0;i<98;i++)c[i]=word();
        for(j=0;j<2;j++)for(i=0;i<257;i++)wild[j][i]=(k&1)?(rnd()&1?0x7fffffff:(s32)0x80000000):(s32)word();
        for(j=0;j<2;j++){mode=rnd()&3;for(i=0;i<34;i++)in[j][i]=mode==0?0:mode==1?(s32)word():mode==2?(s32)word()>>3:(rnd()&1?0x7fffffff:(s32)0x80000000);}
        s[7]=word()&0xffffffu;s[8]=rnd()&1?word()&0x3fffffu:word();
        s[11]=(u32)gain();s[10]=(u32)near((s32)s[11]);
        s[14]=(u32)gain();s[15]=(u32)gain();
        s[16]=(u32)(rnd()%0x7f01u)<<16;s[17]=(rnd()&1)?s[16]:(u32)(rnd()%0x7f01u)<<16;
        s[18]=wave();s[19]=wave();s[20]=(rnd()&3)?s[18]:wave();s[21]=(rnd()&3)?s[19]:wave();
        c[0x168/4]=word();c[0x16c/4]=rnd()&1?0:(rnd()%0x7f01u)<<16;c[0x170/4]=0;
        if(rnd()&3){s32 a=(s32)((c[0x16c/4]>>16)*0xa2f980u>>15);c[0x170/4]=(u32)a;}else if(rnd()&1)c[0x170/4]=(u32)gain();
        p.op=o;p.g1=near((s32)s[14]);p.g2=near((s32)s[15]);p.in1=in[0];p.in2=in[1];
        for(i=0;i<98;i++)from[i]=c[i];
        if(which<2){
            u32 a=(s[14]|(u32)((p.g1-(s32)s[14])>>5))!=0,b=(s[15]|(u32)((p.g2-(s32)s[15])>>5))!=0;
            seen[a+b]++;seen[3]+=!a && b;seen[4+((((p.g1-(s32)s[14])>>5)|((p.g2-(s32)s[15])>>5))!=0)]++;
        }else seen[6+((c[0x16c/4]|c[0x170/4])!=0)]++;
        if(which&1){u32 r=s[18]==s[20] && s[19]==s[21] && s[16]!=s[17];seen[8+r]++;}
        for(j=0;j<2;j++){
            for(i=0;i<98;i++)c[i]=from[i];
            for(i=0;i<34;i++)got[j][0][i]=got[j][1][i]=0x5a5a5a5a;
            p.out=got[j][0]+1;p.raw=got[j][1]+1;clear_acc();set_macsr(0xa0);
            (j?ours[which]:(kernel *)(fm_kernels+theirs[which]))(t,&p);
            __asm__ volatile("move.l %%macsr,%0":"=d"(mode));bad+=(mode&0xf0)!=0xa0;bad+=clear_acc();
            for(i=0;i<98;i++)left[j][i]=c[i];
        }
        for(i=0;i<98;i++)bad+=left[0][i]!=left[1][i];
        for(j=0;j<2;j++)for(i=0;i<34;i++)bad+=got[0][j][i]!=got[1][j][i];
        set_macsr(0);
    }
    return (bad>0xffff?0xffff:bad)<<16|cases;
}
void fm_op_out(u32 track,s32 mix);
/* the mixer and the output stage in one loop, against the imported pair */
u32 check_out(u32 cases,u32 start)
{
    u32 k,i,j,bad=0,t,*c,mode;s32 mix,*o,*bus=(s32 *)0x8000ec94u;u32 was,now[2];
    seed=start;
    for(k=0;k<cases;k++){
        t=rnd()&7;c=(u32 *)((u8 *)CONTEXT+0x708*t);o=(s32 *)(0x80003840u+128*t);
        for(i=0;i<98;i++)c[i]=word();
        c[0x160/4]=k%10-1;
        for(j=0;j<7;j++){mode=rnd()&3;for(i=0;i<64;i++)bus[64*j+i]=mode==0?0:mode==1?(s32)word():(rnd()&1?0x7fffffff:(s32)0x80000000);}
        if(k&1){c[0x174/4]=(rnd()%0x7f01u)<<14;mix=(s32)((rnd()%0x7f01u)<<16);}else{c[0x174/4]=word();mix=(s32)word();}
        was=c[0x174/4];
        for(j=0;j<2;j++){
            c[0x174/4]=was;for(i=0;i<32;i++)o[i]=0x5a5a5a5a;
            clear_acc();set_macsr(0xa0);
            if(j)fm_op_out(t,mix);
            else {((void (*)(u32,s32))(fm_core+0xf00))(t,mix);((void (*)(u32))(fm_core+0xd9c))(t);}
            bad+=clear_acc();set_macsr(0);
            for(i=0;i<32;i++)got[j][0][i]=o[i];
            now[j]=c[0x174/4];
        }
        bad+=now[0]!=now[1];
        for(i=0;i<32;i++)bad+=got[0][0][i]!=got[1][0][i];
    }
    return (bad>0xffff?0xffff:bad)<<16|cases;
}
#endif
static const u16 low[28]={0,0,0,0,0x2500,0,0,0},high[28]={0x700,0x1200,0x2300,360*88,0x5900,0x7f00,0x7f00,0x7f00};
static u16 knob(u32 a,u32 b){switch(rnd()&7){case 0:return (u16)a;case 1:return (u16)b;case 2:return (u16)((a+b)/2&0xff00);default:return (u16)(a+rnd()%(b-a+1));}}
static void turn(u32 i)
{
    static const u8 at[8]={0x12,0x13,0x14,0x15,0x16,0x17,0x1a,0x19};
    if(i<8)params[at[i]]=knob(low[i],high[i]);
    else if(i<24){static const u16 top[16]={0x7f00,0x7f00,0x7f00,0x7f00,0x7f00,0x7f00,0x7f00,0x7f00,0x7f00,0x100,0x100,0x400,0x7f00,0x100,0x100,0x7f00};
        u32 k=i-8;extended[k]=top[k]==0x100?(u16)((rnd()&1)<<8):knob(k==15?0x100:0,top[k]);}
    else extended[17+(i-24)%3]=knob(0x100,0x7f00);
}
static u32 live;static s32 peak;
u32 same_live(void){return live;}
u32 same_peak(void){return (u32)peak;}
/* n blocks on track t; settled: 0 knobs keep moving, 1 only at notes */
u32 same_run(u32 t,u32 start,u32 n,u32 settled)
{
    u32 h=0x811c9dc5u,b,i,next=0,release=0;s32 note=60<<16,glide=0;u32 *v=(u32 *)((u8 *)VOICE+0x708*t);static u16 row[64];
    seed=start;live=0;peak=0;*(volatile u32 *)0x80008184u=1000;
    for(i=0;i<257;i++)((s32 *)0x80004b70u)[i]=fm_waves[257*25+i];    /* the stock OS's sine, which HARM 0 plays, */
    for(i=0,h=0x40000000u;i<2048;i++){((u32 *)0x8000a888u)[i]=h;h+=(h>>12)*11357u>>13;}    /* and its octave, in SRAM */
    h=0x811c9dc5u;
    for(i=0;i<0x708/4;i++)v[i]=0;
    for(i=0;i<20;i++)extended[i]=0;
    for(i=0;i<27;i++)turn(i);
    for(b=0;b<n;b++){
        v[0x38/4]=0;v[0x3c/4]=0;
        if(b==next){
            for(i=0;i<27;i++)if(!(rnd()&3))turn(i);
            if(rnd()&1)params[0x1a]=0;
            v[0x38/4]=1;note=(s32)((24+rnd()%84)<<16|(rnd()&1?0:rnd()&0xffff));next=b+4+rnd()%60;release=b+2+rnd()%40;
        }else if(b==release)v[0x3c/4]=1;
        else if(!settled && !(rnd()&3))turn(rnd()%27);
        if(!(rnd()&7))glide=rnd()&1?0:(s32)(rnd()&0x3fff)-0x2000;       /* the pitch alone moves: bends, slides */
        note+=glide;
        if(!(rnd()&255))for(i=0;i<0x708/4;i++)v[i]=i==14 || i==15?v[i]:word();    /* another machine had the track */
        for(i=0;i<64;i++)row[i]=params[i];
        for(i=0;i<34;i++)out[i]=0x5a5a5a5a;
        set_macsr(0xa0);fm_update(note,v,row);fm_render(out+1,v);
        h=(h^clear_acc())*16777619u;set_macsr(0);
        {u32 on=0;for(i=1;i<33;i++){s32 a=out[i]<0?~out[i]:out[i];on|=(u32)a;if(a>peak)peak=a;}live+=on!=0;}
        for(i=0;i<34;i++)h=(h^(u32)out[i])*16777619u;
        for(i=0;i<98;i++)if((i%22)<18 || i>=88)h=(h^((u32 *)((u8 *)CONTEXT+0x708*t))[i])*16777619u;    /* not the wave pointers */
    }
    return h;
}
