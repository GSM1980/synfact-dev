/* SPDX-License-Identifier: GPL-2.0-or-later
 * ACID GEN: an acid line generator on its own TRIG page, after ARP's, on
 * every audio track (syntakt/trig-pages.h). UI task only, no AUDIO code.
 *
 * The page shows six settings on encoders A..F (DENS, ACCP, SLDP, RNGE,
 * OCTP, MUT), kept per track in this module's memory. The last ones turned
 * are kept on the unit as one shared set (core preferences, key
 * ST_PREF_ACID_GEN, written once the page is left) and every track starts
 * from them at power-on (0.2.0). YES opens a menu
 * (GENERATE NEW LINE, MUTATE LINE, UNDO LAST; UP/DOWN choose, YES applies,
 * NO leaves); TRIG + YES generates at once, as TRIG + YES randomizes the
 * native pages. The line (gen.c) is written into the active track:
 *
 *   trig        the track model's own setters, as the TRIG keys:
 *               40029f32(t,s,1) on, (t,s,0) off (which also clears the step's
 *               note lanes and locks, as removing a trig by hand does);
 *   note        the step's NOTE, 4002817a;
 *   accent      on SY ACID (machine 74) its ACNT lock, through the TRIG
 *               view's lock calls (syntakt/pattern.h); on any other
 *               machine the step's velocity, 40028362 (127, or the
 *               track's default);
 *   slide       on SY ACID its SLDE lock; other machines have no slide.
 *
 * Every write is read back; if the OS refuses one, every step written so
 * far is put back and the screen says so. Steps past the track length and
 * steps that hold a trigless lock are never touched.
 *
 * The menu follows SP SLICE's allocation menu (mods/samplers-st), the page
 * ARP's (mods/arp-st/view.c): its descriptor, drawing and encoder travel.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/native.h>
#include <syntakt/pattern.h>
#include <syntakt/trig-pages.h>
#include "gen.h"
typedef st_u32 u32;typedef unsigned char u8;typedef unsigned short u16;
#define DATA __attribute__((section(".data")))
#define GEN_TRACKS 12u
#define GEN_FIELDS 6u
#define ACID_TYPE 74u
#define ACID_BASE (0x1f9u+(ACID_TYPE-64u)*32u)
#define ACID_ACNT (ACID_BASE+6u)
#define ACID_SLDE (ACID_BASE+7u)
#define ACCENT_VELOCITY 127u
#define KEY_REC 9u
#define KEY_STOP 11u
#define KEY_YES 12u
#define KEY_NO 13u
#define KEY_UP 14u
#define KEY_DOWN 15u
#define KEY_TRIG 0x13u
/* OS 1.42 */
#define VIEW_TYPE ((u32 (*)(void *))0x40030622u)
#define VIEW_TRACK ((u32 (*)(void *))0x4001ff74u)
#define VIEW_TRIG ((u32 (*)(void *))0x400c3582u)
#define VIEW_RECORD ((u32 (*)(void *))0x400c3062u)
#define VIEW_INVALIDATE ((void (*)(void *))0x400ffe22u)
#define VIEW_NOTIFY ((void (*)(void *,const char *,...))0x400c347cu)
#define KEY_HELD ((u32 (*)(u32))0x40102f40u)
#define CLOCK ((u32 (*)(void))0x400c2d56u)
#define FONT_OF ((void *(*)(void *))0x400f9478u)
#define TEXT ((void (*)(void *,void *,int,int,u32,const char *))0x400f8b68u)
#define PRINT ((void (*)(void *,void *,int,int,u32,const char *,...))0x400f8bd0u)
#define FILL ((void (*)(void *,int,int,int,int,u32))0x400f7fb6u)
#define FRAME ((void (*)(void *,int,int,int,int,u32))0x400f7d9au)
#define FONT ((void *)0x443db210u)
#define PAGE_DOTS ((void (*)(void *,void *,u32,u32,u32))0x4003a1c2u)
#define ENC_DELTA ((int (*)(const void *,u32,u32))0x400f6866u)
#define ENC_PRESSED ((u32 (*)(const void *))0x400f6884u)
#define ENC_INCREMENT ((int (*)(void *,u32,int,u32,u32))0x400f6a96u)
#define ENC_CHOICES 0x443db178u
/* 40029f32(t,s,1): a note trig with the track's trig types (bit 0, the
 * overrides 800h..4000h cleared), as the native trig keys make; 0 removes the
 * trig (and clears its lanes and locks). 40029faa(t,s,1) is NOT a note trig:
 * it overrides every trig type off, which is a trigless lock (yellow, no
 * sound), as the lock editors make. 4002787c: the step plays a note. */
