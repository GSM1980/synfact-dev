/* Production digital POLY on a 32-bit host with explicit native doubles.
 * No target firmware function, MIDI port or CPU emulator is executed.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <syntakt/host.h>
typedef unsigned int T;typedef unsigned char B;
static T poly_test_origin;
static void *poly_test_function(T);
#define POLY_HOST_TEST 1
#define POLY_CALL(address,type) ((type)poly_test_function(address))
#include "../mods/poly-st/main.c"

void st_page_clipboard_register(unsigned int page,const struct st_page_clipboard *codec)
{assert(page==ST_CLIPBOARD_POLY && codec->words==8 && codec->capture && codec->apply);}

#define SEQ ((B *)0x44000000u)
#define KIT ((B *)0x43000000u)
#define PATTERN ((B *)0x45000000u)
static T events[128][20],used[128],queue[256][20],queued,releases,publishes,cancelled;
static T fail_after,allocations,refcount=1,trig_calls,model_notifies,draws,immediate_calls;
static T policy[13],increments[7],native_layout[11],tracked=0;
static T rec_step,rec_track,trig_length,trig_flags=0x10201u;  /* +24h of a note trig */
static B rec_model[0x500];
static B view[512],model[64],header[256];
static char labels[512];

T *native_event_alloc(void)
{
    T i;allocations++;
    if(fail_after && allocations>=fail_after)return 0;
    for(i=0;i<128;i++)if(!used[i]){used[i]=1;memset(events[i],0,80);return events[i];}
    return 0;
}
void native_event_copy(T *d,const T *s)
{memcpy(d,s,80);if(!s[0] && s[17])(*(T *)s[17])++;}
void native_event_free(T *e)
{
    T i=(T)(e-events[0])/20;
    assert(i<128 && used[i]);used[i]=0;
    if(e[17]){assert(*(T *)e[17]);(*(T *)e[17])--;}
}
static void sink(T *e)
{assert(queued<256);memcpy(queue[queued++],e,80);if(!e[0])native_event_free(e);}
void native_enqueue(T *e,T time){(void)time;sink(e);}
void native_immediate(T *e){immediate_calls++;if(!poly_preview_locked(e))sink(e);}
void native_cancel_track(T *e,T t){(void)e;(void)t;cancelled++;}
void native_release_track(T t,T n){assert(t<12 && n==0x7fff);releases++;}
void native_publish_sound(const volatile B *s,T t)
{T i,owner=poly_seq_config.owners[t];assert(t<12 && s>=KIT+0x2a && s<KIT+0x2a+12*0x123);publishes++;
 for(i=0;i<0x8e;i++)((B *)0x800021ccu)[t*0x8eu+i]=s[i];
 if(t>=8 && owner<t && s==KIT+0x2a+owner*0x123)
     *(B *)(0x80002f50u+t)=*(B *)(0x80002f50u+owner);
 else *(B *)(0x80002f50u+t)=s[0xa2];}
static T projections;
void poly_fast_publish(B *w,const volatile B *o){projections++;poly_publish(w,o);}
void poly_fast_publish_span(B *w,const volatile B *o,T span)
{T t;for(t=1;t<12;t++)if(o[t]<t)assert(t>=(span>>8) && t<(span&255));
 poly_fast_publish(w,o);}
void poly_fast_publish_one(B *w,const volatile B *o,T span)
{assert((span&255)==(span>>8)+1);poly_fast_publish_span(w,o,span);}
void poly_native_shared(void){}void poly_mod_shared(T working){(void)working;}
void poly_native_all(void){}void poly_mod_all(void){}

static T original(T op,const T *a)
{
    T *e,i;B *d;
    switch(op){
    case ST_NATIVE_TRIG:
        trig_calls++;e=(T *)a[4];if(!e)return 0;
        for(i=0;i<20;i++)e[i]=0;
        e[0]=1;e[1]=1;e[2]=a[0];e[3]=1;e[6]=SEQ[a[0]*0x499+0x3c5];e[9]=trig_flags;e[12]=trig_length;e[18]=a[0];
        if(a[5])*(T *)a[5]=1000;return (T)e;
    case ST_NATIVE_ENQUEUE:native_enqueue((T *)a[0],a[1]);return 1;
    case ST_NATIVE_HEADER_LOAD:memcpy((void *)a[0],(void *)a[1],256);return 1;
    case ST_NATIVE_HEADER_RESET:d=(B *)a[0];if(!a[1])memset(d,0,256);return 0;
    case ST_NATIVE_PAGE_LAYOUT:return (T)native_layout;
    default:assert(0);return 0;
    }
}
static T track_mock(T m){assert(m==(T)model);return tracked;}
static T pattern_mock(T app){assert(app==0x1234u);return (T)PATTERN;}
static B *header_mock(void *m){assert(m==PATTERN+0x2c);return header;}
static void notify_mock(void *m,T zero){assert(m==PATTERN+0x2c && !zero);model_notifies++;}
static void *new_mock(T bytes){return malloc(bytes);}
static void delete_mock(void *p){free(p);}
static T event_check(void *e,T mask){(void)e;assert(mask==0xfffffffdu);return 1;}
static T position_mock(T *e){return e[1];}
static T policy_mock(T id){assert(id==0x13u);return (T)policy;}
static int delta_mock(T *e,T a,T b)
{if(e[1]==3)assert(a==1 && b==1);return (int)e[2];}
static T pressed_mock(void *e){(void)e;return 0;}
static int increment_mock(void *v,T pos,int delta,void *inc,T down)
{assert(v==view+0x94 && pos<3 && inc && !down);return delta;}
static void dirty_mock(void *v){assert(v==view);}
static T key_mock(T *e){return e[0];}
static T zero_mock(void *v,T pos){(void)v;(void)pos;return 0;}
static T get_mock(void *v,T id,B *locked){assert(v==view);*locked=0;return id==0x15 || id==0x14?60:68;}
static void text_mock(void *ctx,void *font,int x,int y,T flags,const char *fmt,const char *s)
{(void)ctx;(void)font;(void)x;(void)y;(void)flags;(void)fmt;strcat(labels,s);strcat(labels,";");draws++;}
static T keys;   /* white keys of the TRIG page keyboard (rows 7..23) */
static void shape_mock(void *ctx,int x,int y,int xx,int yy,T color)
{(void)ctx;(void)x;(void)xx;(void)color;draws++;if(y==7 && yy==23)keys++;}
static void toggle_mock(void *v,T on,void *ctx,int x,int y,T flag)
{(void)v;(void)on;(void)ctx;(void)x;(void)y;(void)flag;draws++;}
static void tail_mock(void *v,void *ctx,T a){(void)v;(void)ctx;(void)a;}
static void widget_mock(void *v,void *ctx,int x,int y,T id,T value,T state,T lock,T turning,T hide)
{(void)v;(void)ctx;(void)x;(void)y;(void)id;(void)value;(void)state;(void)lock;(void)turning;(void)hide;}
static T indicator_pages;
static void page_mock(void *v,void *ctx,T a,T b,T c){(void)v;(void)ctx;(void)b;(void)c;indicator_pages=a;}
static void blit_mock(void *ctx,void *bmp,int x,int y,T flag){(void)ctx;(void)bmp;(void)x;(void)y;(void)flag;}
static T rec_message;   /* the recorder message's step (4008dae6) */
static void rec_position(T clock,T track,B *out){(void)clock;assert(track<12);memset(out,0,4);out[0]=(B)rec_message;}
/* 4002a382 / 4002a3b6 on the track object, as the stock reads its block:
 * +458h the Page Loop's length, +459h its steps. With the 128-step module
 * a long track answers no (its message step is already in its loop). */
static T rec_no_loop;
static T has_loop_mock(T trk)
{assert(trk==(T)PATTERN+(rec_track+1)*0x70);return rec_no_loop || !rec_model[0x458]?0xffffff00u:0xffffffffu;}
static T remap_mock(T trk,T step)
{assert(trk==(T)PATTERN+(rec_track+1)*0x70 && rec_model[0x458]);return (T)(int)(signed char)rec_model[0x459+step%rec_model[0x458]];}
/* The UI controller (4016de80), its view manager and the MainScreen showing
 * the TRIG view (syntakt/trig-pages.h st_trig_current): manager +40h, opaque
 * node +1Ch. The application (4016e804) is not asked (POLY 1.5). */
static B app_fixture[0x100],node_fixture[16],main_fixture[0x100];
static void *app_mock(void){return app_fixture;}
/* The stock descriptors of the first TRIG pages (IDs 1 analog, 2 digital),
 * as 4007b9d0 returns them: POLY's sync titles them "TRIG" (POLY 1.5). */
static T first_descriptors[3][11];
static T *first_layout_mock(T id){assert(id==1 || id==2);return first_descriptors[id];}
static B *rec_model_mock(T track){assert(track==(T)PATTERN+(rec_track+1)*0x70);return rec_model;}
static void *poly_test_function(T address)
{
    switch(address){
    case 0x4001ff74:return track_mock;case 0x4010394c:return new_mock;case 0x40103958:return delete_mock;
    case 0x40019000:return pattern_mock;case 0x400f67ce:return event_check;case 0x400f67f6:return position_mock;
    case 0x4007ba2a:return policy_mock;case 0x400f6866:return delta_mock;case 0x400f6884:return pressed_mock;
    case 0x400f6a96:return increment_mock;case 0x400ffe22:return dirty_mock;case 0x400f978c:return key_mock;
    case 0x400f6a6e:case 0x400f6c80:case 0x400f68f4:return zero_mock;case 0x40039160:return get_mock;
    case 0x400f8bd0:return text_mock;case 0x400f7fb6:case 0x400f7d9a:case 0x400f82c8:return shape_mock;
    case 0x400703da:return toggle_mock;case 0x4003a1c2:return page_mock;case 0x400f8f70:return blit_mock;
    case 0x4008dae6:return rec_position;case 0x4002a382:return has_loop_mock;case 0x4002a3b6:return remap_mock;
    case 0x4011613c:return memcpy;
    case 0x4016e044:return app_mock;case 0x4007ba48:return first_layout_mock;
    default:fprintf(stderr,"unexpected native function %08x\n",address);abort();
    }
}
static const struct st_machine_host_api services={.version=2,.native_original=original};
static T test_groups;
static int test_pitch[12];
static void unison_scope(void (*fn)(void),T mask,T offsets){(void)fn;(void)mask;(void)offsets;}
static T test_interest;
static void unison_interest(void (*fn)(void),T mask){(void)fn;test_interest=mask;}
static void unison_groups(T mask,const int *offsets)
{
    test_groups=mask;
    if(offsets)memcpy(test_pitch,offsets,sizeof test_pitch);
    else memset(test_pitch,0,sizeof test_pitch);
}
static const struct st_machine_host_api services22={.version=22,.native_original=original,
    .native_interest=unison_interest,.native_relation_scope=unison_scope,
    .voice_groups=&test_groups,.voice_groups_set=unison_groups};
