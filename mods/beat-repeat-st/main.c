/* SPDX-License-Identifier: GPL-2.0-or-later
 * Main repeat: capture USB MAIN and replace physical main while held.
 * Heap and input are task-only; native output gating lasts one IRQ only.
 */
#include <syntakt/modules.h>
#include <syntakt/output.h>
#include "engine.h"
#ifndef BR_NATIVE
#define BR_MALLOC ((void *(*)(br_u32))0x401036d0u)
#define BR_HELD ((br_u32 (*)(br_u32))0x40102f40u)
#define BR_BPM (*(const volatile br_u32 *)0x402d7360u)
#endif
extern br_u32 br_irq_lock(void);
extern void br_irq_unlock(br_u32);
extern void br_sink32(br_s32 *,const br_s32 *);
static struct br_engine engine;
static struct br_control control;
/* Readable in a debugger; 0 waiting, 1 capturing, 2 allocation failed.
 * A failure disables this effect without rejecting the rest of the bank. */
volatile br_u32 br_status;
static br_u32 physical_active;
static unsigned char physical_saved;
static unsigned char *top(void *controller)
{
    unsigned char *m=controller,*n=*(unsigned char **)(m+0x1c);
    return n && n!=m+0x14?*(unsigned char **)(n+8):0;
}
static int main_screen(void *controller)
{
    unsigned char *v=controller?top(controller):0;
    return v && *(const br_u32 *)v==0x401c849cu;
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
static void physical_begin(void)
{
    if(engine.history && ((engine.command&7u) || engine.active || engine.fade)){
        physical_saved=ST_OUTPUT_INT_TO_MAIN;
        physical_active=1;ST_OUTPUT_INT_TO_MAIN=0;
    }
}
/* Also subscribed at IRQ exit: an early native path that skipped the mixer
 * must never leave the runtime setting muted for the next block/UI task. */
static void physical_restore(void)
{
    if(physical_active){ST_OUTPUT_INT_TO_MAIN=physical_saved;physical_active=0;}
}
static void physical_output(br_s32 *codec,const br_s32 *pcm)
{
    if(!physical_active)return;
    physical_restore();
    br_sink32(codec,pcm);
}
static int initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6)return 1;
    br_engine_init(&engine,0,0);return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_KEY,(void (*)(void))key},{ST_EV_TICK,(void (*)(void))tick},
    {ST_EV_RENDER_IN,(void (*)(void))physical_begin},
    {ST_EV_USB_MAIN,(void (*)(void))audio},
    {ST_EV_MAIN_OUT,(void (*)(void))physical_output},
    {ST_EV_RENDER_OUT,(void (*)(void))physical_restore}};
const struct st_smz_module br_module={"BEAT REPEAT",initialize,subscriptions,6};
