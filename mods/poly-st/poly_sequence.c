/* Native sequencer binding prototype; storage is supplied by the laboratory.
 * Configuration is published only under the existing sequencer exclusion. */
typedef unsigned int u32;
typedef unsigned char u8;
struct pending {u32 event,sequence,step,generation;};
struct config {u32 generation,sequence;u8 states[12],owners[12];struct pending pending[13];};
extern volatile struct config poly_seq_config;
extern void native_event_free(u32 *);
extern u32 poly_prepare(const u32 *,const volatile u8 *,const volatile u8 *,u32,u32,u32 **);
/* 1.11.3: the 128-step tracks (seq128-st) play a track's other half from
 * another image of the same pattern, handed to the trig with step & 63; the
 * module answers whether an image is one of track t's halves of the pattern.
 * Weak: without the module it is 0 and only the pattern itself counts. The
 * step lanes come from the image the trig was prepared from, the track's
 * settings (the defaults, scale, delay) from the pattern. */
extern u32 seq128_half_image(u32,u32,u32) __attribute__((weak));
static u32 poly_seq_same(u32 track,u32 image)
{
    u32 pattern=poly_seq_config.sequence;
    if(image==pattern)return 1;
    return seq128_half_image && pattern && seq128_half_image(track,image,pattern);
}
extern u32 poly_submit(u32 **,u32,u32,u32);
extern u32 poly_resolve(const volatile u8 *,volatile u8 *);
extern void native_cancel_track(u32 *,u32);
extern void native_release_track(u32,u32);
extern u32 poly_sync(void);
extern void native_publish_sound(const volatile u8 *,u32);

/* First step after STOP/pattern load. 4008c0b0 prepares one static
 * event per track at 444e2438+t*50h (time 444e2848+t*4); the native start
 * routines 4008b1ac/4008b008 copy and enqueue those directly, bypassing the
 * 4008cfc4 chord expansion. SLAVE statics are filled from their master. */
/* Keep fixed firmware addresses separate from relocatable bank symbols when
 * GCC strength-reduces the loops. The barrier emits no instruction; it stops
 * a RAM-address difference becoming an invalid bank-relative relocation. */
static __inline__ u32 poly_native_address(u32 address)
{
#ifdef __mcoldfire__
    __asm__("":"+d"(address));
#endif
    return address;
}
#define PREP_EVENT(t) ((volatile u32 *)(poly_native_address(0x444e3438u)+(t)*0x50u))
#define PREP_TIME(t) (*(volatile s32 *)(poly_native_address(0x444e3848u)+(t)*4u))
static u8 prep_step[12] DATA={0};
static u32 prep_generation[12] DATA={0};

/* Interval lane of one chord voice: step value (lanes, the image of the
 * step's half), default when inherited (sequence, the pattern). */
static s32 poly_chord_note(const volatile u8 *lanes,const volatile u8 *sequence,u32 track,u32 step,u32 voice,u32 root)
{
    u32 raw=255;
    s32 note;
    if(poly_unison_code(track))return root<=(track<8?127u:84u)?(s32)root:-1;
    if(step<64)raw=lanes[track*0x499u+0x2c0u+voice*0x40u+step];
    if(raw==255)raw=sequence[track*0x499u+0x3c5u+voice];
    if(root>127)return -1;
    if(raw==64 || raw>127)return -1;
    note=(s32)root+(s32)raw-64;
    return note>=0 && note<=(track<8?127:84)?note:-1;
}

/* Delay the native start adds when a track starts inside its own step. */
/* Native signed bytes, widened without MVS (not in the audited forms). */
static s32 signed_byte(u32 value)
{
    return (s32)(signed char)value;
}

static s32 prep_delay(const volatile u8 *sequence,u32 track)
{
    s32 rem=signed_byte(*(volatile u8 *)(0x43bd84fcu+track)),speed,scale;
    if(rem<1)return 0;
    scale=signed_byte(sequence[0x2137au]);
    if(sequence[0x21379u]==1)scale=signed_byte(sequence[track*0x499u+0x3ccu]);
    speed=*(volatile s32 *)(0x401dac58u+(u32)(scale*4));
    return (speed-rem)*900000;
}

/* Flat statics are four-byte aligned and 80 bytes apart. The helper changes
 * no native event ownership/refcounts; it copies exactly those twenty words. */