static void reset(void)
{
    T i;
    memset(SEQ,0,0x22000);memset(KIT,0,0x1600);
    memset(events,0,sizeof events);memset(used,0,sizeof used);queued=releases=publishes=cancelled=0;
    fail_after=allocations=trig_calls=rec_track=trig_length=0;refcount=1;poly_test_origin=0;rec_message=0;rec_no_loop=0;
    memset((void *)&poly_seq_config,0,sizeof poly_seq_config);
    poly_seq_config.generation=1;for(i=0;i<12;i++)poly_seq_config.owners[i]=(B)i;
    poly_has_groups=poly_analog_active=0;poly_publish_end=1;
    cache_sequence=0;cache_midi_mask=0xffffffffu;preview_depth=0;
    memset(prep_generation,0,sizeof prep_generation);
    memset(live_mask,0,sizeof live_mask);memset(live_confirmed,0,sizeof live_confirmed);
    memset(live_next,0,sizeof live_next);memset(seq_timed,0,sizeof seq_timed);
    memset(seq_untimed,0,sizeof seq_untimed);
    memset(chord_generation,0,sizeof chord_generation);memset(preview_generation,0,sizeof preview_generation);
    memset(rec_chords,0,sizeof rec_chords);memset(live_age,0,sizeof live_age);live_clock=0;
    memset(poly_modes,0,sizeof poly_modes);memset(poly_next_modes,0,sizeof poly_next_modes);
    memset(poly_unison,0,sizeof poly_unison);memset(poly_next_unison,0,sizeof poly_next_unison);
    poly_shared_mask=poly_copy_pending=0;
    *(T *)0x800030b8=0;*(T *)0x80003124=0;memset((T *)0x80003084,0,13*4);
    for(i=0;i<12;i++)poly_lfo_map[i]=poly_post_map[i]=(B)i;
    *(B **)0x43bd8430u=SEQ;*(B **)0x43bd843cu=KIT;
    *(T *)0x444df434u=0;*(T *)0x444df43cu=64;*(T *)0x402d5aacu=0xffffffffu;
    *(T *)0x43bd8424u=0;*(T *)0x43bd83bcu=0;*(T *)0x444e23ecu=0;
    for(i=0;i<12;i++){
        B *tr=SEQ+i*0x499;tr[0x3c5]=60;tr[0x3c6]=68;tr[0x3c7]=71;tr[0x3c8]=76;
        memset((T *)poly_native_held(i),0,16);
        memset(tr+0x2c0,255,256);*(T *)(0x43bd83c8u+i*4)=0;
        *(B *)(0x43bd84efu+i)=0;*(B *)(0x43bd84fcu+i)=0;
    }
    poly_host=&services;
}
static void drain(void){T i;for(i=0;i<128;i++)assert(!used[i]);queued=0;}
static void live(T note,T on,T origin)
{T e[20]={1,on,0,2,0,0,note};poly_test_origin=origin;native_immediate(e);}
static void play_codec(void)
{
    B raw[7],states[12],modes[POLY_MODE_TRACKS],decoded[12],plays[POLY_MODE_TRACKS],owners[12];T rank,crc,i;
    for(rank=0;rank<poly_counts[8];rank++) {
        raw[0]=0x50;raw[1]=0x52;raw[2]=(B)(rank>>16);raw[3]=(B)(rank>>8);raw[4]=(B)rank;
        crc=poly_crc(raw);raw[5]=(B)(crc>>8);raw[6]=(B)crc;
        assert(poly_decode_record(raw,states,modes) && poly_resolve(states,owners));
        assert(poly_rank(states,modes,0)==rank);
        assert(poly_decode(raw,decoded,plays));
        for(i=0;i<8;i++)assert(decoded[i]==states[i] && plays[i]==(modes[i]==1?1:0));
        memcpy(modes,plays,8);poly_encode(raw,states,modes);
        assert(poly_decode(raw,decoded,plays));
        assert(!memcmp(states,decoded,8) && !memcmp(modes,plays,8));
    }
    /* Every single-bit corruption is rejected, including the new tag. */
    for(i=0;i<56;i++){raw[i/8]^=(B)(1u<<(i%8));assert(!valid(raw));raw[i/8]^=(B)(1u<<(i%8));}
    printf("PASS: %u ranked PLAY/topology records, legacy round trips and CRC corruption\n",poly_counts[8]);
}

/* Digital ranks of n tracks for tag Bh: no OFF preferences, 2*176 codes a group. */
static unsigned long long spread_count(T n)
{
    unsigned long long c[9]={1};T k,w;
    for(k=1;k<=n;k++){c[k]=c[k-1];for(w=2;w<=4 && w<=k;w++)c[k]+=c[k-w]*2*UNISON_VALUES;}
    return c[n];
}
static void put_rank(B *raw,unsigned long long rank)
{
    raw[0]=(B)(0xb0|(rank>>40));raw[1]=(B)(rank>>32);raw[2]=(B)(rank>>24);
    raw[3]=(B)(rank>>16);raw[4]=(B)(rank>>8);raw[5]=(B)rank;raw[6]=(B)poly_unison_crc(raw);
}
static T random_state=0x9e3779b9u;
static T next_random(void){random_state=random_state*1664525u+1013904223u;return random_state>>8;}
/* Every disjoint digital topology of tracks at..7 (states 0 or 3..5). */
static T topologies(B *states,T at,B (*out)[12],T count)
{
    T w;
    if(at>=8){memcpy(out[count],states,12);return count+1;}
    states[at]=0;count=topologies(states,at+1,out,count);
    for(w=2;w<=4 && at+w<=8;w++) {
        states[at]=(B)(w+1);
        count=topologies(states,at+w,out,count);
        states[at]=0;
    }
    return count;
}
static void unison_codec(void)
{
    static B shapes[256][12];
    B raw[7],again[7],legacy[7],decoded[12],modes[10],codes[10],values[10]={0},expected[12];
    B states[12]={3,2,3,2,3,2,3,2,0,3},expected_modes[10]={1,0,1,0,1,0,1,0,0,1},base[12]={0};
    T value,t,bit,n,shape,analog,count,cases=0;
    unsigned long long total;
    assert(spread_count(8)==16580839617ull && spread_count(8)*UNISON_ANALOG<(1ull<<44));
    for(n=0;n<8;n++)assert(spread_count(n)==poly_spread_counts[n]);
    /* Without UNISON the older encodings, with the OFF preferences, remain. */
    poly_encode(legacy,states,expected_modes);
    poly_encode_settings(raw,states,expected_modes,values);
    assert(!memcmp(raw,legacy,7));
    /* Ah (1.10, cents 0..50) still loads: each value becomes the 2-cent step
     * at or above it with SPREAD OFF, and the OFF preferences are kept. */
    for(value=1;value<=50;value++) {
        for(t=0;t<10;t++)if(states[t]>=3)values[t]=(B)(1+(value+t-1)%50);
        poly_encode_unison_v1(legacy,states,expected_modes,values);
        assert((legacy[0]&0xf0)==0xa0 && poly_decode_settings(legacy,decoded,modes,codes));
        assert(!memcmp(decoded,states,12) && !memcmp(modes,expected_modes,10));
        for(t=0;t<10;t++) {
            T cents=values[t]+(values[t]&1);
            assert(states[t]<3 || (poly_unison_cents(codes[t])==cents && !poly_unison_width(codes[t])));
        }
        /* Saved again it is Bh, without the OFF preferences. */
        poly_encode_settings(raw,decoded,modes,codes);
        assert((raw[0]&0xf0)==0xb0 && poly_decode_settings(raw,expected,modes,values));
        for(t=0;t<12;t++)assert(expected[t]==(states[t]>=3?states[t]:0));
        assert(!memcmp(values,codes,10));
        for(bit=0;bit<56;bit++){
            legacy[bit/8]^=(B)(1u<<(bit%8));assert(!valid(legacy));legacy[bit/8]^=(B)(1u<<(bit%8));
            raw[bit/8]^=(B)(1u<<(bit%8));assert(!valid(raw));raw[bit/8]^=(B)(1u<<(bit%8));
        }
        memset(values,0,sizeof values);
    }
    /* Bh: every digital topology with every analog shape, both modes and the
     * first, last and random codes of each group, round trips exactly. */
    count=topologies(base,0,shapes,0);assert(count==108);
    for(shape=0;shape<count;shape++)for(analog=0;analog<7;analog++)for(n=0;n<24;n++) {
        memcpy(states,shapes[shape],12);memset(expected_modes,0,10);memset(values,0,10);
        if(analog)states[analog<=4?8:9]=(B)(analog<=4?(analog<=2?3:4):3);
        for(t=0;t<10;t++)if(states[t]>=3) {
            expected_modes[t]=(B)(next_random()&1);
            values[t]=(B)(n==0?1:n==1?POLY_UNISON_MAX:next_random()%(POLY_UNISON_MAX+1));
        }
        if(analog){t=analog<=4?8:9;expected_modes[t]=(B)((analog+1)&1);}
        for(t=0,value=0;t<10;t++)if(states[t]>=3)value|=values[t];
        poly_encode_settings(raw,states,expected_modes,values);
        if(!value){assert((raw[0]&0xf0)!=0xb0);continue;}
        assert((raw[0]&0xf0)==0xb0);
        assert(poly_decode_settings(raw,decoded,modes,codes));
        assert(!memcmp(decoded,states,12) && !memcmp(modes,expected_modes,10) && !memcmp(codes,values,10));
        poly_encode_settings(again,decoded,modes,codes);assert(!memcmp(again,raw,7));
        cases++;
    }
    /* The rank's ends: the largest decodes, one more is out of the domain;
     * a record without any UNISON is not Bh's. */
    total=spread_count(8)*UNISON_ANALOG;
    put_rank(raw,total-1);assert(poly_decode_settings(raw,decoded,modes,codes));
    poly_encode_settings(again,decoded,modes,codes);assert(!memcmp(again,raw,7));
    put_rank(raw,total);assert(!valid(raw));
    put_rank(raw,(1ull<<44)-1);assert(!valid(raw));
    put_rank(raw,0);assert(!valid(raw));
    /* Random ranks: valid ones re-encode to the same bytes. */
    for(n=0;n<200000;n++) {
        unsigned long long rank=(((unsigned long long)next_random()<<24)^next_random())%total;
        put_rank(raw,rank);
        if(!poly_decode_settings(raw,decoded,modes,codes))continue;
        poly_encode_settings(again,decoded,modes,codes);assert(!memcmp(again,raw,7));
        cases++;
    }
    printf("PASS: %u UNISON/SPREAD records (Bh) round trip; Ah loads as 2-cent steps; rank ends and CRC corruption\n",cases);
}

