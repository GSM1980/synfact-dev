/* SPDX-License-Identifier: GPL-2.0-or-later
 * EMAC operations: fractional, MACSR FILTER_MACSR (saturating). The C
 * versions serve the host tests and give the same bits. */
#ifndef FILTER_DSP_H
#define FILTER_DSP_H
typedef unsigned int u32;typedef int s32;typedef unsigned short u16;typedef short s16;typedef unsigned char u8;
#define FILTER_MACSR 0xa0
#define INLINE static inline __attribute__((always_inline))
#ifdef __mcoldfire__
INLINE s32 mul(s32 a,s32 b)
{s32 r;__asm__("mac.l %1,%2,%%acc0\n\tmovclr.l %%acc0,%0":"=r"(r):"r"(a),"r"(b):"cc");return r;}
/* 2ab, saturated (the scale factor of MAC has no effect on fractions) */
INLINE s32 mul2(s32 a,s32 b)
{s32 r;__asm__("mac.l %1,%2,%%acc0\n\tmac.l %1,%2,%%acc0\n\tmovclr.l %%acc0,%0":"=r"(r):"r"(a),"r"(b):"cc");return r;}
INLINE s32 mac2(s32 a,s32 b,s32 c,s32 d)
{s32 r;__asm__("mac.l %1,%2,%%acc0\n\tmac.l %3,%4,%%acc0\n\tmovclr.l %%acc0,%0":"=r"(r):"r"(a),"r"(b),"r"(c),"r"(d):"cc");return r;}
/* p=ab+cd, q=ef+gh */
#define MAC22(p,a,b,c,d,q,e,f,g,h) __asm__("mac.l %2,%3,%%acc0\n\tmac.l %6,%7,%%acc1\n\t" \
    "mac.l %4,%5,%%acc0\n\tmac.l %8,%9,%%acc1\n\tmovclr.l %%acc0,%0\n\tmovclr.l %%acc1,%1" \
    :"=&r"(p),"=r"(q):"r"(a),"r"(b),"r"(c),"r"(d),"r"(e),"r"(f),"r"(g),"r"(h):"cc")
#else
INLINE s32 sat48(long long v){return v>0x7fffffffll?0x7fffffff:v<-0x80000000ll?(s32)0x80000000:(s32)v;}
INLINE s32 mul(s32 a,s32 b){return sat48(((long long)a*b)>>31);}
INLINE s32 mul2(s32 a,s32 b){return sat48(((long long)a*b)>>30);}
INLINE s32 mac2(s32 a,s32 b,s32 c,s32 d){return sat48(((((long long)a*b)>>23)+(((long long)c*d)>>23))>>8);}
#define MAC22(p,a,b,c,d,q,e,f,g,h) do{s32 p_=mac2(a,b,c,d),q_=mac2(e,f,g,h);(p)=p_;(q)=q_;}while(0)
#endif
#endif