#ifdef __mcoldfire__
extern void poly_copy_static_event(volatile u32 *,const volatile u32 *);
_Static_assert(0x444e3438u%4u==0 && 0x50u%4u==0,"POLY static event alignment");
#endif
/* Copy the prepared master trig to one SLAVE static, same start instant. */
static u32 prep_fill(const volatile u8 *lanes,u32 master,u32 voice,s32 time)
{
    volatile u32 *source=PREP_EVENT(master),*target=PREP_EVENT(master+voice);
    const volatile u8 *sequence=(const volatile u8 *)poly_seq_config.sequence;
    s32 note;
    target[1]=0;
    if(!source[1] || source[2]!=master)return 0;
    note=poly_chord_note(lanes,sequence,master,prep_step[master],voice,source[6]);
    if(note<0)return 0;
    time+=prep_delay(sequence,master)-prep_delay(sequence,master+voice);
    if(time<0)return 0;
#ifdef __mcoldfire__
    poly_copy_static_event(target,source);
#else
    {u32 i;for(i=0;i<20;i++)target[i]=source[i];}
#endif
    poly_voice_target(target,master,voice);target[6]=(u32)note;
    PREP_TIME(master+voice)=time;
    return 1;
}

/* The first step plays its chord on voices 0.. as prepared; the voices it
 * takes become the newest, so the next sequencer note rotates past them. */
static void prep_fill_group(const volatile u8 *lanes,u32 master,s32 time)
{
    u32 voice,played=0;
    volatile u32 *source=PREP_EVENT(master);
    if(source[1] && source[2]==master)played=1;
    for(voice=1;voice+1u<poly_seq_config.states[master];voice++)
        if(prep_fill(lanes,master,voice,time))played|=1u<<voice;
    poly_seq_started(master,played);
}

/* Native per-track preparation, as 4008c0b0 does for one audio track. */
static void prep_rebuild(const volatile u8 *sequence,u32 track)
{
    u32 kit=*(volatile u32 *)0x43bd843cu,step;
    u32 midi_bit;
    s32 time=0;
    volatile u32 *event=PREP_EVENT(track);
    if(!kit || *(volatile u32 *)(0x43bd83c8u+track*4u)==1)return;
    midi_bit=(*(volatile u16 *)(kit+0x1550u)>>track)&1u;
    if(midi_bit)return;
    if(poly_seq_config.owners[track]<track)return;
    step=(u32)signed_byte(*(volatile u8 *)(0x43bd84efu+track));
    event[17]=*(volatile u32 *)(0x444e4884u+track*4u);
    if(stock_trig(track,sequence,kit,step,(u32 *)event,(u32 *)&time))PREP_TIME(track)=time;
    else event[1]=0;
    if(PREP_TIME(track)<0)event[1]=0;
    prep_step[track]=(u8)step;
    prep_generation[track]=poly_seq_config.generation;
    if(poly_seq_config.states[track]>=3)prep_fill_group(sequence,track,PREP_TIME(track));
}

/* Published together with owners under the native IRQ exclusion. */
volatile u8 poly_has_groups DATA=0;
volatile u8 poly_analog_active DATA=0;
u32 poly_publish_end DATA=1;
u32 poly_publish_first DATA=1;
static u32 poly_relation_tracks DATA=0,poly_relation_offsets DATA=0;
static u8 poly_analog_type[2] DATA={0,0};