static void play_modes(void)
{
    B original_state[80],working[0x754+13*0x7c],saved[7],states[12],modes[POLY_MODE_TRACKS];
    T i,mode,e[20],time,result,q=1,crc,rank,pub[1]={(T)working};
    reset();assert(poly_record_write(0,1,4));
    for(i=0;i<80;i++)((B *)0x444db77cu)[i]=original_state[i]=(B)(i+7);
    assert(poly_mode_write(0,1) && poly_modes[0]==1 && valid(SEQ+0x21381));
    assert(poly_owner_map[1]==0 && poly_lfo_map[1]==1 && poly_post_map[1]==1);
    assert(!poly_native(ST_NATIVE_OWNERS,&q,&result));
    assert(!memcmp((void *)0x444db77cu,original_state,80));
    memset((void *)0x444db77cu,0x66,80);memset(original_state,0x66,80);
    memcpy(saved,SEQ+0x21381,7);cache_sequence=0;assert(poly_sync() && poly_modes[0]==1);
    memset(working,0,sizeof working);working[0x1c+0x8e +0x20]=0x55;
    assert(!poly_native(ST_NATIVE_PUBLISH,pub,&result));assert(working[0x1c+0x8e +0x20]==0x55);
    assert(poly_mode_write(0,0) && SEQ[0x21382]==0x51 && poly_lfo_map[1]==0);
    assert(!memcmp((void *)0x444db77cu,original_state,80));
    for(mode=2;mode<=3;mode++) {
        assert(!poly_mode_write(0,mode)); /* no private command can select retired modes */
        assert(poly_decode(saved,states,modes));modes[0]=(B)mode;
        rank=poly_rank(states,modes,0);
        SEQ[0x21381]=0x50;SEQ[0x21382]=0x52;SEQ[0x21383]=(B)(rank>>16);
        SEQ[0x21384]=(B)(rank>>8);SEQ[0x21385]=(B)rank;
        crc=poly_crc(SEQ+0x21381);SEQ[0x21386]=(B)(crc>>8);SEQ[0x21387]=(B)crc;
        assert(poly_sync() && poly_modes[0]==0 && poly_seq_config.states[0]==5);
        live(60,1,2);live(64,1,2);assert(queued==2 && queue[0][2]!=queue[1][2]);drain();
        live(60,2,1);live(64,2,1);assert(queued==2);drain();
        memset(e,0,sizeof e);e[0]=1;assert(poly_trig(0,SEQ,(T)KIT,0,e,&time)==e);
        assert(poly_sequence_enqueue(e,time) && queued==4);drain();
    }
    assert(poly_mode_write(0,1) && poly_modes[0]==1);
    assert(!poly_mode_write(1,1) && !poly_mode_write(8,1) && !poly_mode_write(0,4));
}

static void copy_on_change(void)
{
    T i,n,args[3]={0},result=0;B own[3*0x123],working[0x754+13*0x7c];
    const B *row=(const B *)0x800021ccu,*type=(const B *)0x80002f50u;
    reset();*(T *)0x800030b8=(T)KIT;
    for(i=0;i<0x123;i++)KIT[0x2a+i]=(B)(i*3);KIT[0x2a+0xa2]=65;
    memset(KIT+0x2a+0x123,0x55,0x123*3);
    for(i=1;i<=3;i++)KIT[0x2a+i*0x123+0xa2]=(B)(70+i);
    memcpy(own,KIT+0x2a+0x123,sizeof own);
    /* 1.7: joining publishes the master's Sound; the slaves' saved Sounds
     * in the KIT are never written. */
    assert(poly_record_write(0,1,3));
    assert(!memcmp(own,KIT+0x2a+0x123,sizeof own));
    for(i=1;i<3;i++)assert(!memcmp(row+i*0x8e,KIT+0x2a,0x8e) && type[i]==65);
    poly_copy_ui();assert(!poly_copy_pending);n=publishes;
    assert(poly_mode_write(0,1));
    args[0]=(T)working;memset(working,0x73,sizeof working);
    for(i=0;i<1500;i++) {
        poly_frame();poly_copy_ui();
        assert(!poly_native(ST_NATIVE_MODULATION,0,&result));
        assert(!poly_native(ST_NATIVE_LFO,args,&result));
        assert(!poly_native(ST_NATIVE_PUBLISH,args,&result));
    }
    assert(publishes==n && !poly_copy_pending);
    /* An edit is propagated after the native UI setter has finished. */
    assert(poly_sound_write_allowed(0) && poly_copy_pending);
    KIT[0x2a+20]^=0x7f;poly_copy_ui();assert(!poly_copy_pending && publishes==n+2);
    for(i=1;i<3;i++)assert(!memcmp(row+i*0x8e,KIT+0x2a,0x8e));
    assert(!memcmp(own,KIT+0x2a+0x123,sizeof own));n=publishes;
    assert(poly_record_write(0,1,4));assert(publishes==n+1); /* only new voice */
    assert(!memcmp(row+3*0x8e,KIT+0x2a,0x8e) && type[3]==65);
    poly_copy_ui();n=publishes;
    /* Shrinking and disabling publish each removed voice's own Sound. */
    assert(poly_record_write(0,1,2));poly_copy_ui();assert(publishes==n+2);
    for(i=2;i<=3;i++)assert(!memcmp(row+i*0x8e,KIT+0x2a+i*0x123,0x8e) && type[i]==70+i);
    assert(!memcmp(row+0x8e,KIT+0x2a,0x8e) && type[1]==65);
    assert(poly_record_write(0,0,2));poly_copy_ui();assert(publishes==n+3);
    assert(!memcmp(row+0x8e,KIT+0x2a+0x123,0x8e) && type[1]==71);
    assert(!memcmp(own,KIT+0x2a+0x123,sizeof own));
}

/* 1.7: digital slave notes bind the master's kit Sound, as analog ones do,
 * so a slave's own saved Sound never sounds while it is a voice. */
static void digital_event_sounds(void)
{
    T voices,k,kind,e[20],time,sound=(T)KIT+0x2a,explicit_sound=(T)KIT+0x1580;
    for(voices=2;voices<=4;voices++) {
        reset();
        assert(poly_record_write(0,1,voices));
        for(k=0;k<voices;k++) {
            memset(e,0,sizeof e);e[0]=1;e[1]=1;e[2]=0;e[3]=2;e[6]=60+k;
            poly_test_origin=2;native_immediate(e);
            assert(queued==1 && queue[0][2]==k && queue[0][10]==(k?sound:0));drain();
        }
        for(k=0;k<voices;k++)live(60+k,2,1);
        drain();
        for(kind=1;kind<=2;kind++) {
            memset(e,0,sizeof e);e[0]=1;e[1]=1;e[2]=0;e[3]=kind;e[6]=60;
            *(T *)0x402d5aacu=0;poly_test_origin=0;native_immediate(e);
            assert(queued==voices);
            for(k=0;k<voices;k++)assert(queue[k][10]==(k?sound:0));drain();
        }
        *(T *)0x402d5aacu=0xffffffffu;
        memset(e,0,sizeof e);e[0]=1;
        assert(poly_trig(0,SEQ,(T)KIT,0,e,&time) && poly_sequence_enqueue(e,time));
        for(k=0;k<queued;k++)assert(queue[k][10]==(queue[k][2]?sound:0));drain();
        memset(e,0,sizeof e);e[11]=explicit_sound;poly_voice_target(e,0,1);
        assert(!e[10] && e[11]==explicit_sound);
    }
}