#define TRIG_SET ((void (*)(void *,u32,u32))0x40029f32u)
/* (t,s,mask,on): the track model's step-flag setter that 40029f32 itself
 * calls; UNDO puts back the bits 800h..4000h that a trig on/off clears. */
#define FLAG_SET ((void (*)(void *,u32,u32,u32))0x40029db4u)
#define TRIG_BITS 0x7800u
#define TRIG_PLAYS ((u8 (*)(void *,u32))0x4002787cu)
#define NOTE_SET ((void (*)(void *,u32,u32))0x4002817au)
#define VELOCITY_SET ((void (*)(void *,u32,u32))0x40028362u)
#define APP ((void *(*)(void))0x4016e9c8u)
#define PATTERN ((void *(*)(void *))0x40019000u)
#define SCALE_DEGREES 0x40248b38u
/* the track data (arp-st/chord.h): a flags word per step, then the lanes */
#define STEP_VELOCITY(s) (0x80u+(s))
#define STEP_NOTE(s) (0x2c0u+(s))
#define TRACK_NOTE 0x3c5u
#define INHERIT 255u
enum {GENERATE,MUTATE,UNDO,CHOICES};
static const char *const gen_menu_names[CHOICES]={"GENERATE NEW LINE","MUTATE LINE","UNDO LAST"};
static const char *const gen_labels[GEN_FIELDS]={"DENS","ACCP","SLDP","RNGE","OCTP","MUT"};
static const u8 gen_defaults[GEN_FIELDS]={90,40,30,64,20,32};
struct gen_step {u16 flags;u8 note,velocity,trig;int accent,slide;};
static const struct st_machine_host_api *gen_host DATA=0;
static u8 gen_settings[GEN_TRACKS][GEN_FIELDS] DATA={{0}};
static u32 gen_settings_ready DATA=0;
static struct {
    u32 open,view,track,choice,down,acid;
    void *pattern_track,*pattern_data;
    const char *status;
} gen_menu DATA={0};
static struct {
    void *pattern_track,*pattern_data;u32 length,valid,acid;
    struct gen_step step[ACID_GEN_STEPS],after[ACID_GEN_STEPS];
} gen_undo DATA={0};
/* The shared set kept on the unit: {magic, DENS..RNGE, OCTP MUT}. */
#define PREF_MAGIC 0x41470001u
static u8 gen_saved[GEN_FIELDS] DATA={0};
static u32 gen_dirty DATA=0;
static void prefs(u32 write);
static u32 gen_seed DATA=0x9e3779b9u;
static struct acid_line gen_line DATA;
static struct gen_step gen_before[ACID_GEN_STEPS] DATA;
static u8 gen_enc_state[20*(GEN_FIELDS+1)] DATA={0};
static int gen_enc_rest[GEN_FIELDS] DATA={0};
static u32 gen_enc_view DATA=0,gen_enc_track DATA=0;
static u32 gen_descriptor[ST_TRIG_DESCRIPTOR_WORDS] DATA={0};
static const struct st_trig_title gen_title=ST_TRIG_TITLE("Acid generator");

