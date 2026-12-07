/* OS 1.42 real mixer/output differential on the physical EMAC model. */
#include <syntakt/output.h>
typedef unsigned int u32;
#define R(a) (*(volatile u32 *)(a))
#define CFG ((const volatile u32 *)0x405f0000u)
#define WORK 0x40620000u
extern u32 st_probe_call(u32,u32,u32,u32,u32,u32);
extern void st_probe_mac_get(u32 *),st_probe_mac_set(const u32 *);
static u32 reference_tx[256],reference_mac[8];
static const u32 empty_list[1]={0};
u32 project_load(void)
{
    u32 i;for(i=0;i<CFG[3];i+=4)R(CFG[1]+i)=0;
    for(i=0;i<CFG[2];i+=4)R(CFG[1]+i)=R(CFG[0]+i);
    return 0;
}
static void setup(void)
{
    u32 i;for(i=0;i<65536;i+=4)R(0x80000000u+i)=0;
    for(i=0;i<4096;i+=4){R(0x40610000u+i)=0;R(WORK+i)=0;}
    R(0x800030b8u)=0x40610000u;R(0x43bd83bcu)=2;
    R(0x43bdd4d8u)=R(0x455406dcu)=R(0x43bd8684u)=R(0x43bd8688u)=0;
    R(0x43bdcf64u)=R(0x43bdcf68u)=0xc0000000u;
    *(volatile unsigned char *)0x8000313du=2;
    *(volatile unsigned char *)0x8000313cu=1;
    R(CFG[5])=0;R(CFG[6])=0;R(CFG[11])=0;
    R(CFG[10]+2)=(u32)empty_list;
}
u32 project_check(u32 which)
{
    u32 i;setup();
    if(st_probe_call(0x4008f242u,0,0,WORK,0,0))return 1;
    for(i=0;i<256;i++)reference_tx[i]=R(0x80000000u+4*i);
    st_probe_mac_get(reference_mac);
    setup();R(CFG[11])=1;
    if(((u32 (*)(void))CFG[4])()!=2)return 2;
    for(i=0;i<384;i++)R(0x8000dad0u+4*i)=0x12345678u;
    if(which==1)R(CFG[11])=0; /* completion after render-in */
    if(st_probe_call(CFG[7],0,0,WORK,0,0))return 3;
    {u32 mac[8];st_probe_mac_get(mac);
     for(i=0;i<8;i++)if(mac[i]!=reference_mac[i])return 0x50000000u+i;}
    for(i=0;i<64;i++)if(R(0x80004760u+80*(i/2)+4*(i&1)))return 0x20000000u+i;
    for(i=0;i<384;i++)if(R(0x8000dad0u+4*i))return 0x30000000u+i;
    for(i=0;i<256;i++)if(R(0x80000000u+4*i)!=reference_tx[i])return 0x40000000u+i;
    if(st_probe_call(CFG[8],0,0,0,0,0))return 4;
    if(st_probe_call(CFG[9],0,0,0,0,0))return 5;
    R(CFG[11])=0;
    if(((u32 (*)(void))CFG[4])())return 6;
    return 0;
}
u32 project_prepare(u32 active)
{setup();R(CFG[11])=active;((u32 (*)(void))CFG[4])();return 0;}

/* Re-execute the linked native mixer with the same inputs. On held blocks a
 * stand-in supplies new PCM at the USB event and publishes both MAIN pairs.
 * All other SRAM, gain history and physical EMAC state enter the comparison. */
static const u32 clean_mac[8]={0x28,0,0,0,0,0,0,0xffffffffu};

static u32 noise(u32 x){return x*1664525u+1013904223u;}
static void held_pcm(u32 *out)
{
    u32 i;
    for(i=0;i<64;i++)out[i]=0x76543210u+0x777777u*i;
}
static void (*const usb_list[])(u32 *)={held_pcm,0};

u32 repeat_prepare(u32 bank,u32 level,u32 seed)
{
    u32 i;
    setup();R(0x455406dcu)=bank;R(0x43bdd4d8u)=bank^1u;R(CFG[12])=0;
    *(volatile unsigned char *)0x80003144u=level;
    for(i=0;i<0x800;i+=4){
        R(0x80000000u+i)=0x56789abcu;
        R(0x8000e1b0u+i)=(int)(seed=noise(seed))>>8;
    }
    for(i=0;i<0x50;i+=4)R(0x8000e110u+i)=(int)(seed=noise(seed))>>4;
    for(i=0;i<0x60;i+=4){
        R(0x80006240u+i)=(int)(seed=noise(seed))>>4;
        R(0x8000e0d0u+i)=(int)(seed=noise(seed))>>4;
    }
    st_probe_mac_set(clean_mac);
    return 0;
}