static void topology(void)
{
    T code,i,j,count=0,valids=0;B states[12]={0},owners[12];
    for(code=0;code<65536;code++){
        T n=code;
        for(i=0;i<8;i++){states[i]=(B)(n&3u);n>>=2;states[i]=states[i]?states[i]+2:0;}
        if(!poly_resolve(states,owners))continue;
        /* Bounds are cached during configuration, never found in the IRQ. */
        for(T modes=0;modes<256;modes++) {
            T first=12,end=12;
            for(T t=0;t<8;t++)poly_modes[t]=(B)((modes>>t)&1);
            poly_play_maps(owners);
            for(T t=1;t<12;t++)if(poly_post_map[t]<t){if(first==12)first=t;end=t+1;}
            assert(poly_publish_span==((first<<8)|end));
            assert(poly_publish_entry==(end==first+1?poly_fast_publish_one:poly_fast_publish_span));
            for(T analog=0;analog<4;analog++) {
                B all[12],decoded[12],raw[7],plays[POLY_MODE_TRACKS];
                memcpy(all,states,12);
                if(analog==1)all[8]=3;
                if(analog==2)all[8]=4;
                if(analog==3)all[9]=3;
                poly_encode(raw,all,poly_modes);
                assert(valid(raw) && poly_decode(raw,decoded,plays));
                assert(!memcmp(all,decoded,12));
                for(T k=0;k<8;k++)if(all[k]>=3)assert(plays[k]==poly_modes[k]);
            }
        }
        valids++;
        for(i=0;i<8;i++)if(states[i]>=3){for(j=1;j<states[i]-1u;j++)assert(owners[i+j]==i);i+=states[i]-2u;}
        for(i=8;i<12;i++)assert(owners[i]==i);
        count++;
    }
    assert(valids==108 && count==108);
    for(i=0;i<8;i++){memset(states,0,sizeof states);states[i]=6;assert(!poly_resolve(states,owners));}
    assert(poly_note(60,68)==64 && poly_note(127,65)==128 && poly_note(0,63)==128 && poly_note(60,64)==128);
}
static void groups_and_notes(void)
{
    T n,v,event[20],time,generation;B copy[256],bad[256];
    for(v=2;v<=4;v++){
        reset();assert(poly_record_write(0,1,v));assert(poly_seq_config.states[0]==v+1);
        for(n=0;n<v;n++)live(60+n,1,2);
        assert(queued==v);for(n=0;n<v;n++)assert(queue[n][2]==n && queue[n][6]==60+n);drain();
        for(n=0;n<v;n++)live(60+n,2,1);assert(queued==v);drain();
        live(60,1,0);assert(queued==v);for(n=0;n<v;n++)assert(queue[n][2]==n);drain();
        live(60,2,0);assert(queued==v);drain();
        memset(event,0,sizeof event);event[0]=1;
        assert(poly_trig(0,SEQ,(T)KIT,0,event,&time)==event);
        assert(poly_sequence_enqueue(event,time));assert(queued==v);drain();
        generation=poly_seq_config.generation;assert(poly_sync() && generation==poly_seq_config.generation);
        assert(!poly_record_write(1,1,2));assert(!poly_record_write(7,1,2));
        memcpy(copy,SEQ+0x21360,256);assert(valid(copy+0x21));memcpy(bad,copy,256);bad[0x27]^=1;
        memset(header,0xaa,256);assert(poly_header_load(header,copy));assert(!memcmp(header+0x21,copy+0x21,7));
        assert(poly_header_load(header,bad));for(n=0;n<7;n++)assert(!header[0x21+n]);
        memcpy(header,copy,256);poly_header_reset(header,1);assert(valid(header+0x21));
        poly_header_reset(header,0);for(n=0;n<7;n++)assert(!header[0x21+n]);
        assert(poly_record_write(0,0,v));assert(publishes==2*(v-1));for(n=0;n<8;n++)assert(poly_owner_map[n]==n);
    }
    reset();assert(poly_record_write(0,1,2));live(60,1,2);live(62,1,2);live(64,1,2);
    assert(queued==3 && queue[2][2]==0);drain();live(60,2,1);assert(!queued);
    live(64,2,1);assert(queued==1 && queue[0][2]==0);drain();live(62,2,1);drain();
    reset();assert(poly_record_write(0,1,4));*(unsigned short *)(KIT+0x1550)=2;
    assert(poly_sync() && poly_owner_map[1]==1 && valid(SEQ+0x21381));
    assert(!poly_record_write(0,1,4));*(unsigned short *)(KIT+0x1550)=0;
    assert(poly_sync() && poly_owner_map[3]==0);
    reset();assert(poly_record_write(0,1,4));fail_after=allocations+2;
    live(60,1,0);assert(queued==1 && queue[0][2]==0);drain();
    {
        T borrowed[20]={1,1,0,2,0,0,60},bucket[5]={0};
        reset();assert(poly_record_write(0,1,4));borrowed[17]=(T)&refcount;
        native_immediate(borrowed);assert(queued==4 && refcount==1);drain();
        fail_after=allocations+2;native_immediate(borrowed);assert(queued==1 && refcount==1);drain();
        fail_after=0;bucket[2]=(T)borrowed;*(T *)0x444df434u=(T)bucket;
        cancelled=0;assert(poly_record_write(0,0,4));assert(cancelled==4);
        *(T *)0x444df434u=0;
    }
}
/* 1.1: master steps in a row take the group's voices least recently started
 * first, so they overlap; chords take as many; the first-step statics count. */
static T step_voices(T step,T *notes)
{
    T e[20],time,i,mask=0;
    memset(e,0,sizeof e);e[0]=1;
    assert(poly_trig(0,SEQ,(T)KIT,step,e,&time)==e && poly_sequence_enqueue(e,time));
    for(i=0;i<queued;i++){
        assert(queue[i][2]==queue[i][18] && queue[i][2]<4 && !(mask>>queue[i][2]&1u));
        mask|=1u<<queue[i][2];if(notes)notes[i]=queue[i][6];
    }
    drain();return mask;
}
/* 1.11.3: a 128-step track's other half is played from another image of the
 * pattern (seq128-st's shadow), which the module names; the step lanes come
 * from it, the track's defaults from the pattern. Without the module (or for
 * an image it does not name) the master plays alone, as before. */
#define HALF ((B *)0x44100000u)
static T half_image_answer;
u32 seq128_half_image(u32 t,u32 image,u32 pattern)
{
    return half_image_answer && t<4 && image==(T)HALF && pattern==(T)SEQ;
}
static void half_images(void)
{
    T e[20],time,i;
    reset();assert(poly_record_write(0,1,4));SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    memset(HALF,0,0x499);memset(HALF+0x2c0,255,0x100);
    HALF[0x2c0+0x40+2]=67;HALF[0x2c0+0x80+2]=71;   /* step 2 of the other half: 60, 63, 67 */
    half_image_answer=0;
    memset(e,0,sizeof e);e[0]=1;
    assert(poly_trig(0,HALF,(T)KIT,2,e,&time)==e && poly_sequence_enqueue(e,time) && queued==1);drain();
    half_image_answer=1;
    memset(e,0,sizeof e);e[0]=1;
    assert(poly_trig(0,HALF,(T)KIT,2,e,&time)==e && poly_sequence_enqueue(e,time) && queued==3);
    for(i=0;i<3;i++)assert(queue[i][6]==(i==0?60u:i==1?63u:67u));drain();
    /* The pattern's own lanes are not the other half's. */
    memset(e,0,sizeof e);e[0]=1;
    assert(poly_trig(0,SEQ,(T)KIT,2,e,&time)==e && poly_sequence_enqueue(e,time) && queued==1);drain();
    /* A SLAVE's own trig from the image stays silent, as from the pattern. */
    memset(e,0,sizeof e);e[0]=1;e[1]=1;
    assert(!poly_trig(1,HALF,(T)KIT,2,e,&time) && !e[1]);
    /* First step after STOP inside the other half: the static chord. */
    assert(poly_trig(0,HALF,(T)KIT,2,(T *)PREP_EVENT(0),&time));
    assert(PREP_EVENT(1)[1] && PREP_EVENT(1)[6]==63 && PREP_EVENT(2)[1] && PREP_EVENT(2)[6]==67 && !PREP_EVENT(3)[1]);
    half_image_answer=0;
    printf("PASS: a 128-step track's other half plays its chords from its image, defaults from the pattern\n");
}
static void sequence_voices(void)
{
    T v,step,notes[4],time;
    for(v=2;v<=4;v++) {
        reset();assert(poly_record_write(0,1,v));
        SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;          /* NOT2..NOT4 OFF: single notes */
        for(step=0;step<3*v;step++)assert(step_voices(step,notes)==1u<<step%v && notes[0]==60);
    }
    reset();assert(poly_record_write(0,1,4));SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    SEQ[0x2c0+0x40+1]=67;SEQ[0x2c0+0x80+1]=71;      /* step 1: 60, 63, 67 */
    assert(step_voices(0,0)==1);
    assert(step_voices(1,notes)==14 && notes[0]==60 && notes[1]==63 && notes[2]==67);
    assert(step_voices(2,0)==1 && step_voices(1,0)==14 && step_voices(3,0)==1);
    /* The chord's root takes the oldest voice: 1 after a note on 0. */
    reset();assert(poly_record_write(0,1,4));SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    SEQ[0x2c0+0x40+1]=67;assert(step_voices(0,0)==1);
    memset(queue,0,sizeof queue);
    {T e[20]={1},i;
     assert(poly_trig(0,SEQ,(T)KIT,1,e,&time)==e && poly_sequence_enqueue(e,time) && queued==2);
     assert(queue[0][2]==1 && queue[0][6]==60 && queue[1][2]==2 && queue[1][6]==63);
     for(i=0;i<2;i++)assert(queue[i][10]==(T)KIT+0x2a);drain();}
    /* First step after STOP: voices 0 and 1 prepared, next notes go to 2, 3, 0. */
    reset();assert(poly_record_write(0,1,4));SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    SEQ[0x2c0+0x40]=67;
    assert(poly_trig(0,SEQ,(T)KIT,0,(T *)PREP_EVENT(0),&time));
    assert(PREP_EVENT(1)[1] && PREP_EVENT(1)[6]==63 && !PREP_EVENT(2)[1]);
    assert(step_voices(1,0)==4 && step_voices(2,0)==8 && step_voices(3,0)==1);
    /* A trigless lock trig reaches every voice in order and moves no voice. */
    trig_flags=0x10001u;
    {T e[20]={1},i;
     assert(poly_trig(0,SEQ,(T)KIT,4,e,&time)==e && poly_sequence_enqueue(e,time) && queued==1);
     assert(queue[0][2]==0);drain();    /* voice 0 started last (step 3) */
     SEQ[0x2c0+0x40+5]=67;SEQ[0x2c0+0x80+5]=71;SEQ[0x2c0+0xc0+5]=76;
     assert(poly_trig(0,SEQ,(T)KIT,5,e,&time)==e && poly_sequence_enqueue(e,time) && queued==4);
     for(i=0;i<4;i++)assert(queue[i][2]==i);drain();}
    trig_flags=0x10201u;assert(step_voices(6,0)==2);
    trig_flags=0x10001u;assert(step_voices(7,0)==2);trig_flags=0x10201u;assert(step_voices(8,0)==4);
    /* Analog: the slave voice still binds the master's kit Sound. */
    reset();assert(poly_record_write(8,1,3));SEQ[8*0x499+0x3c6]=SEQ[8*0x499+0x3c7]=64;
    for(step=0;step<6;step++) {
        T e[20]={1};
        assert(poly_trig(8,SEQ,(T)KIT,step,e,&time)==e && poly_sequence_enqueue(e,time) && queued==1);
        assert(queue[0][2]==8+step%3 && queue[0][10]==(step%3?(T)KIT+0x2a+8*0x123:0));drain();
    }
    printf("PASS: sequencer notes rotate over 2/3/4 voices, chords take the oldest voices, first-step statics, analog Sounds\n");
}

