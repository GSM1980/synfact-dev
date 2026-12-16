/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's GEN page menu (UI task): YES on the GEN page opens it, UP/DOWN
 * choose, YES applies, NO leaves. GENERATE writes a new line (gen.c) into
 * the active track, MUTATE changes the line that is there, UNDO puts back
 * what the last GENERATE or MUTATE replaced.
 *
 * Writes go through the track model's own setters, as the TRIG keys and
 * ARP's do: the trig (40029faa on, 40029f32 off, which also clears the
 * step's note lanes and locks as removing a trig by hand does), the step's
 * NOTE (4002817a), and the ACNT/SLDE locks through the SYN view
 * (syntakt/pattern.h, as SP SLICE's allocation menu). Each write is read
 * back; if one is refused, every step written so far is put back and the
 * menu says so. Steps past the track length are never touched, and steps
 * that hold a trigless lock are left as they are.
 *
 * Built on SP SLICE's allocation menu (mods/samplers-st/allocate.inc): the
 * same view gate, key and encoder handling, and drawing.
 */
#include <syntakt/modules.h>
#include <syntakt/pattern.h>
#include "gen.h"
typedef st_u32 u32;typedef unsigned char u8;typedef unsigned short u16;
#define ACID_TYPE 74u
#define ACID_BASE (0x1f9u+(ACID_TYPE-64u)*32u)
#define ACID_ACNT (ACID_BASE+6u)
#define ACID_SLDE (ACID_BASE+7u)
#define ACID_GEN_FIRST 12u /* DENS ACCP SLDP RNGE OCTP MUT */
#define ACID_GEN_PAGE 2u
#define KEY_YES 12u
#define KEY_NO 13u
#define KEY_UP 14u
#define KEY_DOWN 15u
/* OS 1.42, as SP SLICE's menu takes them */
#define VIEW_TYPE ((u32 (*)(void *))0x40030622u)
#define VIEW_TRACK ((u32 (*)(void *))0x4001ff74u)
#define VIEW_GET ((u32 (*)(void *,u32,u8 *))0x40039160u)
#define VIEW_TRIG ((u32 (*)(void *))0x400c3582u)
#define VIEW_RECORD ((u32 (*)(void *))0x400c3062u)
#define VIEW_SELECTING ((u32 (*)(void *))0x400c3340u)
#define VIEW_INVALIDATE ((void (*)(void *))0x400ffe22u)
#define VIEW_NOTIFY ((void (*)(void *,const char *,...))0x400c347cu)
#define CLOCK ((u32 (*)(void))0x400c2d56u)
#define FONT_OF ((void *(*)(void *))0x400f9478u)
#define TEXT ((void (*)(void *,void *,int,int,u32,const char *))0x400f8b68u)
#define FILL ((void (*)(void *,int,int,int,int,u32))0x400f7fb6u)
#define FRAME ((void (*)(void *,int,int,int,int,u32))0x400f7d9au)
#define FONT ((void *)0x443db210u)
/* the track model's setters (track model, step, value); each refuses a
 * step past the track length */
#define TRIG_ON ((void (*)(void *,u32,u32))0x40029faau)
#define TRIG_SET ((void (*)(void *,u32,u32))0x40029f32u)
#define NOTE_SET ((void (*)(void *,u32,u32))0x4002817au)
/* the active pattern (ARP's scale reader, mods/arp-st/view.c) */
#define APP ((void *(*)(void))0x4016e9c8u)
#define PATTERN ((void *(*)(void *))0x40019000u)
#define SCALE_DEGREES 0x40248b38u
/* the track data (chord.h): flags word per step, NOTE per step, default NOTE */
#define STEP_NOTE(s) (0x2c0u+(s))
#define TRACK_NOTE 0x3c5u
#define NOTE_INHERIT 255u
enum {GENERATE,MUTATE,UNDO,CHOICES};
static const char *const acid_menu_names[CHOICES]={"GENERATE NEW LINE","MUTATE LINE","UNDO LAST"};
struct acid_step {u16 flags;u8 note,trig;int accent,slide;};
static struct {
    u32 view,vtable,model,selection,track,page,choice,down,down_view;
    void *pattern_track,*pattern_data;
    const char *status;
} acid_menu;
static struct {
    void *pattern_track,*pattern_data;u32 length,valid;
    struct acid_step step[ACID_GEN_STEPS];
} acid_undo;
static u32 acid_seed=0x9e3779b9u;
static struct acid_line acid_line_buffer;
static struct acid_step acid_before[ACID_GEN_STEPS];

static int eligible(void *view)
{
    u8 *v=view;const u32 *pages;u32 vt;
    if(!v)return 0;vt=*(u32 *)v;
    if(vt!=0x401c7ad8u && vt!=0x401c8ad8u && vt!=0x401ca37cu &&
       vt!=0x401c9034u && vt!=0x40240294u && vt!=0x401c9a9cu)return 0;
    if(*(u32 *)(v+0x88)!=0x14 || *(u32 *)(v+0x90)!=ACID_GEN_PAGE)return 0;
    pages=*(const u32 **)(v+0x7c);
    return pages && pages[0]==6 && VIEW_TYPE(view)==ACID_TYPE &&
        !(u8)VIEW_SELECTING(*(void **)(v+0x6c)) &&
        !(u8)VIEW_TRIG(*(void **)(v+0x6c)) &&
        !(u8)VIEW_RECORD(*(void **)(v+0x6c));
}
static int matches(void *view)
{
    u8 *v=view;void *track;
    if(!acid_menu.view || acid_menu.view!=(u32)view ||
       *(u32 *)v!=acid_menu.vtable || *(u32 *)(v+0x74)!=acid_menu.model ||
       *(u32 *)(v+0x6c)!=acid_menu.selection ||
       *(u32 *)(v+0x90)!=acid_menu.page || !eligible(view) ||
       VIEW_TRACK(*(void **)(v+0x74))!=acid_menu.track)return 0;
    track=st_pattern_active_track(*(void **)(v+0x68));
    return track && track==acid_menu.pattern_track &&
        st_pattern_track_data(track)==acid_menu.pattern_data;
}
static void menu_close(void *view)
{
    u32 redraw=acid_menu.view && acid_menu.view==(u32)view;
    acid_menu.view=0;if(redraw)VIEW_INVALIDATE(view);
}
static u32 control(void *view,u32 index)
{u8 locked=0;return (VIEW_GET(view,ACID_BASE+index,&locked)&65535u)>>8;}
/* The pattern's keyboard scale, as ARP reads it; mask 0: none set. */
static void pattern_scale(struct acid_gen_scale *s)
{
    void *app=APP(),*pattern=app?PATTERN(app):0;u8 *model;const volatile signed char *h;
    int row,i;
    s->mask=0;s->root=0;
    if(!pattern)return;
    model=(u8 *)pattern+0x2cu;
    h=((const volatile signed char *(*)(void *))(*(u32 **)model)[0x28/4])(model);
    if(!h || (row=h[0x1e]+1)<1 || row>35)return;
    {
        const int *degree=(const int *)(SCALE_DEGREES+64u*(u32)row);
        for(i=8;i<16;i++)s->mask|=1u<<((u32)degree[i]%12u);
    }
    s->root=h[0x20]%12;if(s->root<0)s->root+=12;
}
static const volatile u16 *flag_words(void){return (const volatile u16 *)acid_menu.pattern_data;}
static const volatile u8 *track_bytes(void){return (const volatile u8 *)acid_menu.pattern_data;}
static void step_read(void *view,u32 s,struct acid_step *out)
{
    out->flags=flag_words()[s];out->trig=(u8)(out->flags&1u);out->note=track_bytes()[STEP_NOTE(s)];
    out->accent=st_pattern_lock_get(view,s,ACID_ACNT);out->slide=st_pattern_lock_get(view,s,ACID_SLDE);
}
/* A trigless lock step (lock bit, no trig): never touched. */
static int kept(const struct acid_step *b){return !(b->flags&1u) && (b->flags&4u);}
/* A switch lock: on as 100h; off as no lock, or a 0 lock over a Sound
 * that has it on. Returns the lock value expected back (-1: none). */
static int switch_write(void *view,u32 s,u32 id,u32 on,u32 sound_on)
{
    if(on){st_pattern_lock_set(view,s,id,0x100u);return 0x100;}
    if(sound_on){st_pattern_lock_set(view,s,id,0);return 0;}
    if(st_pattern_lock_get(view,s,id)>=0)st_pattern_lock_clear(view,s,id);
    return -1;
}
static void lock_restore(void *view,u32 s,u32 id,int value)
{
    if(value<0){if(st_pattern_lock_get(view,s,id)>=0)st_pattern_lock_clear(view,s,id);}
    else st_pattern_lock_set(view,s,id,(u32)value);
}
/* Put step s back as b was. Returns 1 when it reads back so. */
static int step_restore(void *view,u32 s,const struct acid_step *b)
{
    void *t=acid_menu.pattern_track;struct acid_step now;
    step_read(view,s,&now);
    if(now.trig && !b->trig)TRIG_SET(t,s,0);
    if(!now.trig && b->trig)TRIG_ON(t,s,1);
    if(b->trig){
        NOTE_SET(t,s,b->note==NOTE_INHERIT?0xffffffffu:b->note);
        lock_restore(view,s,ACID_ACNT,b->accent);lock_restore(view,s,ACID_SLDE,b->slide);
    }
    step_read(view,s,&now);
    return now.trig==b->trig && (!b->trig || (now.note==b->note &&
        now.accent==b->accent && now.slide==b->slide));
}
/* Write line into the track; on a refusal, restore every step. */
static const char *line_write(void *view,const struct acid_line *line,const struct acid_step *before)
{
    void *t=acid_menu.pattern_track;u32 s,i,acnt_on=control(view,6)!=0,slde_on=control(view,7)!=0;
    int accent,slide;struct acid_step now;
    for(s=0;s<line->length;s++){
        if(kept(&before[s]))continue;
        if(!line->trig[s]){if(before[s].trig)TRIG_SET(t,s,0);}
        else {
            if(!before[s].trig)TRIG_ON(t,s,1);
            NOTE_SET(t,s,line->note[s]);
            accent=switch_write(view,s,ACID_ACNT,line->accent[s],acnt_on);
            slide=switch_write(view,s,ACID_SLDE,line->slide[s],slde_on);
        }
        step_read(view,s,&now);
        if(now.trig!=line->trig[s] || (line->trig[s] && (now.note!=line->note[s] ||
           now.accent!=accent || now.slide!=slide))){
            int restored=1;
            for(i=0;i<=s;i++)if(!kept(&before[i]) && !step_restore(view,i,&before[i]))restored=0;
            return restored?"COULD NOT APPLY":"CHECK THE PATTERN";
        }
    }
    return 0;
}
/* The line that is in the track now (for MUTATE). */
static void line_read(void *view,struct acid_line *line,const struct acid_step *b,u32 length)
{
    u32 s,acnt_on=control(view,6)!=0,slde_on=control(view,7)!=0,track_note=track_bytes()[TRACK_NOTE];
    line->length=length;
    for(s=0;s<length;s++){
        line->trig[s]=b[s].trig;
        line->note[s]=(u8)(b[s].note==NOTE_INHERIT?track_note:b[s].note);
        line->accent[s]=(u8)(b[s].accent>=0?b[s].accent>>8!=0:acnt_on);
        line->slide[s]=(u8)(b[s].slide>=0?b[s].slide>>8!=0:slde_on);
    }
    acid_gen_normalize(line);
}
static void apply(void *view)
{
    struct acid_gen_params p;struct acid_gen_scale scale;struct acid_line *line=&acid_line_buffer;
    u32 length,s,n=0;int track_note;const char *error;
    if(!matches(view)){menu_close(view);return;}
    length=st_pattern_track_length(acid_menu.pattern_track);
    if(!length || length>ACID_GEN_STEPS){acid_menu.status="INVALID TRACK";return;}
    if(acid_menu.choice==UNDO){
        if(!acid_undo.valid || acid_undo.pattern_track!=acid_menu.pattern_track ||
           acid_undo.pattern_data!=acid_menu.pattern_data || acid_undo.length!=length){
            acid_menu.status="NOTHING TO UNDO";return;}
        for(s=0;s<length;s++)if(!kept(&acid_undo.step[s]) && !step_restore(view,s,&acid_undo.step[s]))n++;
        acid_undo.valid=0;acid_menu.status=n?"CHECK THE PATTERN":"LINE RESTORED";return;
    }
    p.density=control(view,ACID_GEN_FIRST);p.accent=control(view,ACID_GEN_FIRST+1);
    p.slide=control(view,ACID_GEN_FIRST+2);p.range=control(view,ACID_GEN_FIRST+3);
    p.octave=control(view,ACID_GEN_FIRST+4);p.mutate=control(view,ACID_GEN_FIRST+5);
    pattern_scale(&scale);
    track_note=track_bytes()[TRACK_NOTE];
    for(s=0;s<length;s++)step_read(view,s,&acid_before[s]);
    if(acid_menu.choice==MUTATE){
        line_read(view,line,acid_before,length);
        acid_gen_mutate(line,track_note,&scale,&p,&acid_seed);
    }else acid_gen_generate(line,length,track_note,&scale,&p,&acid_seed);
    if(line->length!=length){acid_menu.status="INVALID TRACK";return;}
    error=line_write(view,line,acid_before);
    if(error){acid_menu.status=error;return;}
    acid_undo.pattern_track=acid_menu.pattern_track;acid_undo.pattern_data=acid_menu.pattern_data;
    acid_undo.length=length;
    for(s=0;s<length;s++)acid_undo.step[s]=acid_before[s];
    acid_undo.valid=1;
    acid_menu.status=acid_menu.choice==MUTATE?"LINE MUTATED":"NEW LINE";
}
static int pre_key(void *view,void *event,u32 phase)
{
    const u32 *words=event;u32 key,flags,bit=0,was_down;u8 *v=view;void *track;
    if(phase!=1 || !v || !words)return 0;
    key=words[3];flags=words[4];if(key>=KEY_YES && key<=KEY_DOWN)bit=1u<<(key-KEY_YES);
    was_down=acid_menu.down_view==(u32)view?acid_menu.down&bit:0;
    if(!(flags&1u) && bit && (acid_menu.down&bit)){
        acid_menu.down&=~bit;return acid_menu.down_view==(u32)view;
    }
    if(acid_menu.view && !matches(view))menu_close(view);
    if(!acid_menu.view){
        if(key!=KEY_YES || !(flags&1u) || (flags&(2u|8u)) || was_down || !eligible(view))return 0;
        track=st_pattern_active_track(*(void **)(v+0x68));
        if(!track || !st_pattern_track_data(track))return 0;
        acid_menu.view=(u32)view;acid_menu.vtable=*(u32 *)v;
        acid_menu.model=*(u32 *)(v+0x74);acid_menu.selection=*(u32 *)(v+0x6c);
        acid_menu.page=*(u32 *)(v+0x90);acid_menu.track=VIEW_TRACK(*(void **)(v+0x74));
        acid_menu.pattern_track=track;acid_menu.pattern_data=st_pattern_track_data(track);
        acid_menu.status=0;
        acid_seed^=CLOCK();if(!acid_seed)acid_seed=0x9e3779b9u;
        acid_menu.down_view=(u32)view;acid_menu.down=bit;
        VIEW_INVALIDATE(view);return 1;
    }
    if(!bit || (flags&2u)){
        if(flags&1u)menu_close(view);return 0;
    }
    if(!(flags&1u))return 1;
    acid_menu.down_view=(u32)view;acid_menu.down|=bit;
    if(key==KEY_UP || key==KEY_DOWN){
        if(key==KEY_UP && acid_menu.choice)acid_menu.choice--;
        if(key==KEY_DOWN && acid_menu.choice+1u<CHOICES)acid_menu.choice++;
        VIEW_INVALIDATE(view);return 1;
    }
    if(was_down || (flags&8u))return 1;
    if(key==KEY_NO)menu_close(view);
    else {
        apply(view);menu_close(view);
        if(acid_menu.status)VIEW_NOTIFY(*(void **)(v+0x6c),"%s",acid_menu.status);
    }
    return 1;
}
static int encoder(void *view,void *event,u32 id)
{
    (void)event;(void)id;
    if(!acid_menu.view)return 0;
    if(matches(view))return 1;
    menu_close(view);return 0;
}
int acid_menu_idle(void *view)
{
    if(!acid_menu.view || acid_menu.view!=(u32)view)return 0;
    if(!matches(view)){acid_menu.view=0;return 1;}return 0;
}
int acid_menu_draw(void *view,void *ctx)
{
    void *font;u32 i;int y;
    if(!matches(view))return 0;
    font=FONT_OF(FONT);
    FILL(ctx,20,2,127,54,0);FRAME(ctx,20,2,127,54,1);
    TEXT(ctx,font,25,45,92,"ACID GENERATOR");
    FILL(ctx,24,42,123,42,1);
    for(i=0;i<CHOICES;i++){
        y=34-9*(int)i;
        TEXT(ctx,font,25,y,93,acid_menu_names[i]);
        if(i==acid_menu.choice)FILL(ctx,23,y-1,124,y+6,0xffffffffu);
    }
    TEXT(ctx,font,25,6,93,"YES APPLY   NO EXIT");
    return 1;
}
static int init(const struct st_smz_api *api)
{
    if(!api || api->version<3)return 1;
    acid_menu.view=acid_menu.down=acid_menu.down_view=acid_menu.choice=0;
    acid_undo.valid=0;return 0;
}
static const struct st_smz_subscription acid_menu_events[]={
    {ST_EV_ENC|ST_EV_VIEW,(void (*)(void))encoder},
    {ST_EV_KEY|ST_EV_VIEW|ST_EV_PRE,(void (*)(void))pre_key}};
const struct st_smz_module acid_generator_module={"SY ACID GENERATOR",init,acid_menu_events,2};
