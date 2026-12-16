/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's line generator (gen.h). Original code; the behaviour it aims
 * for (a hypnotic 303 line that circles its root, with accents and slides,
 * and a mutation that keeps most of it) was inspired by Iftah's "Sting".
 */
#include "gen.h"
#define MAX_NOTES 48u
unsigned int acid_gen_random(unsigned int *seed)
{
    unsigned int x=*seed?*seed:0x2545f491u;
    x^=x<<13;x^=x>>17;x^=x<<5;*seed=x;return x;
}
/* 0..n-1 */
static unsigned int below(unsigned int *seed,unsigned int n)
{return n?(acid_gen_random(seed)>>8)%n:0;}
/* true with chance p/128 (p 0..128) */
static int chance(unsigned int *seed,unsigned int p)
{return below(seed,128u)<p;}
static int pitch_class(int n){n%=12;return n<0?n+12:n;}
static int in_scale(const struct acid_gen_scale *s,int n)
{return (int)((s->mask>>pitch_class(n-s->root))&1u);}
void acid_gen_default_scale(struct acid_gen_scale *s,int track_note)
{
    if(s->mask&0xfffu){s->mask&=0xfffu;s->mask|=1u;s->root=pitch_class(s->root);return;}
    s->mask=0x5adu;                      /* natural minor: 0 2 3 5 7 8 10 */
    s->root=pitch_class(track_note);
}
int acid_gen_root(const struct acid_gen_scale *s,int track_note)
{
    int d=pitch_class(s->root-track_note),n;
    n=d<=6?track_note+d:track_note+d-12;
    if(n<0)n+=12;
    if(n>127)n-=12;
    return n;
}
static unsigned int span_of(const struct acid_gen_params *p)
{unsigned int r=p->range>127u?127u:p->range;return (r*24u+63u)/127u;}
/* The notes a line may use, low to high: the scale from a fourth below the
 * root (when the range reaches an octave) to root + span. */
static unsigned int notes_of(int *out,int root,const struct acid_gen_scale *s,unsigned int span)
{
    int n,low=root-(span>=12u?5:0),high=root+(int)span;unsigned int count=0;
    for(n=low;n<=high && count<MAX_NOTES;n++)if(n>=0 && n<=127 && in_scale(s,n))out[count++]=n;
    if(!count)out[count++]=root;
    return count;
}
static unsigned int nearest(const int *notes,unsigned int count,int n)
{
    unsigned int i,best=0;int d,bd=1000;
    for(i=0;i<count;i++){d=notes[i]-n;if(d<0)d=-d;if(d<bd){bd=d;best=i;}}
    return best;
}
/* A note for a fresh step: the root most often, then its fifth and octave,
 * then the notes close to the last one; a repeat of the last note is
 * favoured, which keeps a line hypnotic. */
static int pick(const int *notes,unsigned int count,int root,int last,unsigned int *seed)
{
    unsigned int w[MAX_NOTES],i,total=0,r;int d,dl;
    for(i=0;i<count;i++){
        d=notes[i]-root;dl=notes[i]-last;if(dl<0)dl=-dl;
        w[i]=d==0?24u:d==7 || d==12?5u:d==-2 || d==3 || d==10?3u:2u;
        if(dl<=3)w[i]+=2u;
        if(notes[i]==last)w[i]+=3u;
        total+=w[i];
    }
    r=below(seed,total);
    for(i=0;i<count;i++){if(r<w[i])return notes[i];r-=w[i];}
    return root;
}
static int jump(int note,const struct acid_gen_params *p,unsigned int *seed)
{
    if(!chance(seed,(p->octave>127u?127u:p->octave)/2u))return note;
    if(below(seed,4u))note+=12;else note-=12;
    if(note>127)note-=24;
    if(note<0)note+=24;
    return note;
}
/* Metric weights (Q7) by position in the beat: the beat itself, then the
 * offbeat 8th, then the 16ths in between. */