static void mixed_voice_allocation(void)
{
    T event[20]={1},time,age;
    T bucket[5]={0},pending[20]={1,1,0,1,0,0,60,0,0,0x10201u};

    reset();assert(poly_record_write(0,1,2));
    live(60,1,2);live(62,1,2);live(64,1,2);live(65,1,2);drain();
    /* Native note-ons emitted during release (including fallback to a stolen
     * pitch) do not start a voice. An actual repeated press still does. */
    live(65,1,1);live(60,1,1);assert(!queued);
    live(65,1,2);assert(queued==1 && queue[0][2]==1);drain();
    live(60,2,1);live(62,2,1);assert(!queued);
    live(64,2,1);live(65,2,1);assert(queued==2 && !live_mask[0]);drain();
    live(60,1,1);assert(!queued);
    live(60,1,2);assert(queued==1 && queue[0][1]==1);drain();
    /* Editing another group leaves the first group's ownership intact. */
    assert(poly_record_write(2,1,2));assert(live_mask[0]);
    live(60,2,1);assert(queued==1 && !live_mask[0]);drain();

    reset();assert(poly_record_write(0,1,4));
    SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    *(T *)0x43bd83bc=1;
    assert(step_voices(0,0)==1);
    /* Some native note flags leave the live gate flag clear. */
    trig_length=1000;
    assert(step_voices(1,0)==2);
    *(T *)0x80003124=2; /* A finite gate may leave the flag set after expiry. */
    for(T i=2;i<=9;i++)assert(step_voices(i,0)==(2u<<((i-1)%3)));
    *(s32 *)0x80003084=-1; /* Native release has ended the infinite gate. */
    assert(step_voices(10,0)==1);

    reset();assert(poly_record_write(0,1,2));
    SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    live(60,1,2);drain();
    for(T i=0;i<4;i++)assert(step_voices(i,0)==2);
    live(62,1,2);drain();
    assert(poly_trig(0,SEQ,(T)KIT,4,event,&time) && !poly_sequence_enqueue(event,time));
    drain();
    live(62,2,1);drain();
    fail_after=allocations+1;
    assert(step_voices(5,0)==2); /* The source alone still avoids the held voice. */
    fail_after=0;

    reset();assert(poly_record_write(0,1,2));
    SEQ[0x3c6]=SEQ[0x3c7]=SEQ[0x3c8]=64;
    bucket[2]=(T)pending;*(T *)0x444df434u=(T)bucket;
    assert(step_voices(0,0)==2); /* Queued but not sounding yet. */
    *(T *)0x444df434u=0;
    live(60,1,2);drain(); /* Voice 0 is held by live input. */
    SEQ[0x3c6]=68;
    assert(step_voices(1,0)==2); /* The root gets the one available voice. */
    *(T *)0x444df43cu=0;age=live_clock;
    assert(poly_trig(0,SEQ,(T)KIT,2,event,&time) && !poly_sequence_enqueue(event,time));
    assert(live_clock==age);drain();
    puts("PASS: live ownership, release fallback, repeat, held and queued sequencer voices, queue rollback");
}