static u32 word(const void *p,u32 at){return *(const u32 *)((const u8 *)p+at);}
static u32 track_of(const u8 *trig)
{
    void *model=*(void *const *)(trig+0x74);
    return model?VIEW_TRACK(model):0xffffffffu;
}
/* The TRIG view the MainScreen shows, on GEN's page; else 0. */
static u8 *gen_page(void)
{
    u8 *trig=st_trig_current();
    if(!trig || st_trig_owner(trig,word(trig,0x90))!=ST_TRIG_GEN || track_of(trig)>=GEN_TRACKS)return 0;
    return trig;
}
static u8 *settings_of(u32 track)
{
    u32 t,i;
    if(!gen_settings_ready){
        for(t=0;t<GEN_TRACKS;t++)for(i=0;i<GEN_FIELDS;i++)gen_settings[t][i]=gen_saved[i];
        gen_settings_ready=1;
    }
    return gen_settings[track<GEN_TRACKS?track:0];
}
/* ---- the pattern ---- */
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
static const volatile u8 *track_bytes(void){return (const volatile u8 *)gen_menu.pattern_data;}
static void step_read(void *view,u32 s,struct gen_step *out)
{
    out->flags=((const volatile u16 *)gen_menu.pattern_data)[s];
    out->trig=(u8)((out->flags&1u) && TRIG_PLAYS(gen_menu.pattern_track,s)?1u:0u);
    out->note=track_bytes()[STEP_NOTE(s)];out->velocity=track_bytes()[STEP_VELOCITY(s)];
    if(gen_menu.acid){
        out->accent=st_pattern_lock_get(view,s,ACID_ACNT);out->slide=st_pattern_lock_get(view,s,ACID_SLDE);
    }else out->accent=out->slide=-1;
}
/* a trigless lock (a step with locks that plays no note): left alone */
static int kept(const struct gen_step *b){return (b->flags&1u) && !b->trig;}
static int switch_write(void *view,u32 s,u32 id,u32 on)
{
    if(on){st_pattern_lock_set(view,s,id,0x100u);return 0x100;}
    if(st_pattern_lock_get(view,s,id)>=0)st_pattern_lock_clear(view,s,id);
    return -1;
}
static void lock_restore(void *view,u32 s,u32 id,int value)
{
    if(value<0){if(st_pattern_lock_get(view,s,id)>=0)st_pattern_lock_clear(view,s,id);}
    else st_pattern_lock_set(view,s,id,(u32)value);
}
static u32 raw_value(u8 raw){return raw==INHERIT?0xffffffffu:raw;}
static int same(const struct gen_step *a,const struct gen_step *b)
{
    return a->trig==b->trig && (!b->trig || (a->note==b->note && a->velocity==b->velocity &&
        a->accent==b->accent && a->slide==b->slide));
}
/* same, and the trig's 800h..4000h flags too (UNDO) */
static int same_all(const struct gen_step *a,const struct gen_step *b)
{
    return same(a,b) && (!b->trig || (a->flags&TRIG_BITS)==(b->flags&TRIG_BITS));
}
static int step_restore(void *view,u32 s,const struct gen_step *b)
{
    void *t=gen_menu.pattern_track;struct gen_step now;
    step_read(view,s,&now);
    if(now.trig && !b->trig)TRIG_SET(t,s,0);
    if(!now.trig && b->trig)TRIG_SET(t,s,1);
    if(b->trig){
        NOTE_SET(t,s,raw_value(b->note));VELOCITY_SET(t,s,raw_value(b->velocity));
        if(gen_menu.acid){lock_restore(view,s,ACID_ACNT,b->accent);lock_restore(view,s,ACID_SLDE,b->slide);}
        step_read(view,s,&now);
        {
            u32 bit;
            for(bit=0x800u;bit<=0x4000u;bit<<=1)
                if((now.flags^b->flags)&bit)FLAG_SET(t,s,bit,(b->flags&bit)?1u:0u);
        }
    }
    step_read(view,s,&now);
    return same_all(&now,b);
}
static const char *line_write(void *view,const struct acid_line *line,const struct gen_step *before)
{
    void *t=gen_menu.pattern_track;u32 s,i;struct gen_step want,now;
    for(s=0;s<line->length;s++){
        if(kept(&before[s]))continue;
        want=before[s];want.trig=line->trig[s];
        if(!line->trig[s]){if(before[s].trig)TRIG_SET(t,s,0);}
        else {
            if(!before[s].trig)TRIG_SET(t,s,1);
            NOTE_SET(t,s,line->note[s]);want.note=line->note[s];
            if(gen_menu.acid){
                want.accent=switch_write(view,s,ACID_ACNT,line->accent[s]);
                want.slide=switch_write(view,s,ACID_SLDE,line->slide[s]);
                want.velocity=track_bytes()[STEP_VELOCITY(s)];
            }else{
                want.velocity=line->accent[s]?ACCENT_VELOCITY:INHERIT;
                VELOCITY_SET(t,s,raw_value(want.velocity));
            }
        }
        step_read(view,s,&now);
        if(!same(&now,&want)){
            int restored=1;
            for(i=0;i<=s;i++)if(!kept(&before[i]) && !step_restore(view,i,&before[i]))restored=0;
            return restored?"COULD NOT APPLY":"CHECK THE PATTERN";
        }
    }
    return 0;
}
static void line_read(struct acid_line *line,const struct gen_step *b,u32 length)
{
    u32 s,track_note=track_bytes()[TRACK_NOTE];
    line->length=length;
    for(s=0;s<length;s++){
        line->trig[s]=b[s].trig;
        line->note[s]=(u8)(b[s].note==INHERIT?track_note:b[s].note);
        if(gen_menu.acid){
            line->accent[s]=(u8)(b[s].accent>=0 && b[s].accent>>8);
            line->slide[s]=(u8)(b[s].slide>=0 && b[s].slide>>8);
        }else{
            line->accent[s]=(u8)(b[s].velocity!=INHERIT && b[s].velocity>=120u);
            line->slide[s]=0;
        }
    }
    acid_gen_normalize(line);
}
/* Run one choice on the menu's view and track; the status names the result. */
static void apply(u8 *view,u32 choice)
{
    struct acid_gen_params p;struct acid_gen_scale scale;struct acid_line *line=&gen_line;
    const u8 *v=settings_of(gen_menu.track);u32 length,s,n=0;int track_note;const char *error;
    length=st_pattern_track_length(gen_menu.pattern_track);
    if(!length || length>ACID_GEN_STEPS){gen_menu.status="INVALID TRACK";return;}
    if(choice==UNDO){
        if(!gen_undo.valid || gen_undo.pattern_track!=gen_menu.pattern_track ||
           gen_undo.pattern_data!=gen_menu.pattern_data || gen_undo.length!=length ||
           gen_undo.acid!=gen_menu.acid){gen_menu.status="NOTHING TO UNDO";return;}
        /* 0.2.0: only over the very line the generator wrote. Another project,
         * pattern or edit at the same address shows as a changed step. */
        for(s=0;s<length;s++){
            struct gen_step now;
            if(kept(&gen_undo.step[s]))continue;
            step_read(view,s,&now);
            if(!same_all(&now,&gen_undo.after[s])){gen_undo.valid=0;gen_menu.status="PATTERN CHANGED, NO UNDO";return;}
        }
        for(s=0;s<length;s++)if(!kept(&gen_undo.step[s]) && !step_restore(view,s,&gen_undo.step[s]))n++;
        gen_undo.valid=0;gen_menu.status=n?"CHECK THE PATTERN":"LINE RESTORED";return;
    }
    p.density=v[0];p.accent=v[1];p.slide=gen_menu.acid?v[2]:0;p.range=v[3];p.octave=v[4];p.mutate=v[5];
    pattern_scale(&scale);
    track_note=track_bytes()[TRACK_NOTE];
    for(s=0;s<length;s++)step_read(view,s,&gen_before[s]);
    if(choice==MUTATE){
        line_read(line,gen_before,length);
        acid_gen_mutate(line,track_note,&scale,&p,&gen_seed);
    }else acid_gen_generate(line,length,track_note,&scale,&p,&gen_seed);
    if(line->length!=length){gen_menu.status="INVALID TRACK";return;}
    error=line_write(view,line,gen_before);
    if(error){gen_menu.status=error;return;}
    gen_undo.pattern_track=gen_menu.pattern_track;gen_undo.pattern_data=gen_menu.pattern_data;
    gen_undo.length=length;gen_undo.acid=gen_menu.acid;
    for(s=0;s<length;s++){gen_undo.step[s]=gen_before[s];step_read(view,s,&gen_undo.after[s]);}
    gen_undo.valid=1;
    gen_menu.status=choice==MUTATE?"LINE MUTATED":"NEW LINE";
}
/* Bind the menu to this view's track; 0 when it cannot be used now
 * (trigs held, recording, no pattern track). */