static const unsigned char trig_weight[4]={176,104,144,96};
static const unsigned char accent_weight[4]={176,88,136,88};
static unsigned int scaled(unsigned int p,unsigned int w)
{p=p>127u?127u:p;p=p*w/128u;return p>128u?128u:p;}
void acid_gen_normalize(struct acid_line *line)
{
    unsigned int s,n=line->length,prev;
    if(n>ACID_GEN_STEPS)n=line->length=ACID_GEN_STEPS;
    for(s=0;s<n;s++){
        line->trig[s]=line->trig[s]?1:0;
        if(line->note[s]>127u)line->note[s]=127u;
        if(!line->trig[s])line->accent[s]=line->slide[s]=0;
        line->accent[s]=line->accent[s]?1:0;
        prev=s?s-1:n-1;
        line->slide[s]=line->slide[s] && n>1 && line->trig[prev]?1:0;
    }
}
static void fresh_step(struct acid_line *l,unsigned int s,const int *notes,unsigned int count,
                       int root,int last,const struct acid_gen_params *p,unsigned int *seed)
{
    l->note[s]=(unsigned char)jump(pick(notes,count,root,last,seed),p,seed);
    l->accent[s]=(unsigned char)chance(seed,scaled(p->accent,accent_weight[s&3u]));
    l->slide[s]=(unsigned char)chance(seed,p->slide>127u?127u:p->slide);
}
/* One change to step s of l, the kind chosen at random. */
static void change(struct acid_line *l,unsigned int s,const int *notes,unsigned int count,
                   int root,const struct acid_gen_params *p,unsigned int *seed)
{
    unsigned int kind=below(seed,100u),i;int last=l->note[s?s-1:l->length-1];
    if(kind<40u){
        if(!l->trig[s] || below(seed,4u)==0){
            fresh_step(l,s,notes,count,root,last,p,seed);
            if(!l->trig[s])l->trig[s]=(unsigned char)chance(seed,p->density);
            return;
        }
        /* a neighbour in the scale: one or two degrees, or the octave */
        i=nearest(notes,count,l->note[s]);
        switch(below(seed,5u)){
        case 0:if(i+1u<count)i++;break;
        case 1:if(i)i--;break;
        case 2:if(i+2u<count)i+=2u;break;
        case 3:if(i>=2u)i-=2u;break;
        default:l->note[s]=(unsigned char)jump(notes[i],p,seed);return;
        }
        l->note[s]=(unsigned char)notes[i];
    }else if(kind<60u){
        if(l->trig[s]){if(!chance(seed,p->density))l->trig[s]=0;}
        else if(chance(seed,scaled(p->density,trig_weight[s&3u]))){
            l->trig[s]=1;fresh_step(l,s,notes,count,root,last,p,seed);}
    }else if(kind<80u)l->accent[s]=(unsigned char)chance(seed,scaled(p->accent,accent_weight[s&3u]));
    else l->slide[s]=(unsigned char)chance(seed,p->slide>127u?127u:p->slide);
}
static void keep_one(struct acid_line *l,int root,unsigned int density)
{
    unsigned int s;
    if(!density || !l->length)return;
    for(s=0;s<l->length;s++)if(l->trig[s])return;
    l->trig[0]=1;l->note[0]=(unsigned char)root;
}
void acid_gen_generate(struct acid_line *out,unsigned int length,int track_note,
                       const struct acid_gen_scale *scale,const struct acid_gen_params *p,
                       unsigned int *seed)
{
    struct acid_gen_scale s=*scale;int notes[MAX_NOTES],root,last;
    unsigned int count,cell,i,step;
    for(i=0;i<ACID_GEN_STEPS;i++)out->trig[i]=out->note[i]=out->accent[i]=out->slide[i]=0;
    out->length=0;
    if(!length || length>ACID_GEN_STEPS)return;
    if(track_note<0)track_note=0;
    if(track_note>127)track_note=127;
    acid_gen_default_scale(&s,track_note);
    root=acid_gen_root(&s,track_note);
    count=notes_of(notes,root,&s,span_of(p));
    out->length=length;
    /* A 16-step cell, repeated over longer tracks with some variation; a
     * track that is not a multiple of 16 gets one long cell. */
    cell=length<=ACID_GEN_CELL || length%ACID_GEN_CELL?length:ACID_GEN_CELL;
    last=root;
    for(step=0;step<cell;step++){
        out->trig[step]=(unsigned char)(p->density && (step==0 ||
            chance(seed,scaled(p->density,trig_weight[step&3u]))));
        out->note[step]=(unsigned char)root;
        if(!out->trig[step])continue;
        fresh_step(out,step,notes,count,root,last,p,seed);
        if(step==0 && below(seed,3u))out->note[0]=(unsigned char)root; /* start on the root */
        last=out->note[step];
    }
    for(step=cell;step<length;step++){
        out->trig[step]=out->trig[step%cell];out->note[step]=out->note[step%cell];
        out->accent[step]=out->accent[step%cell];out->slide[step]=out->slide[step%cell];
        if(chance(seed,(p->mutate>127u?127u:p->mutate)/3u))change(out,step,notes,count,root,p,seed);
    }
    keep_one(out,root,p->density);
    acid_gen_normalize(out);
}
void acid_gen_mutate(struct acid_line *line,int track_note,const struct acid_gen_scale *scale,
                     const struct acid_gen_params *p,unsigned int *seed)
{
    struct acid_gen_scale s=*scale;int notes[MAX_NOTES],root;unsigned int count,step,amount;
    if(!line->length || line->length>ACID_GEN_STEPS)return;
    if(track_note<0)track_note=0;
    if(track_note>127)track_note=127;
    acid_gen_default_scale(&s,track_note);
    root=acid_gen_root(&s,track_note);
    count=notes_of(notes,root,&s,span_of(p));
    amount=(p->mutate>127u?127u:p->mutate)/2u;
    for(step=0;step<line->length;step++)
        if(chance(seed,amount))change(line,step,notes,count,root,p,seed);
    keep_one(line,root,p->density);
    acid_gen_normalize(line);
}