static void suppressed_live_releases(void)
{
    volatile T *held=(volatile T *)poly_native_held(0);
    T before,commands;
    reset();assert(poly_record_write(0,1,2));
    before=releases;commands=immediate_calls;
    for(T note=60;note<=65;note++) {
        held[note>>5]|=1u<<(note&31u);
        live(note,1,2);
    }
    drain();
    assert(live_mask[0]==3 && live_confirmed[0]==3);
    poly_tick(0);
    assert(releases==before && immediate_calls==commands+6);
    held[2]&=~(1u<<0); /* Note 64 disappeared without a native off. */
    for(T i=0;i<1500;i++)poly_frame();
    assert(releases==before && live_mask[0]==3);
    poly_tick(0);
    assert(releases==before+1 && live_mask[0]==2 && !queued);
    held[1]=held[2]=0;
    live(65,1,1); /* Mono priority fallback cannot reassign a stolen pitch. */
    assert(!queued);
    poly_tick(0);
    assert(releases==before+2 && !live_mask[0] && !live_confirmed[0]);
    drain();
    puts("PASS: native-held cleanup of suppressed note-offs, without audio-block work");
}
static void ui(void)
{
    T evt[4]={0},i,*pages,vtable[16]={0};
    reset();memset(view,0,sizeof view);memset(model,0,sizeof model);memset(header,0,sizeof header);
    tracked=0;*(T *)view=0x401c9a9cu;*(T *)(0x401c9a9cu+0x88)=0x4003792c;
    *(T *)(0x401c9a9cu+0xb8)=(T)tail_mock;*(void **)(view+0x74)=model;
    *(T *)(0x401c9a9cu+0xb4)=(T)widget_mock;
    *(T *)(view+0x88)=0x12;*(T *)(view+0x68)=0x1234;
    pages=malloc(8);pages[0]=2;pages[1]=3;
    *(T **)(view+0x7c)=pages;*(T **)(view+0x80)=pages+2;*(T **)(view+0x84)=pages+2;
    vtable[0x28/4]=(T)header_mock;vtable[0x10/4]=(T)notify_mock;*(T **)(PATTERN+0x2c)=vtable;
    policy[4]=(T)increments;
    poly_ui_sync(view);pages=*(T **)(view+0x7c);assert(pages[2]==3 && *(T **)(view+0x80)==pages+3);
    *(T *)(view+0x90)=2;assert(poly_ui_third(view));evt[2]=1;
    assert(poly_ui_encoder(view,evt));assert(poly_seq_config.states[0]==3 && model_notifies==1 && valid(header+0x21));
    evt[1]=1;assert(poly_ui_encoder(view,evt));assert(poly_seq_config.states[0]==4);
    evt[1]=4;assert(!poly_ui_encoder(view,evt));assert(poly_ui_control(view,4)==0x15);
    labels[0]=0;assert(poly_ui_draw(view,0));assert(strstr(labels,"POLY;") && strstr(labels,"VOICES;"));
    assert(indicator_pages==3);
    /* List item 37: ARP's two pages follow POLY's (syntakt/trig-pages.h). POLY's
     * page stays index 2, its indicator counts five; the ARP indices are not
     * POLY's; POLY's sync leaves them. */
    assert(st_trig_set(view,ST_TRIG_ARP,1));pages=*(T **)(view+0x7c);
    poly_ui_sync(view);assert(*(T **)(view+0x80)==pages+5 && poly_ui_third(view));
    labels[0]=0;assert(poly_ui_draw(view,0) && indicator_pages==5);
    for(i=3;i<5;i++){*(T *)(view+0x90)=i;assert(!poly_ui_third(view) && poly_ui_control(view,4)==0xffffffffu);}
    *(T *)(view+0x90)=2;assert(st_trig_set(view,ST_TRIG_ARP,0));pages=*(T **)(view+0x7c);
    assert(*(T **)(view+0x80)==pages+3 && poly_ui_third(view));
    /* 1.3: outside a page action, page 3 is POLY's descriptor while the
     * MainScreen's TRIG view shows POLY's page: the header reads "Polyphonic
     * mode", not page 3's "Euclidean". Another page or view: stock. */
    {
        const T *d;const char *title;
        *(B **)(app_fixture+0x40+0x1c)=node_fixture;*(B **)(node_fixture+8)=main_fixture;
        *(T *)main_fixture=0x401c849cu;*(B **)(main_fixture+0xc0)=view;*(T *)(view+0x88)=0x13;
        native_layout[0]=0x1111;native_layout[1]=0x2222;native_layout[10]=0x3333;
        d=(const T *)poly_ui_layout(3);assert(d && d[0]==0x1111 && d[2+4]==0x15 && d[10]==10);
        title=(const char *)first_descriptors[2][1];assert(title && !strcmp(title,"TRIG") && ((const int *)title)[-1]==-1);
        title=(const char *)d[1];assert(!strcmp(title,"Polyphonic mode"));
        assert(((const T *)title)[-3]==15 && ((const int *)title)[-1]==-1);
        assert(!poly_ui_layout(25));
        *(T *)(view+0x90)=1;assert(!poly_ui_layout(3));*(T *)(view+0x90)=2;
        *(T *)main_fixture=0;assert(!poly_ui_layout(3));
        *(T *)(view+0x88)=0x12;
    }
    *(T *)(KIT+0x2a+0x10a)=0x12345678;*(T *)(KIT+0x2a+0x10e)=0x87654321;
    evt[1]=2;evt[2]=(T)-1;assert(poly_ui_encoder(view,evt) && poly_modes[0]==1);
    assert(poly_ui_encoder(view,evt) && poly_modes[0]==1); /* left bound */
    labels[0]=0;assert(poly_ui_draw(view,0));
    assert(strstr(labels,"MOD;P.MOD;") && !strstr(labels,"PLAY;") && !strstr(labels,"PRIO;") && !strstr(labels,"MONO;") && !strstr(labels,"LEG;"));
    evt[2]=1;assert(poly_ui_encoder(view,evt) && poly_modes[0]==0);
    assert(poly_ui_encoder(view,evt) && poly_modes[0]==0); /* right bound */
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"MOD;M.MOD;"));
    assert(valid(header+0x21) && !memcmp(header+0x21,SEQ+0x21381,7));
    evt[1]=3;assert(poly_ui_encoder(view,evt) && poly_modes[0]==0); /* D is empty */
    evt[2]=(T)-1;assert(poly_ui_encoder(view,evt) && poly_modes[0]==0);
    poly_host=&services22;
    keys=0;labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"UNISON;OFF;") && !strstr(labels,"SPREAD;") && keys);
    evt[2]=8;assert(poly_ui_encoder(view,evt) && !poly_unison_code(0));
    assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==2);
    /* 1.11: UNISON hides the keyboard and shows SPREAD on F. */
    keys=0;labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"UNISON;2c;") && strstr(labels,"SPREAD;OFF;") && !keys);
    evt[2]=16;for(i=2;i<=25;i++)assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==2*i);
    assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==50);
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"UNISON;50c;"));
    assert(test_groups==7 && test_pitch[0]==-16384 && test_pitch[1]==0 && test_pitch[2]==16384);
    assert(!poly_pan_mask);
    assert(!poly_ui_control(view,5) && !poly_ui_control(view,6) && !poly_ui_control(view,7));
    assert(!memcmp(header+0x21,SEQ+0x21381,7) && (SEQ[0x21381]&0xf0)==0xb0);
    /* F: SPREAD in sixths of a full side; G/H stay inert. */
    evt[1]=7;assert(poly_ui_encoder(view,evt));
    evt[1]=5;evt[2]=8;assert(poly_ui_encoder(view,evt) && !poly_unison_width(poly_unison_code(0)));
    assert(poly_ui_encoder(view,evt) && poly_unison_width(poly_unison_code(0))==1);
    assert(poly_pan_mask==5 && poly_pan_offset[0]==-0xa80 && !poly_pan_offset[1] && poly_pan_offset[2]==0xa80);
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"SPREAD;17;"));
    evt[2]=16;for(i=2;i<=6;i++)assert(poly_ui_encoder(view,evt) && poly_unison_width(poly_unison_code(0))==i);
    assert(poly_ui_encoder(view,evt) && poly_unison_width(poly_unison_code(0))==6);
    assert(poly_unison_cents(poly_unison_code(0))==50 && test_pitch[2]==16384);
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"SPREAD;100;") && strstr(labels,"UNISON;50c;"));
    assert(poly_pan_offset[0]==-0x3f00 && !poly_pan_offset[1] && poly_pan_offset[2]==0x3f00);
    assert(!memcmp(header+0x21,SEQ+0x21381,7) && valid(SEQ+0x21381));
    {
        /* M.MOD publishes the master's row first, then SPREAD moves the outer
         * voices; P.MOD keeps each voice's own row and still subscribes. */
        static B working[0x754+13*0x7c];T result,pub[1]={(T)working};
#define PAN(t) ((short *)(working+28+142*(t)+94))
        memset(working,0x11,sizeof working);
        *PAN(0)=0x5000;
        assert(!poly_native(ST_NATIVE_PUBLISH,pub,&result));
        assert(*PAN(0)==0x1100 && *PAN(1)==0x5000);
        assert(*PAN(2)==0x7f00 && *PAN(3)==0x1111);
        evt[1]=2;evt[2]=(T)-1;assert(poly_ui_encoder(view,evt) && poly_modes[0]==1 && !poly_shared_mask);
        assert(test_interest&(1u<<ST_NATIVE_PUBLISH));
        for(i=0;i<3;i++)*PAN(i)=(short)(0x4000+0x100*i);
        assert(!poly_native(ST_NATIVE_PUBLISH,pub,&result));
        assert(*PAN(0)==0x100 && *PAN(1)==0x4100);
        assert(*PAN(2)==0x7f00);
        evt[2]=1;assert(poly_ui_encoder(view,evt) && poly_modes[0]==0);
    }
    /* UNISON down to OFF: no pan, the keyboard returns, F is NOT2 again. */
    evt[1]=3;evt[2]=(T)-8;assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==50);
    assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==48);
    evt[2]=(T)-16;for(i=24;i>0;i--)assert(poly_ui_encoder(view,evt) && poly_unison_cents(poly_unison_code(0))==2*(i-1));
    assert(!poly_unison_code(0) && !poly_pan_mask);
    assert(test_groups==7 && !test_pitch[0] && poly_ui_control(view,5)==0x1e);
    keys=0;labels[0]=0;assert(poly_ui_draw(view,0) && !strstr(labels,"SPREAD;") && keys);
    evt[1]=5;evt[2]=16;assert(!poly_ui_encoder(view,evt) && !poly_unison_code(0));
    /* UNISON on again brings back the SPREAD it had. */
    evt[1]=3;assert(poly_ui_encoder(view,evt) && poly_unison_code(0)==poly_unison_make(2,6));
    evt[2]=(T)-16;assert(poly_ui_encoder(view,evt) && !poly_unison_code(0));
    poly_host=&services;
    assert(*(T *)(KIT+0x2a+0x10a)==0x12345678 && *(T *)(KIT+0x2a+0x10e)==0x87654321);
    evt[2]=1;
    tracked=1;labels[0]=0;assert(poly_ui_draw(view,0));assert(strstr(labels,"TRACK IN;") && strstr(labels,"SLAVE MODE;"));
    /* Slave: only the other parameter page keys (19..23) are blocked. */
    for(i=19;i<=23;i++){evt[0]=i;assert(poly_ui_block_key(view,evt));}
    evt[0]=1;assert(!poly_ui_block_key(view,evt)); /* FUNC */
    evt[0]=2;assert(!poly_ui_block_key(view,evt));
    evt[0]=12;assert(!poly_ui_block_key(view,evt));evt[0]=16;assert(!poly_ui_block_key(view,evt));
    evt[0]=24;assert(!poly_ui_block_key(view,evt)); /* trig keys */
    *(T *)(view+0x88)=20;evt[0]=20;assert(!poly_ui_block_key(view,evt));*(T *)(view+0x88)=0x12;
    evt[1]=4;assert(poly_ui_encoder(view,evt));
    tracked=0;evt[1]=0;evt[2]=(T)-1;assert(poly_ui_encoder(view,evt));
    assert(poly_seq_config.states[0]==1 && !poly_ui_slave(view));
    evt[1]=1;evt[2]=1;assert(poly_ui_encoder(view,evt));assert(poly_seq_config.states[0]==1);
    assert(!poly_ui_control(view,4));labels[0]=0;assert(poly_ui_draw(view,0));
    assert(strstr(labels,"POLY;") && !strstr(labels,"VOICES;"));
    tracked=8;poly_ui_sync(view);assert(*(T **)(view+0x80)==pages+2 && !*(T *)(view+0x90));
    for(i=0;i<8;i++)assert(poly_ui_control(view,i)==0xffffffffu);
    /* Analog TRIG bank [1,3] extends only for masters 9/10. */
    pages[0]=1;tracked=8;poly_ui_sync(view);pages=*(T **)(view+0x7c);
    assert(*(T **)(view+0x80)==pages+3);*(T *)(view+0x90)=2;
    evt[1]=0;evt[2]=1;assert(poly_ui_encoder(view,evt));
    assert(poly_seq_config.states[8]==3 && poly_ui_control(view,4)==0x14);
    evt[1]=1;assert(poly_ui_encoder(view,evt));assert(poly_seq_config.states[8]==4);
    assert(poly_ui_encoder(view,evt) && poly_seq_config.states[8]==4);
    evt[1]=2;evt[2]=(T)-1;assert(poly_ui_encoder(view,evt) && poly_modes[8]==1);
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"MOD;P.MOD;"));
    evt[2]=1;assert(poly_ui_encoder(view,evt) && poly_modes[8]==0);
    labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"MOD;M.MOD;"));
    for(tracked=9;tracked<=10;tracked++) {
        T result=0,args[1]={(T)view};
        assert(poly_ui_slave(view) && poly_native(ST_NATIVE_PAGE_GUARD,args,&result) && result==1);
        labels[0]=0;assert(poly_ui_draw(view,0) && strstr(labels,"SLAVE MODE;"));
        args[0]=tracked;result=99;assert(poly_native(ST_NATIVE_SOUND_ALLOWED,args,&result) && !result);
        result=99;assert(poly_native(ST_NATIVE_MACHINE_ALLOWED,args,&result) && !result);
    }
    tracked=8;poly_ui_sync(view);*(T *)(view+0x90)=2;evt[1]=0;evt[2]=(T)-1;assert(poly_ui_encoder(view,evt));
    tracked=9;evt[2]=1;assert(poly_ui_encoder(view,evt));
    assert(poly_seq_config.states[9]==3);evt[1]=1;assert(poly_ui_encoder(view,evt) && poly_seq_config.states[9]==3);
    for(tracked=10;tracked<12;tracked++) {
        poly_ui_sync(view);assert(!poly_ui_third(view) && *(T **)(view+0x80)==pages+2);
    }
    tracked=8;pages[0]=26;poly_ui_sync(view);assert(*(T **)(view+0x80)==pages+2);
    free(pages);
}
static void recording_and_publication(void)
{
    T vt[16]={0},notes[4]={60,64,67,72},i,t,j,seed=0x12345678u;
    B states[12]={5,0,0,0,5,0,0,0},owners[12];
    B before[0x754+8*0x7c],expected[sizeof before],working[sizeof before];
    reset();assert(poly_record_write(0,1,4));
    *(T *)0x43bd8424u=1;*(T *)0x444e23ecu=0x46000100u;*(B *)(0x46000100u+0x169)=1;
    *(T *)0x444e23f4u=0x1234u;vt[0x28/4]=(T)rec_model_mock;*(T **)(PATTERN+0x70)=vt;
    memset(rec_model,255,sizeof rec_model);
    for(i=0;i<4;i++)live(notes[i],1,2);
    assert(rec_chords[0].dirty && rec_chords[0].count==4);
    rec_model[0x2c0]=72;poly_rec_ui();
    assert(!rec_chords[0].dirty && rec_model[0x2c0]==60 && rec_model[0x300]==68 && rec_model[0x340]==71 && rec_model[0x380]==76);
    assert(SEQ[0x2c0]==60 && SEQ[0x300]==68 && SEQ[0x340]==71 && SEQ[0x380]==76);drain();
    /* The step the recorder writes: the stock Page Loop's remap (pages 3, 1:
     * step 5 -> 37); a long track's real step past 63 -> its & 63 in the half
     * the recorder loaded, no stock remap; below 64 on a long track (the
     * stock answers it has no loop) the message's step as it is. */
    {
        static const struct {int step;T no_loop;B loop;T at;} cases[]={{5,0,1,37},{5,0,0,5},{70,0,1,6},{127,0,1,63},{20,1,1,20}};
        for(j=0;j<sizeof cases/sizeof cases[0];j++) {
            memset(rec_model,255,sizeof rec_model);memset(SEQ,0,0x499);
            rec_model[0x458]=cases[j].loop?32:0;for(i=0;i<32;i++)rec_model[0x459+i]=(B)(i<16?32+i:i-16);
            memset(rec_chords,0,sizeof rec_chords);memset(live_mask,0,sizeof live_mask);rec_message=(T)cases[j].step;rec_no_loop=cases[j].no_loop;
            live(60,1,2);live(64,1,2);
            assert(rec_chords[0].dirty && rec_chords[0].count==2);
            rec_model[0x2c0+cases[j].at]=64;poly_rec_ui();
            assert(!rec_chords[0].dirty && rec_model[0x2c0+cases[j].at]==60 && rec_model[0x300+cases[j].at]==68);
            assert(SEQ[0x2c0+cases[j].at]==60 && SEQ[0x300+cases[j].at]==68);drain();
        }
        rec_message=0;rec_no_loop=0;rec_model[0x458]=0;
    }
    /* Scalar publication never overwrites holes or the saved source Sounds. */
    assert(poly_resolve(states,owners));
    for(i=0;i<sizeof before;i++){seed=seed*1664525u+1013904223u;before[i]=(B)(seed>>24);}
    memcpy(expected,before,sizeof before);memcpy(working,before,sizeof before);
    for(t=1;t<8;t++)if(owners[t]<t){
        T owner=owners[t],d=0x754+t*0x7c,s=0x754+owner*0x7c;
        memcpy(expected+2*t,before+2*owner,2);
        memcpy(expected+0x1c+t*0x8e,before+0x1c+owner*0x8e,142);
        memcpy(expected+d,before+s,100);expected[d+100]=before[s+100];
        for(j=104;j<123;j++)expected[d+j]=before[s+j];
    }
    poly_publish_end=8;poly_publish(working,owners);assert(!memcmp(working,expected,sizeof working));
    assert(working[0x754+0x7c+101]==before[0x754+0x7c+101]);
}
static void inactive_native(void)
{
    T result=0xfaceu,args[6]={0,(T)SEQ,(T)KIT,0,0,0},before,commands,i,event[20]={1,1,0,1};B pq[7];
    reset();projections=0;before=trig_calls;poly_seq_config.pending[0].event=123;
    assert(!poly_native(ST_NATIVE_TRIG,args,&result) && result==0xfaceu && trig_calls==before);
    assert(!poly_seq_config.pending[0].event);
    args[0]=(T)event;
    assert(!poly_native(ST_NATIVE_ENQUEUE,args,&result) && !queued);
    assert(!poly_native(ST_NATIVE_PUBLISH,args,&result) && !projections);
    /* Repeated OFF frames retain the bounded cache check, without commits,
     * queue commands, event allocation or working projections. */
    before=poly_seq_config.generation;commands=immediate_calls;
    for(i=0;i<1500;i++){poly_frame();assert(!poly_native(ST_NATIVE_PUBLISH,args,&result));}
    assert(poly_seq_config.generation==before && immediate_calls==commands && !allocations && !projections && !queued);
    /* A newly loaded PQ topology is recognized at the very first trig. */
    assert(poly_record_write(0,1,2));assert(poly_grouped());memcpy(pq,SEQ+0x21381,7);
    assert(poly_record_write(0,0,2));assert(!poly_grouped());
    memcpy(SEQ+0x21381,pq,7);args[0]=0;
    assert(poly_native(ST_NATIVE_TRIG,args,&result) && poly_grouped() && poly_owner_map[1]==0);
}
/* Host API 5: POLY narrows its native interest without groups, never dropping
 * IMMEDIATE (its private SYNC/CFG commands), and widens it with groups. */