static int bind(u8 *view)
{
    void *track;
    if((u8)VIEW_TRIG(*(void **)(view+0x6c)) || (u8)VIEW_RECORD(*(void **)(view+0x6c)))return 0;
    track=st_pattern_active_track(*(void **)(view+0x68));
    if(!track || !st_pattern_track_data(track))return 0;
    gen_menu.view=(u32)view;gen_menu.track=track_of(view);
    gen_menu.pattern_track=track;gen_menu.pattern_data=st_pattern_track_data(track);
    gen_menu.acid=VIEW_TYPE(view)==ACID_TYPE;gen_menu.status=0;
    gen_seed^=CLOCK();if(!gen_seed)gen_seed=0x9e3779b9u;
    return 1;
}
static int bound(u8 *view)
{
    void *track;
    if(!gen_menu.open || gen_menu.view!=(u32)view || track_of(view)!=gen_menu.track)return 0;
    track=st_pattern_active_track(*(void **)(view+0x68));
    return track==gen_menu.pattern_track && st_pattern_track_data(track)==gen_menu.pattern_data;
}
static void run(u8 *view,u32 choice)
{
    apply(view,choice);
    if(gen_menu.status)VIEW_NOTIFY(*(void **)(view+0x6c),"%s",gen_menu.status);
    VIEW_INVALIDATE(view);
}
/* ---- keys (global, before the native and the views) ---- */
static int gen_key(void *app,const void *event)
{
    u32 key=word(event,12),flags=word(event,16),bit;u8 *view;
    (void)app;
    bit=key>=KEY_REC && key<=KEY_DOWN?1u<<(key-KEY_REC):0;
    /* a release whose press was taken here */
    if(!(flags&1u)){if(bit && (gen_menu.down&bit)){gen_menu.down&=~bit;return 1;}return 0;}
    view=gen_page();
    if(!view){if(gen_menu.open){gen_menu.open=0;}return 0;}
    if(gen_menu.open && !bound(view)){gen_menu.open=0;VIEW_INVALIDATE(view);}
    if(!bit)return 0;
    /* FUNC + YES/NO (save, reload) stay native. */
    if((flags&2u) || KEY_HELD(1)){
        if(gen_menu.open){gen_menu.open=0;VIEW_INVALIDATE(view);}
        return 0;
    }
    /* TRIG + REC/PLAY/STOP (copy, clear, paste) and TRIG + YES (randomize)
     * would act on page 3's native data beneath this page: TRIG + YES
     * generates a line instead, the rest do nothing here. */
    if(KEY_HELD(KEY_TRIG)){
        if(key<=KEY_STOP || key==KEY_YES){
            gen_menu.down|=bit;
            if(key==KEY_YES && !(flags&8u) && bind(view)){gen_menu.open=0;run(view,GENERATE);}
            return 1;
        }
        return 0;
    }
    if(!gen_menu.open){
        if(key!=KEY_YES || (flags&8u) || !bind(view))return 0;
        gen_menu.open=1;gen_menu.down|=bit;VIEW_INVALIDATE(view);return 1;
    }
    if(key<KEY_YES)return 0;
    gen_menu.down|=bit;
    if(key==KEY_UP || key==KEY_DOWN){
        if(key==KEY_UP && gen_menu.choice)gen_menu.choice--;
        if(key==KEY_DOWN && gen_menu.choice+1u<CHOICES)gen_menu.choice++;
        VIEW_INVALIDATE(view);return 1;
    }
    if(flags&8u)return 1;
    gen_menu.open=0;
    if(key==KEY_YES)run(view,gen_menu.choice);
    else VIEW_INVALIDATE(view);
    return 1;
}
/* ---- encoders: A..F edit the settings, G and H nothing, LEV native ---- */
static void enc_reset(void)
{
    u32 i;
    for(i=0;i<sizeof(gen_enc_state);i++)gen_enc_state[i]=0;
    for(i=0;i<GEN_FIELDS;i++)gen_enc_rest[i]=0;
}
static int enc_steps(u32 field,const void *event)
{
    int delta,steps;u32 pressed;
    delta=ENC_DELTA(event,1,8);pressed=ENC_PRESSED(event);
    delta=ENC_INCREMENT(gen_enc_state,field,delta,ENC_CHOICES,pressed&255u);
    if(!delta)return 0;
    if((delta<0)!=(gen_enc_rest[field]<0))gen_enc_rest[field]=0;
    gen_enc_rest[field]+=delta;steps=gen_enc_rest[field]/256;
    gen_enc_rest[field]-=steps*256;return steps;
}
static int gen_encoder(void *app,const void *event)
{
    u32 knob=word(event,12),track;u8 *view,*v;int steps,n;
    (void)app;
    if(knob==9 || !(view=gen_page()))return 0;
    if(gen_menu.open)return 1;
    if(knob<1 || knob>GEN_FIELDS)return 1;
    track=track_of(view);
    if(gen_enc_view!=(u32)view || gen_enc_track!=track){enc_reset();gen_enc_view=(u32)view;gen_enc_track=track;}
    if(!(steps=enc_steps(knob-1,event)))return 1;
    v=settings_of(track);n=(int)v[knob-1]+steps;
    if(n<0)n=0;if(n>127)n=127;
    if(v[knob-1]!=(u8)n){
        u32 i;v[knob-1]=(u8)n;VIEW_INVALIDATE(view);
        for(i=0;i<GEN_FIELDS;i++)gen_saved[i]=v[i];
        gen_dirty=1;
    }
    return 1;
}
/* ---- drawing, after the TRIG view (as ARP's page) ---- */
static void menu_draw(void *ctx)
{
    void *font=FONT_OF(FONT);u32 i;int y;
    FILL(ctx,20,2,127,53,0);FRAME(ctx,20,2,127,53,1);
    TEXT(ctx,font,25,44,92,"ACID GENERATOR");
    FILL(ctx,24,41,123,41,1);
    for(i=0;i<CHOICES;i++){
        y=33-9*(int)i;
        TEXT(ctx,font,25,y,93,gen_menu_names[i]);
        if(i==gen_menu.choice)FILL(ctx,23,y-1,124,y+6,0xffffffffu);
    }
    TEXT(ctx,font,25,6,93,"YES APPLY   NO EXIT");
}
static void gen_draw(void *raw,void *bmp,u32 phase)
{
    u8 *trig=raw;const u8 *v;u32 index,i,value,acid;int x;
    (void)phase;
    if(!trig || word(trig,0)!=ST_TRIG_VIEW || word(trig,0x88)!=0x13u)return;
    index=word(trig,0x90);
    if(st_trig_owner(trig,index)!=ST_TRIG_GEN || track_of(trig)>=GEN_TRACKS)return;
    FILL(bmp,20,0,127,53,0);
    if(gen_menu.open && bound(trig))menu_draw(bmp);
    else{
        v=settings_of(track_of(trig));acid=VIEW_TYPE(trig)==ACID_TYPE;
        for(i=0;i<GEN_FIELDS;i++){
            x=23+26*(int)(i&3u);
            PRINT(bmp,FONT,x,i<4?44:20,0,"%s",gen_labels[i]);
            value=v[i];if(i==3)value=(value*24u+63u)/127u;
            if(i==2 && !acid)PRINT(bmp,FONT,x,i<4?34:10,0,"%s","--");
            else PRINT(bmp,FONT,x,i<4?34:10,0,i==3?"%dST":"%d",(int)value);
        }
        PRINT(bmp,FONT,75,20,0,"%s","YES:");
        PRINT(bmp,FONT,75,10,0,"%s","LINE MENU");
    }
    ((void (*)(void *,void *,u32))(*(u32 **)trig)[0xb8/4])(trig,bmp,0);
    PAGE_DOTS(trig,bmp,st_trig_count(trig),index,7);
}
/* ---- the page itself ---- */
static void page_sync(u8 *trig)
{
    if(word(trig,0)!=ST_TRIG_VIEW || word(trig,0x88)!=0x13u || !word(trig,0x7c))return;
    st_trig_set(trig,ST_TRIG_GEN,1);
    if(st_trig_has_gen(trig))st_trig_name_first(trig);
}
static int page_layout(const u32 *a,u32 *result)
{
    u8 *trig;const u32 *page3;
    if(!a || a[0]!=ST_TRIG_ADDED_ID || !(trig=st_trig_current()) ||
       st_trig_owner(trig,word(trig,0x90))!=ST_TRIG_GEN)return 0;
    page3=(const u32 *)gen_host->native_original(ST_NATIVE_PAGE_LAYOUT,a);
    if(!page3)return 0;
    *result=(u32)st_trig_descriptor(gen_descriptor,page3,&gen_title,0);return 1;
}
static int gen_native(u32 op,const u32 *a,u32 *result)
{
    if(op==ST_NATIVE_PAGE_SYNC){if(a && a[0])page_sync((u8 *)a[0]);return 0;}
    if(op==ST_NATIVE_PAGE_LAYOUT)return page_layout(a,result);
    return 0;
}
static void gen_tick(void *ui)
{
    u8 *trig=st_trig_current();
    (void)ui;
    if(trig)page_sync(trig);
    if(gen_menu.open && (!(trig=gen_page()) || !bound(trig))){
        gen_menu.open=0;if(trig)VIEW_INVALIDATE(trig);
    }
    if(gen_dirty && !gen_page()){gen_dirty=0;prefs(1);}
}
/* The shared set on the unit (host API 20, task only). A record that is
 * missing, short or out of range leaves the defaults; one write per visit
 * of the page, and a failed write is not retried until the next change. */