extern void poly_native_interest(void);
u32 poly_commit(u32 sequence,const volatile u8 *states)
{
    u8 owners[12],old_roots[12],new_roots[12],affected[12];
    u32 i,changed=0,on,analog_setup=0;
    u32 old;
    volatile u32 *bucket;
    u32 *event;
    if(!poly_resolve(states,owners))return 0;
    if(sequence!=poly_seq_config.sequence)changed=1;
    for(i=0;i<12;i++) {
        old_roots[i]=0;new_roots[i]=0;
        if(states[i]!=poly_seq_config.states[i] || (i<POLY_MODE_TRACKS &&
           (poly_modes[i]!=poly_next_modes[i] || poly_unison[i]!=poly_next_unison[i])))changed=1;
    }
    if(!changed)return 1;
    for(i=0;i<12;i++) {
        old=poly_seq_config.owners[i];
        if(old>i)return 0; /* Caller must initialize an identity map. */
        on=0;
        if(states[i]>=3)on=1;
        if(poly_seq_config.states[i]>=3)on=1;
        if((sequence!=poly_seq_config.sequence && (on || old!=i || owners[i]!=i)) || old!=owners[i] ||
           (on && (states[i]!=poly_seq_config.states[i] || (i<POLY_MODE_TRACKS &&
             (poly_modes[i]!=poly_next_modes[i] || poly_unison[i]!=poly_next_unison[i]))))) {
            old_roots[old]=1;new_roots[owners[i]]=1;
        }
    }
    for(i=0;i<12;i++) {
        affected[i]=0;
        if(!old_roots[poly_seq_config.owners[i]] && !new_roots[owners[i]])continue;
        affected[i]=1;
        bucket=*(volatile u32 **)0x444df434u;
        while(bucket) {
            event=(u32 *)bucket[2];
            while(event) {native_cancel_track(event,i);event=(u32 *)event[19];}
            bucket=(volatile u32 *)bucket[4];
        }
        /* Same release request as a native machine change. The next MAIN
         * render consumes these countdowns, preserving its gate semantics. */
        native_release_track(i,0x7fffu);
        /* Non-destructive setup, digital and analog alike: a new voice
         * publishes its master's Sound; a removed voice (shrink, disable, MIDI
         * suspension) publishes its own saved Sound again. A MOD-only change
         * publishes nothing. Analog new voices publish below. */
        if(owners[i]<i) {
            if(owners[i]!=poly_seq_config.owners[i] || sequence!=poly_seq_config.sequence) {
                if(i<8)poly_copy_group(i,owners[i]);
                else analog_setup|=1u<<i;
            }
        }else if(poly_seq_config.owners[i]<i) {
            u32 kit=*(volatile u32 *)0x43bd843cu;
            if(kit)native_publish_sound((const volatile u8 *)(kit+0x2au+i*0x123u),i);
        }
    }
    for(i=0;i<12;i++)poly_seq_config.states[i]=states[i];
    for(i=0;i<12;i++)poly_seq_config.owners[i]=owners[i];
    for(i=0;i<POLY_MODE_TRACKS;i++) {
        poly_modes[i]=poly_next_modes[i];poly_unison[i]=poly_next_unison[i];
    }
    poly_play_maps(poly_seq_config.owners);
    poly_has_groups=0;poly_analog_active=0;poly_publish_end=1;
    poly_relation_tracks=0;poly_relation_offsets=0;
    for(i=1;i<12;i++)if(owners[i]<i) {
        if(!poly_has_groups)poly_publish_first=i;
        poly_has_groups=1;poly_publish_end=i+1;
        poly_relation_tracks|=(1u<<(16+i))|(1u<<i)|(1u<<owners[i]);
        poly_relation_offsets|=(i-owners[i])<<(2*i);
        if(i>=8)poly_analog_active=1;
    }
    /* Analog TYPE is native, so publish its master's Sound at group apply. */
    for(i=8;i<12;i++)if(analog_setup>>i&1u) {
        u32 kit=*(volatile u32 *)0x43bd843cu;
        if(kit)native_publish_sound((const volatile u8 *)(kit+0x2au+owners[i]*0x123u),i);
        poly_analog_type[owners[i]-8]=*(volatile u8 *)(0x80002f50u+owners[i]);
    }
    poly_publish_voice_groups();
    poly_native_interest();
    poly_seq_config.sequence=sequence;
    poly_seq_config.generation++;
    if(!poly_seq_config.generation)poly_seq_config.generation=1;
    poly_live_reset(affected);
    /* A group edited while stopped must not start from statics prepared
     * under the previous topology. Only the same sequence is rebuilt: a new
     * pattern is prepared by its own native 4008c0b0 pass. */
    if(sequence==*(volatile u32 *)0x43bd8430u) {
        for(i=0;i<12;i++)
            if(affected[i] && owners[i]<i && *(volatile u32 *)(0x43bd83c8u+i*4u)!=1)PREP_EVENT(i)[1]=0;
        for(i=0;i<12;i++)
            if(affected[i] && owners[i]==i)prep_rebuild((const volatile u8 *)sequence,i);
    }
    return 1;
}