static T interest_fn,interest_mask,interest_calls,interest_previous;
static void interest_mock(void (*fn)(void),unsigned int mask)
{interest_fn=(T)fn;interest_previous=interest_mask;interest_mask=mask;interest_calls++;}
static void page_view_mock(void (*fn)(void),unsigned int v){assert(fn==(void (*)(void))poly_native && v==0x401c9a9c);}
static void native_interest_changes(void)
{
    static struct st_machine_host_api services5;
    const T always=POLY_NATIVE_ALWAYS,grouped=POLY_NATIVE_GROUPED;B pq[7];
    services5=services;services5.version=5;services5.native_interest=interest_mock;
    reset();poly_host=&services5;poly_interest=0;interest_calls=0;
    poly_native_interest();
    assert(interest_calls==1 && interest_fn==(T)poly_native && interest_mask==always);
    assert(always&(1u<<ST_NATIVE_IMMEDIATE) && !(always&(1u<<ST_NATIVE_TYPE)) && !(always&grouped));
    poly_native_interest();assert(interest_calls==1);                         /* unchanged: no call */
    assert(poly_record_write(0,1,2) && poly_grouped() && interest_mask==(always|grouped|POLY_NATIVE_SHARED));
    assert(!(interest_mask&(1u<<ST_NATIVE_TYPE))); /* direct native type projection */
    assert((interest_mask&POLY_NATIVE_SHARED)==POLY_NATIVE_SHARED);
    *(B *)0x80002f50=65;*(B *)0x80002f51=1;*(B *)0x80002f52=2;
    /* 1.11.1: P.MOD keeps PUBLISH out of the mask, after a call with it that
     * has core 2.14.0 link the bridge (it never unlinks at run time). */
    T calls=interest_calls;
    assert(poly_mode_write(0,1) && !(interest_mask&((1u<<ST_NATIVE_PUBLISH)|(1u<<ST_NATIVE_MODULATION)|(1u<<ST_NATIVE_LFO)|(1u<<ST_NATIVE_OWNERS))));
    assert(interest_calls==calls+2 && interest_previous==(interest_mask|(1u<<ST_NATIVE_PUBLISH)));
    assert(poly_mode_write(0,0) && (interest_mask&(1u<<ST_NATIVE_PUBLISH)) && !(interest_mask&(1u<<ST_NATIVE_LFO)));
    assert(interest_calls==calls+3);
    memcpy(pq,SEQ+0x21381,7);
    assert(poly_record_write(0,0,2) && !poly_grouped() && interest_mask==always);
    assert(interest_calls==calls+4);
    assert(poly_record_write(8,1,2) && interest_mask==(always|grouped|POLY_NATIVE_SHARED));
    assert(poly_mode_write(8,1) && interest_mask==(always|grouped));
    assert(poly_record_write(8,0,2) && interest_mask==always);
    poly_host=&services;poly_interest=0;
}
/* Analog topologies and all event routes use the same production allocator. */
static void analog(void)
{
    B states[12]={0},owners[12],raw[7],saved[7],copy[256],decoded[12],modes[POLY_MODE_TRACKS];
    T t,v,i,result,args[6],event[20],time,commands,before;
    assert(poly_max_voices(8)==3 && poly_max_voices(9)==2 && !poly_max_voices(10) && !poly_max_voices(11));
    for(t=8;t<10;t++)for(v=2;v<=poly_max_voices(t);v++) {
        memset(states,0,sizeof states);states[t]=(B)(v+1);
        assert(poly_resolve(states,owners));
        for(i=1;i<v;i++)assert(owners[t+i]==t && poly_owner(owners,t+i)==t);
        record_encode(states,raw);assert(raw[1]==(t==9?0x59:v==2?0x5c:0x5e) && valid(raw));
        assert(poly_decode(raw,decoded,modes));assert(!memcmp(states,decoded,12) && !modes[t]);
        memcpy(copy+0x21,raw,7);poly_header_load(header,copy);assert(!memcmp(header+0x21,raw,7));
        header[0x27]^=1;assert(!valid(header+0x21));
        reset();*(B *)(0x80002f50u+t)=35;
        assert(poly_record_write(t,1,v));assert(poly_has_groups && poly_analog_active && poly_publish_end==t+v);
        assert(publishes==v-1);
        assert(poly_mode_write(t,1) && SEQ[0x21382]==0x54 && !poly_shared_mask && poly_lfo_map[t+1]==t+1);
        memcpy(copy+0x21,SEQ+0x21381,7);assert(poly_header_load(header,copy));
        assert(!memcmp(header+0x21,copy+0x21,7) && poly_decode(header+0x21,decoded,modes));
        assert(modes[t]==1 && !memcmp(states,decoded,12) && publishes==v-1);
        assert(poly_mode_write(t,0) && poly_lfo_map[t+1]==t && !memcmp(SEQ+0x21381,raw,7));
        for(i=t+1;i<t+v;i++)assert(*(B *)(0x80002f50u+i)==35 && !poly_sound_write_allowed(i));
        /* Same on-disk bytes as old Synfact; first TRIG loads them. */
        memcpy(saved,SEQ+0x21381,7);assert(poly_record_write(t,0,v));
        memcpy(SEQ+0x21381,saved,7);memset(event,0,sizeof event);event[0]=1;
        assert(poly_trig(t,SEQ,(T)KIT,0,event,&time)==event);
        assert(poly_sequence_enqueue(event,time) && queued==v);
        for(i=0;i<v;i++)assert(queue[i][2]==t+i && queue[i][18]==t+i);drain();
        for(i=0;i<v;i++) {
            T e[20]={1,1,t,2,0,0,60+i};poly_test_origin=2;native_immediate(e);
        }
        assert(queued==v);for(i=0;i<v;i++)assert(queue[i][2]==t+i);drain();
        for(i=0;i<v;i++) {
            T e[20]={1,2,t,2,0,0,60+i};poly_test_origin=1;native_immediate(e);
        }
        assert(queued==v);drain();
        {T e[20]={1,1,t,2,0,0,60};poly_test_origin=0;native_immediate(e);assert(queued==v);drain();}
        /* Preview at a held step, then matching releases. */
        *(T *)0x402d5aacu=0;{T e[20]={1,1,t,1,0,0,60};native_immediate(e);assert(queued==v);drain();
        e[1]=2;native_immediate(e);assert(queued==v);drain();}*(T *)0x402d5aacu=0xffffffffu;
        /* First-step statics are filled from the master as well. */
        assert(poly_trig(t,SEQ,(T)KIT,0,(T *)PREP_EVENT(t),&time));
        assert(poly_trig(t+1,SEQ,(T)KIT,0,(T *)PREP_EVENT(t+1),&time));
        assert(PREP_EVENT(t+1)[2]==t+1 && PREP_EVENT(t+1)[6]==64);
        /* Frame and publication never read/repair machine changes. UI does. */
        before=publishes;commands=immediate_calls;*(B *)(0x80002f50u+t)=37;
        for(i=0;i<1500;i++)poly_frame();assert(publishes==before && immediate_calls==commands);
        poly_tick(0);assert(publishes==before+v-1 && immediate_calls==commands+1);
        poly_tick(0);assert(immediate_calls==commands+1);
        /* Suspension keeps the PQ and restores each slave's saved Sound. */
        for(i=t;i<t+v;i++) {
            *(unsigned short *)(KIT+0x1550)=(unsigned short)(1u<<i);
            assert(poly_sync() && !poly_grouped() && !poly_analog_active && !memcmp(saved,SEQ+0x21381,7));
            assert(!poly_record_write(t,1,v));
            *(unsigned short *)(KIT+0x1550)=0;assert(poly_sync() && poly_owner_map[t+1]==t);
        }
        assert(poly_record_write(t,0,v));assert(SEQ[0x21382]==0x51 && !poly_grouped());
    }
    for(t=8;t<10;t++) {
        T vt[16]={0};reset();rec_track=t;assert(poly_record_write(t,1,2));
        *(T *)0x43bd8424u=1;*(T *)0x444e23ecu=0x46000100u;*(B *)(0x46000100u+0x169)=1;
        *(T *)0x444e23f4u=0x1234u;vt[0x28/4]=(T)rec_model_mock;*(T **)(PATTERN+(t+1)*0x70)=vt;
        memset(rec_model,255,sizeof rec_model);
        for(i=0;i<2;i++){T e[20]={1,1,t,2,0,0,60+i*4};poly_test_origin=2;native_immediate(e);}
        assert(rec_chords[t].dirty && rec_chords[t].count==2);rec_model[0x2c0]=64;poly_rec_ui();
        assert(!rec_chords[t].dirty && rec_model[0x2c0]==60 && rec_model[0x300]==68);
        assert(SEQ[t*0x499+0x2c0]==60 && SEQ[t*0x499+0x300]==68);drain();
    }
    /* CRC-valid malformed flags must fail independently of the checksum. */
    for(i=0;i<8;i++) {
        T crc=65535,j,k;memset(raw,0,7);raw[0]=0x50;raw[1]=(B)(0x58+i);
        for(j=0;j<5;j++){crc^=(T)raw[j]<<8;for(k=0;k<8;k++)crc=((crc<<1)^((crc&32768)?0x1021:0))&65535;}
        raw[5]=(B)(crc>>8);raw[6]=(B)crc;
        assert(valid(raw)==(i==0 || i==1 || i==4 || i==6));
    }
    memset(states,0,12);states[8]=3;states[9]=3;assert(!poly_resolve(states,owners));
    states[8]=4;assert(!poly_resolve(states,owners));
    for(t=10;t<12;t++){memset(states,0,12);states[t]=3;assert(!poly_resolve(states,owners));}
    memset(states,0,12);states[7]=3;assert(!poly_resolve(states,owners));
    reset();assert(!poly_record_write(10,1,2) && !poly_record_write(11,1,2));
    assert(!poly_record_write(8,1,4) && !poly_record_write(9,1,3));
    assert(poly_record_write(8,1,3) && !poly_record_write(9,1,2));
    assert(poly_record_write(8,0,3) && poly_record_write(9,1,2) && !poly_record_write(8,1,2));
    reset();assert(poly_record_write(8,1,3));*(unsigned short *)(KIT+0x1550)=1u<<9;
    assert(poly_sync() && !poly_grouped());assert(poly_record_write(0,1,2));
    assert(SEQ[0x21382]==0x5e && valid(SEQ+0x21381));
    *(unsigned short *)(KIT+0x1550)=0;assert(poly_sync() && poly_owner_map[10]==8 && poly_owner_map[1]==0);
    assert(poly_mode_write(0,1) && SEQ[0x21382]==0x53);
    assert(poly_mode_write(8,1) && SEQ[0x21382]==0x54);
    memcpy(saved,SEQ+0x21381,7);
    *(unsigned short *)(KIT+0x1550)=1u<<9;assert(poly_sync() && poly_owner_map[10]==10);
    assert(poly_mode_write(0,0) && SEQ[0x21382]==0x54);
    assert(memcmp(saved,SEQ+0x21381,7) && poly_decode(SEQ+0x21381,decoded,modes));
    assert(!modes[0] && modes[8]==1 && decoded[8]==4);
    *(unsigned short *)(KIT+0x1550)=0;assert(poly_sync() && poly_lfo_map[10]==10);
    memcpy(raw,SEQ+0x21381,7);raw[4]&=0xfcu;
    before=poly_crc(raw);raw[5]=(B)(before>>8);raw[6]=(B)before;
    assert(!valid(raw));   /* PT requires an analog group. */
    /* 84 is valid; 85+ and negative chord notes are omitted. */
    reset();assert(poly_record_write(8,1,3));
    SEQ[8*0x499+0x3c5]=80;SEQ[8*0x499+0x3c6]=68;SEQ[8*0x499+0x3c7]=69;
    assert(poly_trig(8,SEQ,(T)KIT,0,event,&time) && poly_sequence_enqueue(event,time));
    assert(queued==2 && queue[0][6]==80 && queue[1][6]==84);drain();
    assert(poly_chord_note(SEQ,SEQ,8,0,2,80)==-1);
    {T e[20]={1,1,8,2,0,0,80};poly_test_origin=0;native_immediate(e);assert(queued==2 && queue[1][6]==84);drain();}
    /* Analog TYPE never subscribes to digital per-track dispatch bits. */
    poly_native_interest();assert(!(poly_interest&0xff000000u));
    args[0]=0x80002f59u;assert(!poly_native(ST_NATIVE_TYPE,args,&result));
}