static void prefs(u32 write)
{
    u32 w[3],i;
    if(!gen_host || gen_host->version<20 || !gen_host->persistence || !gen_host->persistence->preferences)return;
    if(write){
        w[0]=PREF_MAGIC;
        w[1]=(u32)gen_saved[0]<<24|(u32)gen_saved[1]<<16|(u32)gen_saved[2]<<8|gen_saved[3];
        w[2]=(u32)gen_saved[4]<<8|gen_saved[5];
        gen_host->persistence->preferences(ST_PREF_ACID_GEN,w,3,1);
        return;
    }
    if(gen_host->persistence->preferences(ST_PREF_ACID_GEN,w,3,0)!=1 || w[0]!=PREF_MAGIC || (w[2]>>16))return;
    {
        u8 v[GEN_FIELDS]={(u8)(w[1]>>24),(u8)(w[1]>>16),(u8)(w[1]>>8),(u8)w[1],(u8)(w[2]>>8),(u8)w[2]};
        for(i=0;i<GEN_FIELDS;i++)if(v[i]>127)return;
        for(i=0;i<GEN_FIELDS;i++)gen_saved[i]=v[i];
    }
}
static int gen_init(const struct st_smz_api *a)
{
    if(!a || a->version<3 || !a->ui || !a->ui->host || a->ui->host->version<10 ||
       !a->ui->host->native_interest || !a->ui->host->native_page_view || !a->ui->host->native_original)return 1;
    gen_host=a->ui->host;
    {u32 i;for(i=0;i<GEN_FIELDS;i++)gen_saved[i]=gen_defaults[i];}
    gen_dirty=0;gen_settings_ready=0;prefs(0);settings_of(0);gen_menu.open=0;gen_menu.down=0;gen_undo.valid=0;enc_reset();
    gen_host->native_interest((void (*)(void))gen_native,(1u<<ST_NATIVE_PAGE_SYNC)|(1u<<ST_NATIVE_PAGE_LAYOUT));
    gen_host->native_page_view((void (*)(void))gen_native,ST_TRIG_VIEW);
    st_trig_gen_bank=1;
    return 0;
}
static const struct st_smz_subscription gen_events[]={
    {ST_EV_KEY,(void (*)(void))gen_key},
    {ST_EV_ENC,(void (*)(void))gen_encoder},
    {ST_EV_DRAW|ST_EV_VIEW,(void (*)(void))gen_draw},
    {ST_EV_TICK,(void (*)(void))gen_tick},
    {ST_EV_NATIVE,(void (*)(void))gen_native}};
const struct st_smz_module acid_gen_module={"ACID GEN",gen_init,gen_events,5};