static u32 *poly_trig_synced(u32 track,const volatile u8 *seq,u32 kit,u32 step,u32 *event,u32 *time)
{
    u32 generation,i;
    u32 *result;
    generation=poly_seq_config.generation;
    if(track<13)poly_seq_config.pending[track].event=0;
    if(track<12 && poly_seq_same(track,(u32)seq) && poly_seq_config.owners[track]<track) {
        u32 master=poly_seq_config.owners[track];
        /* Static first-step preparation of a SLAVE: take the master's. */
        if(event==(u32 *)PREP_EVENT(track) && time && prep_generation[master]==generation &&
           prep_fill(seq,master,track-master,PREP_TIME(master))) {
            *time=(u32)PREP_TIME(track);
            return event;
        }
        if(event)event[1]=0;
        return (u32 *)0;
    }
    result=stock_trig(track,seq,kit,step,event,time);
    if(track<12 && event==(u32 *)PREP_EVENT(track) && poly_seq_same(track,(u32)seq) &&
       generation==poly_seq_config.generation && poly_seq_config.states[track]>=3) {
        /* Master preparation: 4008c0b0 has not yet published its time. */
        prep_step[track]=(u8)step;
        prep_generation[track]=generation;
        if(result && time)prep_fill_group(seq,track,(s32)*time);
        else {
            for(i=1;i+1u<poly_seq_config.states[track];i++)PREP_EVENT(track+i)[1]=0;
            poly_seq_started(track,0);
        }
    }
    if(!result)return result;
    if(track>=12)return result;
    if(!poly_seq_same(track,(u32)seq))return result;
    if(generation!=poly_seq_config.generation)return result;
    if(poly_seq_config.states[track]<3)return result;
    poly_seq_config.pending[track].sequence=(u32)seq;
    poly_seq_config.pending[track].step=step;
    poly_seq_config.pending[track].generation=generation;
    poly_seq_config.pending[track].event=(u32)result;
    return result;
}

u32 *poly_trig(u32 track,const volatile u8 *seq,u32 kit,u32 step,u32 *event,u32 *time)
{
    poly_sync();
    return poly_trig_synced(track,seq,kit,step,event,time);
}

/* Bound specifically to the main sequencer's enqueue call at 4008cfc4.
 * Other enqueue callers retain the original function and ABI unchanged. */
u32 poly_sequence_enqueue(u32 *event,u32 time)
{
    u32 track=event[2],count,i,routes,voices,note,length;
    u32 *batch[4];
    volatile struct pending *pending;
    if(track>=12)return stock_enqueue(event,time);
    pending=&poly_seq_config.pending[track];
    if(pending->event!=(u32)event)return stock_enqueue(event,time);
    pending->event=0;
    if(pending->generation!=poly_seq_config.generation || !poly_seq_same(track,pending->sequence)) {
        if(!event[0])native_event_free(event);
        return 0;
    }
    voices=poly_seq_config.states[track]-1u;
    note=(event[9]&0x10201u)==0x10201u;
    length=event[12];
    count=poly_prepare(event,(const volatile u8 *)pending->sequence,
        (const volatile u8 *)poly_seq_config.sequence,pending->step,voices,batch);
    if(!count) {
        /* Pool pressure leaves only the source. Route that note as well so
         * the fallback cannot write over a voice held by the keyboard. */
        u32 routed=note && event[3]==1 && !event[11] && event[6]<=(track<8?127u:84u);
        batch[0]=event;
        if((!routed || poly_seq_voices(batch,1,track,voices,event,&routes)) && poly_submit(batch,1,time,0)) {
            if(routed)poly_seq_committed(track,1,routes,length);
            return 1;
        }
        if(!event[0])native_event_free(event);
        return 0;
    }
    /* Trigless lock trigs stay on the last voice or on every chord voice. */
    i=poly_seq_voices(batch,count,track,voices,event,&routes);
    while(count>i)native_event_free(batch[--count]);
    if(count && poly_submit(batch,count,time,0)) {
        if(note)poly_seq_committed(track,count,routes,length);
        if(!event[0])native_event_free(event);
        return 1;
    }
    for(i=0;i<count;i++)native_event_free(batch[i]);
    if(!event[0])native_event_free(event);
    return 0;
}