/* Distinct saved slave Sounds must survive, but never be chosen by a
 * retargeted keyboard/MIDI/chord/preview/first-step note. */
static void analog_event_sounds(void)
{
    T master,voices,k,pass,note,kind,e[20],time,sound,explicit_sound=(T)KIT+0x1580;
    for(master=8;master<=9;master++)for(voices=2;voices<=poly_max_voices(master);voices++) {
        reset();sound=(T)KIT+0x2a+master*0x123;
        for(k=8;k<=10;k++)KIT[0x2a+k*0x123+0xa2]=(B)(8+k-8);
        assert(poly_record_write(master,1,voices));
        for(pass=0;pass<3;pass++)for(k=0;k<voices;k++) {
            memset(e,0,sizeof e);e[0]=1;e[1]=1;e[2]=master;e[3]=2;e[6]=60+k;
            poly_test_origin=2;native_immediate(e);
            assert(queued==1 && queue[0][2]==master+k && queue[0][6]==60+k);
            assert(queue[0][10]==(k?sound:0));drain();
            e[1]=2;e[2]=master;e[18]=master;e[10]=0;native_immediate(e);
            assert(queued==1 && queue[0][2]==master+k);drain();
        }
        for(kind=1;kind<=2;kind++) {
            memset(e,0,sizeof e);e[0]=1;e[1]=1;e[2]=master;e[3]=kind;e[6]=60;
            *(T *)0x402d5aacu=0;poly_test_origin=0;native_immediate(e);
            assert(queued==voices);
            for(k=0;k<voices;k++)assert(queue[k][10]==(k?sound:0));drain();
        }
        /* Native sequencer mock also emits a null Sound, to cover fallback. */
        assert(poly_trig(master,SEQ,(T)KIT,0,e,&time) && poly_sequence_enqueue(e,time));
        for(k=0;k<voices;k++)assert(queue[k][10]==(k?sound:0));drain();
        assert(poly_trig(master,SEQ,(T)KIT,0,(T *)PREP_EVENT(master),&time));
        for(k=1;k<voices;k++)assert(PREP_EVENT(master+k)[10]==sound);
        /* Explicit/pool Sounds keep their native references; no forced kit fallback. */
        for(note=0;note<3;note++) {
            memset(e,0,sizeof e);e[10]=note==0?explicit_sound:0;e[11]=note==1?explicit_sound:0;
            poly_voice_target(e,master,1);
            assert(e[10]==(note==0?explicit_sound:note==1?0:sound));
            assert(e[11]==(note==1?explicit_sound:0));
        }
        for(k=8;k<=10;k++)assert(KIT[0x2a+k*0x123+0xa2]==8+k-8);
    }
    memset(e,0,sizeof e);poly_voice_target(e,0,1);assert(e[10]==(T)KIT+0x2a && !e[11]);
}

int main(void)
{
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    setbuf(stdout,0);
    void *ram=VirtualAlloc((void *)0x40000000u,0x08000000u,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    void *bus=VirtualAlloc((void *)0x80000000u,0x10000u,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(ram==(void *)0x40000000u && bus==(void *)0x80000000u);
    {struct st_machine_ui_api ui={6};struct st_smz_api api={3,&ui};
     struct st_machine_host_api h=services;
     ui.host=&services;assert(poly_initialize(&api));ui.version=7;assert(!poly_initialize(&api));
     h.version=8;h.native_interest=interest_mock;h.native_page_view=page_view_mock;
     ui.host=&h;assert(!poly_initialize(&api));}
    play_codec();unison_codec();play_modes();copy_on_change();topology();groups_and_notes();sequence_voices();half_images();mixed_voice_allocation();suppressed_live_releases();ui();recording_and_publication();inactive_native();native_interest_changes();analog();analog_event_sounds();digital_event_sounds();
    puts("PASS: analog event/Sound/UI regressions and 110592 mixed topology/mode/record cases; 108 POLY topologies, 2/3/4 voices, live/chord/sequence paths, stealing/off, rollback, CRC persistence, MIDI suspension, page/controls/slave guards, native interest by group state");
    return 0;
}