u32 repeat_input(u32 bank,u32 seed,u32 phase)
{
    u32 i;
    R(0x455406dcu)=bank;R(0x43bdd4d8u)=bank^1u;
    for(i=0;i<0xc00;i+=4)R(0x80003550u+i)=(int)(seed=noise(seed))>>4;
    R(CFG[12])=phase==2;
    R(CFG[13]+2)=phase?(u32)usb_list:(u32)empty_list;
    *(volatile unsigned char *)0x8000313du=phase?0:2;
    return 0;
}

u32 repeat_digest(u32 phase)
{
    u32 i,mac[8],sum=2166136261u;
    if(phase){
        u32 dst=0x80000000u+1024u*R(0x455406dcu);
        for(i=0;i<32;i++){
            u32 l=R(0x8000ded0u+8*i),r=R(0x8000ded4u+8*i);
            R(0x80004760u+80*i)=l;R(0x80004764u+80*i)=r;
            R(dst+32*i+20)=(int)(0u-l)>>8;R(dst+32*i+12)=(int)(0u-r)>>8;
        }
        for(i=0;i<256;i+=4)R(0x8000dfd0u+i)=0;
    }
    for(i=0;i<65536;i+=4)sum=(sum^R(0x80000000u+i))*16777619u;
    for(i=0;i<0x38;i+=4)sum=(sum^R(0x43bd8684u+i))*16777619u;
    st_probe_mac_get(mac);
    for(i=0;i<8;i++)sum=(sum^mac[i])*16777619u;
    return sum;
}

u32 repeat_check_abi(void)
{return st_probe_call(0x4008f242u,0,0,WORK,0,0);}

u32 repeat_check_stems(u32 seed)
{
    u32 i,n,previous,target,original[34],actual[34],initial[8],mac[2][8];
    static const u32 arithmetic[]={0x28,0x20,0,0x10};
    for(n=0;n<256;n++){
        for(i=0;i<34;i++)original[i]=actual[i]=seed=noise(seed);
        for(i=1;i<7;i++)initial[i]=seed=noise(seed);
        initial[0]=arithmetic[(n>>3)&3u];initial[7]=0xffffffffu;
        previous=seed=noise(seed);
        target=previous;
        switch(n&7u){
        case 0:previous=target=0;break;
        case 1:previous=0;target=31;break;
        case 2:previous=0xffffffffu;target=1;break;
        case 3:target=previous+32;break;
        case 4:target=previous-1;break;
        case 5:target=seed=noise(seed);break;
        case 6:previous=0x7ffffff0u;target=0x8000000fu;break;
        case 7:break;
        }
        st_probe_mac_set(initial);
        if(st_probe_call(0x4008ff34u,(u32)(original+1),previous,target,0,0))return 0x10000u+n;
        st_probe_mac_get(mac[0]);
        st_probe_mac_set(initial);
        if(st_probe_call(CFG[14],(u32)(actual+1),previous,target,0,0))return 0x20000u+n;
        st_probe_mac_get(mac[1]);
        for(i=0;i<34;i++)if(original[i]!=actual[i])return 0x30000u+n;
        for(i=0;i<8;i++)if(mac[0][i]!=mac[1][i])return 0x40000u+n;
    }
    return 0;
}

u32 repeat_smooth_input(u32 seed,u32 phase,u32 replacing)
{
    u32 i;
    const u32 initial_mac[]={0x20,0x29981123u,0xdeaddeadu,0xfebab012u,0x7fffffffu,
                            0x12345678u,0x98765432u,0xffffffffu};
    if(!phase){
        setup();
        for(i=0;i<0xea8;i+=4)R(0x8000e9b0u+i)=seed=noise(seed);
        st_probe_mac_set(initial_mac);
    }
    if(phase%9==0){
        for(i=0;i<0xda0;i+=4)R(0x800021b0u+i)=seed=noise(seed);
    }else if(phase%3!=0){
        R(0x800021b0u+4*(seed%469))=noise(seed);
    }
    R(CFG[12])=replacing;
    return 0;
}

u32 repeat_smooth_cached(u32 phase,u32 mode)
{
    static struct st_smoother_cache cache;
    const u32 initial_mac[]={0x20,0x29981123u,0xdeaddeadu,0xfebab012u,0x7fffffffu,
                            0x12345678u,0x98765432u,0xffffffffu};
    u32 i;
    if(!phase){
        setup();
        st_probe_mac_set(initial_mac);
    }
    if(phase==32)R(0x800021b0u+4)=0x7fff8000u;
    if(phase==33)R(0x800021b0u+4)=0;
    if(phase==40){
        /* Four late differences to exercise the two-miss bound. */
        for(i=3;i<7;i++)R(0x8000e9b0u+i*128+4)=0x12345678u+i;
    }
    if(phase==50)R(0x800021b0u+4*448)=0x12348765u;
    if(phase==51)R(0x800021b0u+4*448)=0;
    R(CFG[12])=0;
    if(mode==1)((void (*)(void))CFG[15])();
    if(mode==2)((void (*)(struct st_smoother_cache *))CFG[16])(&cache);
    return 0;
}
