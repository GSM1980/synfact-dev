/* SPDX-License-Identifier: GPL-2.0-or-later
 * USB MAIN v1; no DAC/analog routing changes. Heap and input are task-only.
 */
#include <syntakt/modules.h>
#include <syntakt/output.h>
#include "engine.h"
#ifndef BR_NATIVE
#define BR_MALLOC ((void *(*)(br_u32))0x4010350cu)
#define BR_HELD ((br_u32 (*)(br_u32))0x40102d7cu)
#define BR_BPM (*(volatile br_u32 *)0x402d7010u)
#endif
extern br_u32 br_irq_lock(void);
extern void br_irq_unlock(br_u32);
static struct br_engine engine;
static struct br_control control;
/* Readable in a debugger; 0 waiting, 1 capturing, 2 allocation failed.
 * A failure disables this effect without rejecting the rest of the bank. */
volatile br_u32 br_status;
static unsigned char *top(void *controller)
{
    unsigned char *m=controller,*n=*(unsigned char **)(m+0x1c);
    return n && n!=m+0x14?*(unsigned char **)(n+8):0;
}
static int main_screen(void *controller)
{
    unsigned char *v=controller?top(controller):0;
    return v && *(br_u32 *)v==0x401c81fcu;
}
static void publish(void)
{
    br_u32 sr;
    if(engine.command==control.command)return;
    sr=br_irq_lock();engine.quarter=control.quarter;
    __asm__ volatile("" ::: "memory");engine.command=control.command;
    br_irq_unlock(sr);
}
static void cancel(void)
{control.count=0;control.command&=~7u;publish();}
/* TICK receives the view controller directly; KEY receives its app owner. */
static void tick(void *controller)
{
    br_s32 *pcm;br_u32 sr;
    if(!br_status){
        pcm=BR_MALLOC(4u*BR_CAPACITY*sizeof(br_s32));
        if((br_u32)pcm<0x40000000u){br_status=2;return;}
        /* No buffer clear: valid history starts at zero. Publish only after
         * allocation has returned; no IRQ exclusion surrounds malloc. */
        sr=br_irq_lock();engine.take=pcm+2u*BR_CAPACITY;
        __asm__ volatile("" ::: "memory");engine.history=pcm;br_status=1;
        br_irq_unlock(sr);
    }
    if(control.count && (!main_screen(controller) || !BR_HELD(2)))cancel();
}
static int key(void *app,void *event)
{
    br_u32 k=((const br_u32 *)event)[3],flags=((const br_u32 *)event)[4];int taken;
    taken=br_control_key(&control,k,flags,
        br_status==1 && main_screen(app?(unsigned char *)app+0x40:0) && !BR_HELD(1),BR_HELD(2),BR_BPM);
    publish();return taken;
}
static void audio(br_s32 *pcm){br_engine_process(&engine,pcm);}
static int initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6)return 1;
    br_engine_init(&engine,0,0);return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_KEY,(void (*)(void))key},{ST_EV_TICK,(void (*)(void))tick},
    {ST_EV_USB_MAIN,(void (*)(void))audio}};
const struct st_smz_module br_module={"BEAT REPEAT USB",initialize,subscriptions,3};
