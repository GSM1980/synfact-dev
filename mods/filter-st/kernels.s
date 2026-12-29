| SPDX-License-Identifier: GPL-2.0-or-later
| The filters' sample loops (AUDIO, ColdFire V4 EMAC). MACSR is FILTER_MACSR
| (signed, fractional, saturating) and the accumulators are 0 on entry and exit.
| Samples are Q31 in the buffer and x 1/8 inside, 18 dB of headroom.
        .text
        .equ    LIMIT,0x0fffffff

| output d0 (x 1/8) to Q31, saturated; a4 = LIMIT, a5 = -LIMIT
        .macro  STORE
        cmp.l   %a4,%d0
        bgt.w   21f
        cmp.l   %a5,%d0
        blt.w   22f
23:      asl.l   #3,%d0
        move.l  %d0,(%a0)+
        .subsection 1
21:      move.l  %a4,%d0
        bra.w   23b
22:      move.l  %a5,%d0
        bra.w   23b
        .previous
        .endm

| ---- state-variable filter ------------------------------------------------
| The trapezoidal SVF of FILTER-PLUS's filter_dsp.s (Digital Alchemy DSP),
| rearranged: with v3 = x - s2,
|   s1' = (2 a1 - 1) s1 + 2 a2 v3      v1 = (s1 + s1') / 2
|   t   = a2 s1 + a3 v3                v2 = s2 + t,  s2' = v2 + t
|   band = k v1;  notch = x - k v1;  high = x - k v1 - v2
| void filter_svf_*(s32 *buf,s32 *state,const s32 *coef)
|   coef: 2 a2, b1 = 2 a1 - 1, a2, a3, k / 2 (Q31), then what each adds per 8 frames
| d4 s1, d5 s2; d2 2 a2, d6 b1, d7 a2, a2 a3, a3 k/2
        .macro  SVF_FRAME out,in,raw
        move.l  (%a0),%d0
        .if     \in
        asr.l   #3,%d0
        .endif
        .ifc    \out,band
        sub.l   %d5,%d0
        mac.l   %d6,%d4,%acc0
        mac.l   %d7,%d4,%acc1
        mac.l   %d2,%d0,%acc0
        mac.l   %a2,%d0,%acc1
        mac.l   %a3,%d4,%acc2
        movclr.l %acc0,%d4
        movclr.l %acc1,%d3
        mac.l   %a3,%d4,%acc2
        add.l   %d3,%d5
        add.l   %d3,%d5
        movclr.l %acc2,%d0
        .else
        move.l  %d0,%d1
        sub.l   %d5,%d1
        mac.l   %d6,%d4,%acc0
        mac.l   %d7,%d4,%acc1
        mac.l   %d2,%d1,%acc0
        mac.l   %a2,%d1,%acc1
        mac.l   %a3,%d4,%acc2
        movclr.l %acc0,%d4
        movclr.l %acc1,%d3
        mac.l   %a3,%d4,%acc2
        add.l   %d3,%d5
        .ifc    \out,high
        sub.l   %d5,%d0
        .endif
        add.l   %d3,%d5
        movclr.l %acc2,%d1
        sub.l   %d1,%d0
        .endif
        .if     \raw
        move.l  %d0,(%a0)+
        .else
        STORE
        .endif
        .endm

        .macro  SVF name,out,in,raw
        .balignw 16,0x4e71
        .globl  \name
\name:  lea     -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movem.l 48(%sp),%a0-%a1
        movem.l (%a1),%d4-%d5
        movea.l 56(%sp),%a1
        movem.l (%a1),%d2/%d6-%d7/%a2-%a3
        movea.l #LIMIT,%a4
        movea.l #-LIMIT,%a5
        lea     128(%a0),%a6
        move.l  %a6,48(%sp)
1:      add.l   20(%a1),%d2
        add.l   24(%a1),%d6
        add.l   28(%a1),%d7
        adda.l  32(%a1),%a2
        adda.l  36(%a1),%a3
        lea     32(%a0),%a6
2:      SVF_FRAME \out,\in,\raw
        SVF_FRAME \out,\in,\raw
        cmpa.l  %a6,%a0
        bne     2b
        cmpa.l  48(%sp),%a0
        bne     1b
        movea.l 52(%sp),%a1
        movem.l %d4-%d5,(%a1)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea     44(%sp),%sp
        rts
        .endm

        SVF     filter_svf_band,band,1,0
        SVF     filter_svf_notch,notch,1,0
        SVF     filter_svf_high_first,high,1,1
        SVF     filter_svf_high_second,high,0,0

| ---- OB ladder ------------------------------------------------------------
| DigiFilter's ob1_vcf.c (Digital Alchemy DSP, after Simon Johansson's OB-1
| model): four trapezoidal one-poles in a zero-delay loop, the feedback
| through y4's linear estimate and the saturation T(y) = y - y c(y / KF).
| Rearranged so that the four stages accumulate side by side:
|   e  = g4r x + r (G^3 H s0 + G^2 H s1 + G H s2 + H s3),  H = 1 - G
|   u  = x - k T(e)
|   s0' = 2 G u + (1-2G) s0
|   s1' = 2 G^2 u + 2 G H s0 + (1-2G) s1
|   s2' = 2 G^3 u + 2 G^2 H s0 + 2 G H s1 + (1-2G) s2
|   s3' = 2 G^4 u + 2 G^3 H s0 + 2 G^2 H s1 + 2 G H s2 + (1-2G) s3
|   y4 = (s3 + s3') / 2,  y2 = (s1 + s1') / 2
| void filter_ladder4/2(s32 *buf,s32 *state,s32 *coef,u32 ramp)
| coef (Q31): E0..E3 g4r k/8 | 1-2G 2GH 2G^2H 2G^3H | G G^2 G^3 G^4, 14 words;
| then the 14 steps per 8 frames, used when ramp is not 0.
        .equ    KF,216090542            | 1.61 * 2^27
        .equ    KT,172872434            | 4/5 KF: T past the knee
        .equ    CA,1104630042           | z^2/3 - 2 z^4/15 in (8 y)^2
        .equ    CB,681844090
        .macro  LADDER_FRAME tap
        move.l  (%a0),%d0
        move.l  (%a1),%d1
        asr.l   #3,%d0
        mac.l   %d1,%d4,4(%a1),%d1,%acc0
        mac.l   %d1,%d5,8(%a1),%d1,%acc0
        mac.l   %d1,%d6,12(%a1),%d1,%acc0
        mac.l   %d1,%d7,16(%a1),%d1,%acc0
        mac.l   %d1,%d0,24(%a1),%a2,%acc0       | D
        mac.l   %a2,%d5,28(%a1),%a3,%acc1    | e1
        mac.l   %a2,%d6,%acc2
        movclr.l %acc0,%d1                      | e
        mac.l   %a2,%d7,%acc3
        cmp.l   #KF,%d1
        bgt.w   21f
        cmp.l   #-KF,%d1
        blt.w   22f
        move.l  %d1,%d2
        asl.l   #3,%d2
        mac.l   %d2,%d2,%acc0
        mac.l   %a3,%d4,32(%a1),%d3,%acc1    | e2
        mac.l   %a3,%d5,%acc2
        movclr.l %acc0,%d2                      | z^2
        msac.l  %a5,%d2,%acc0
        mac.l   %a3,%d6,36(%a1),%a3,%acc3    | e3
        mac.l   %d3,%d4,%acc2
        mac.l   %d3,%d5,%acc3
        movclr.l %acc0,%d3
        add.l   %a4,%d3
        mac.l   %d2,%d3,%acc0
        mac.l   %a3,%d4,40(%a1),%a3,%acc3    | G
        movclr.l %acc0,%d3                      | c
        msac.l  %d1,%d3,20(%a1),%d2,%acc0       | k / 8
        movclr.l %acc0,%d3
        add.l   %d3,%d1                         | T(e)
23:      mac.l   %d1,%d2,44(%a1),%d2,%acc0    | G^2
        .ifc    \tap,4
        move.l  %d7,%d3
        .else
        move.l  %d5,%d3
        .endif
        movclr.l %acc0,%d1
        asl.l   #3,%d1
        sub.l   %d1,%d0
        add.l   %d0,%d0                         | 2 u: |u| < 2^30
        mac.l   %a2,%d4,%acc0
        mac.l   %a3,%d0,48(%a1),%a3,%acc0    | G^3
        mac.l   %d2,%d0,52(%a1),%d2,%acc1    | G^4
        mac.l   %a3,%d0,%acc2
        mac.l   %d2,%d0,%acc3
        movclr.l %acc0,%d4
        movclr.l %acc1,%d5
        movclr.l %acc2,%d6
        movclr.l %acc3,%d7
        .ifc    \tap,4
        add.l   %d7,%d3
        .else
        add.l   %d5,%d3
        .endif
        cmp.l   #2*LIMIT,%d3
        bgt.w   24f
        cmp.l   #-2*LIMIT,%d3
        blt.w   25f
26:      asl.l   #2,%d3
        move.l  %d3,(%a0)+
        .subsection 1
21:      move.l  #KT,%d1
        bra.s   27f
22:      move.l  #-KT,%d1
27:      mac.l   %a3,%d4,32(%a1),%d3,%acc1
        mac.l   %a3,%d5,%acc2
        mac.l   %a3,%d6,36(%a1),%a3,%acc3
        mac.l   %d3,%d4,%acc2
        mac.l   %d3,%d5,%acc3
        mac.l   %a3,%d4,40(%a1),%a3,%acc3
        move.l  20(%a1),%d2
        bra.w   23b
24:      move.l  #2*LIMIT,%d3
        bra.w   26b
25:      move.l  #-2*LIMIT,%d3
        bra.w   26b
        .previous
        .endm

        .macro  LADDER name,tap
        .balignw 16,0x4e71
        .globl  \name
\name:  lea     -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movem.l 48(%sp),%a0-%a1
        movem.l (%a1),%d4-%d7
        movea.l 56(%sp),%a1
        movea.l #CA,%a4
        movea.l #CB,%a5
        lea     128(%a0),%a6
        move.l  %a6,48(%sp)
1:      tst.l   60(%sp)
        beq.w   3f
        movem.l (%a1),%d0-%d3
        add.l   56(%a1),%d0
        add.l   60(%a1),%d1
        add.l   64(%a1),%d2
        add.l   68(%a1),%d3
        movem.l %d0-%d3,(%a1)
        movem.l 16(%a1),%d0-%d3/%a2
        add.l   72(%a1),%d0
        add.l   76(%a1),%d1
        add.l   80(%a1),%d2
        add.l   84(%a1),%d3
        adda.l  88(%a1),%a2
        movem.l %d0-%d3/%a2,16(%a1)
        movem.l 36(%a1),%d0-%d3/%a2
        add.l   92(%a1),%d0
        add.l   96(%a1),%d1
        add.l   100(%a1),%d2
        add.l   104(%a1),%d3
        adda.l  108(%a1),%a2
        movem.l %d0-%d3/%a2,36(%a1)
3:      lea     32(%a0),%a6
2:      LADDER_FRAME \tap
        LADDER_FRAME \tap
        cmpa.l  %a6,%a0
        bne.w   2b
        cmpa.l  48(%sp),%a0
        bne.w   1b
        movea.l 52(%sp),%a1
        movem.l %d4-%d7,(%a1)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea     44(%sp),%sp
        rts
        .endm

        LADDER  filter_ladder4,4
        LADDER  filter_ladder2,2

| ---- two resonators -------------------------------------------------------
| void filter_pair(const s32 *dx,s32 *out,s32 *state,const s32 *coef)
| y = g dx + 2 n1 y1 + n2 y2 for two bands, both added to out[32]. The band-pass
| of Filter-FX's bank as a direct form: its zeros, x[n] - x[n-2], are common to
| every band and come ready in dx.
| state: ya1 ya2 yb1 yb2; coef: gA n1A n2A gB n1B n2B, then the steps per 8 frames
        .macro  PAIR_FRAME ya1,ya2,yb1,yb2
        mac.l   %d6,%d0,%acc0
        mac.l   %a3,%d0,(%a0)+,%d0,%acc1
        mac.l   %d7,\ya1,%acc0
        mac.l   %d7,\ya1,%acc0
        mac.l   %a4,\yb1,%acc1
        mac.l   %a4,\yb1,%acc1
        mac.l   %a2,\ya2,%acc0
        mac.l   %a5,\yb2,%acc1
        movclr.l %acc0,\ya2
        movclr.l %acc1,\yb2
        move.l  \ya2,%d1
        add.l   \yb2,%d1
        add.l   %d1,(%a1)+
        .endm
        .balignw 16,0x4e71
        .globl  filter_pair
filter_pair:
        lea     -44(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 56(%sp),%a1
        movem.l (%a1),%d2-%d5
        movea.l 60(%sp),%a6
        movem.l (%a6),%d6-%d7/%a2-%a5
        movem.l 48(%sp),%a0-%a1
        lea     128(%a1),%a6
        move.l  %a6,48(%sp)
        move.l  (%a0)+,%d0
1:      movea.l 60(%sp),%a6
        add.l   24(%a6),%d6
        add.l   28(%a6),%d7
        adda.l  32(%a6),%a2
        adda.l  36(%a6),%a3
        adda.l  40(%a6),%a4
        adda.l  44(%a6),%a5
        lea     32(%a1),%a6
2:      PAIR_FRAME %d2,%d3,%d4,%d5
        PAIR_FRAME %d3,%d2,%d5,%d4
        cmpa.l  %a6,%a1
        bne.s   2b
        cmpa.l  48(%sp),%a1
        bne.s   1b
        movea.l 56(%sp),%a1
        movem.l %d2-%d5,(%a1)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea     44(%sp),%sp
        rts

| ---- COMB's loop ------------------------------------------------------------
| void filter_comb(s32 *buf,s32 *line,s32 *state,const s32 *c,const s32 *step,u32 p)
|   y = in + soft(h0 r1 + h1 (r + r2)),  r the line at c[0], Hermite
|   soft(v) = v - v^3 / 8 up to its top, 1.089 at 1.633, and that beyond
| buf holds the input x 1/8 and leaves the output, 32 samples. p, where the block
| is written, is a multiple of 32; the line's first four words are written again
| after its end, so the four read are always together.
|   c: the oldest word read (Q16, modulo the line), h0, h1; step: the first per
|   sample, the others per 8. State: r1, r2.
| a0 buf, a1 line, a3 the table, a6 step; d7 position, d2 h0, d3 h1, d4 r1, d5 r2, d6 p
        .equ    KNEE,0x1a20bd70            | 1.633
        .equ    TOP,0x116b28f5             | 1.089
        .macro  COMB_FRAME
        add.l   (%a6),%d7
        move.l  %d7,%d1
        move.l  %d7,%d0
        swap    %d1
        and.l   #1023,%d1
        lsr.l   #4,%d0
        lea     (%a1,%d1.l*4),%a5
        and.l   #0xff0,%d0
        lea     (%a3,%d0.l),%a4
        move.l  (%a5)+,%d0
        move.l  (%a4)+,%d1
        mac.l   %d0,%d1,(%a5)+,%d0,%acc0
        move.l  (%a4)+,%d1
        mac.l   %d0,%d1,(%a5)+,%d0,%acc0
        move.l  (%a4)+,%d1
        mac.l   %d0,%d1,(%a5)+,%d0,%acc0
        move.l  (%a4)+,%d1
        mac.l   %d0,%d1,%acc0
        movclr.l %acc0,%d0
        mac.l   %d4,%d2,%acc0
        add.l   %d0,%d5
        mac.l   %d5,%d3,%acc0
        move.l  %d4,%d5
        move.l  %d0,%d4
        movclr.l %acc0,%d0
        cmp.l   #KNEE,%d0
        bgt.w   31f
        cmp.l   #-KNEE,%d0
        blt.w   32f
        move.l  %d0,%d1
        asl.l   #2,%d1
        mac.l   %d1,%d1,%acc0
        movclr.l %acc0,%d1
        asr.l   #1,%d1
        mac.l   %d0,%d1,%acc0
        movclr.l %acc0,%d1
        sub.l   %d1,%d0
33:      add.l   (%a0),%d0
        cmp.l   #LIMIT,%d0
        bgt.w   34f
        cmp.l   #-LIMIT,%d0
        blt.w   35f
36:      move.l  %d0,(%a1,%d6.l*4)
        cmp.l   #4,%d6
        bcs.w   37f
38:      asl.l   #3,%d0
        addq.l  #1,%d6
        move.l  %d0,(%a0)+
        .subsection 1
31:      move.l  #TOP,%d0
        bra.w   33b
32:      move.l  #-TOP,%d0
        bra.w   33b
34:      move.l  #LIMIT,%d0
        bra.w   36b
35:      move.l  #-LIMIT,%d0
        bra.w   36b
37:      lea     4096(%a1),%a4
        move.l  %d0,(%a4,%d6.l*4)
        bra.w   38b
        .previous
        .endm
        .balignw 16,0x4e71
        .globl  filter_comb
filter_comb:
        lea     -48(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movem.l 52(%sp),%a0-%a2
        movem.l (%a2),%d4-%d5
        movea.l 64(%sp),%a5
        movem.l (%a5),%d1-%d3
        move.l  %d1,%d7
        movea.l 68(%sp),%a6
        move.l  72(%sp),%d6
        lea     filter_hermite,%a3
1:      add.l   4(%a6),%d2
        add.l   8(%a6),%d3
        lea     32(%a0),%a2
2:      COMB_FRAME
        COMB_FRAME
        cmpa.l  %a2,%a0
        bne.w   2b
        moveq   #31,%d0
        and.l   %d6,%d0
        bne.w   1b
        movea.l 60(%sp),%a2
        movem.l %d4-%d5,(%a2)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea     48(%sp),%sp
        rts

| ---- BASE/WDTH's Q ---------------------------------------------------------
| One or two band-pass filters added to the signal: y = x + sum m (s1 + s1').
| The same SVF as above with its second state written as s2' = s2 + g (s1 + s1'):
|   s1' = b1 s1 + 2 a2 (x - s2)
| void filter_width1/2(s32 *buf,s32 *state,const s32 *coef,const s32 *step)
|   coef: b1 = 2 a1 - 1, 2 a2, g, m of the first filter, then of the second;
|   step: what each adds per 8 frames. State: s1, s2 of each.
        .macro  STORE_IMMEDIATE
        cmp.l   #LIMIT,%d0
        bgt.w   21f
        cmp.l   #-LIMIT,%d0
        blt.w   22f
23:      asl.l   #3,%d0
        move.l  %d0,(%a0)+
        .subsection 1
21:      move.l  #LIMIT,%d0
        bra.w   23b
22:      move.l  #-LIMIT,%d0
        bra.w   23b
        .previous
        .endm

| A: d4 s1, d5 s2, d2 b1, d3 2 a2, a1 g, a2 m; B: d6 d7, a3 a4 a5 a6
        .macro  WIDTH2_FRAME
        move.l  (%a0),%d0
        mac.l   %d2,%d4,%acc0
        asr.l   #3,%d0
        mac.l   %a1,%d4,%acc1
        move.l  %d0,%d1
        mac.l   %a2,%d4,%acc2
        sub.l   %d5,%d1
        mac.l   %a5,%d6,%acc3
        mac.l   %d3,%d1,%acc0
        move.l  %d0,%d1
        mac.l   %a6,%d6,%acc2
        sub.l   %d7,%d1
        movclr.l %acc0,%d4
        mac.l   %a3,%d6,%acc0
        mac.l   %a4,%d1,%acc0
        mac.l   %a1,%d4,%acc1
        mac.l   %a2,%d4,%acc2
        movclr.l %acc0,%d6
        movclr.l %acc1,%d1
        mac.l   %a5,%d6,%acc3
        mac.l   %a6,%d6,%acc2
        add.l   %d1,%d5
        movclr.l %acc3,%d1
        add.l   %d1,%d7
        movclr.l %acc2,%d1
        add.l   %d1,%d0
        STORE_IMMEDIATE
        .endm

        .balignw 16,0x4e71
        .globl  filter_width2
filter_width2:
        lea     -84(%sp),%sp
        movem.l %d2-%d7/%a2-%a6,(%sp)
        movea.l 100(%sp),%a0                    | the steps, beside the stack pointer
        movem.l (%a0),%d0-%d7
        movem.l %d0-%d7,44(%sp)
        movea.l 92(%sp),%a0
        movem.l (%a0),%d4-%d7
        movea.l 96(%sp),%a0
        movem.l (%a0),%d2-%d3/%a1-%a6
        movea.l 88(%sp),%a0
        moveq   #127,%d0
        addq.l  #1,%d0
        add.l   %a0,%d0
        move.l  %d0,80(%sp)
1:      add.l   44(%sp),%d2
        add.l   48(%sp),%d3
        adda.l  52(%sp),%a1
        adda.l  56(%sp),%a2
        adda.l  60(%sp),%a3
        adda.l  64(%sp),%a4
        adda.l  68(%sp),%a5
        adda.l  72(%sp),%a6
        moveq   #32,%d0
        add.l   %a0,%d0
        move.l  %d0,76(%sp)
2:      WIDTH2_FRAME
        WIDTH2_FRAME
        cmpa.l  76(%sp),%a0
        bne     2b
        cmpa.l  80(%sp),%a0
        bne     1b
        movea.l 92(%sp),%a0
        movem.l %d4-%d7,(%a0)
        movem.l (%sp),%d2-%d7/%a2-%a6
        lea     84(%sp),%sp
        rts

| d4 s1, d5 s2, d2 b1, d3 2 a2, d6 g, d7 m; a1 steps, a2 this 8 frames' end, a3 the end
        .macro  WIDTH1_FRAME
        move.l  (%a0),%d0
        mac.l   %d2,%d4,%acc0
        asr.l   #3,%d0
        mac.l   %d6,%d4,%acc1
        move.l  %d0,%d1
        mac.l   %d7,%d4,%acc2
        sub.l   %d5,%d1
        mac.l   %d3,%d1,%acc0
        movclr.l %acc0,%d4
        mac.l   %d6,%d4,%acc1
        mac.l   %d7,%d4,%acc2
        movclr.l %acc1,%d1
        add.l   %d1,%d5
        movclr.l %acc2,%d1
        add.l   %d1,%d0
        STORE_IMMEDIATE
        .endm

        .balignw 16,0x4e71
        .globl  filter_width1
filter_width1:
        lea     -32(%sp),%sp
        movem.l %d2-%d7/%a2-%a3,(%sp)
        movea.l 40(%sp),%a1
        movem.l (%a1),%d4-%d5
        movea.l 44(%sp),%a1
        movem.l (%a1),%d2-%d3/%d6-%d7
        movea.l 36(%sp),%a0
        movea.l 48(%sp),%a1
        lea     128(%a0),%a3
1:      add.l   (%a1),%d2
        add.l   4(%a1),%d3
        add.l   8(%a1),%d6
        add.l   12(%a1),%d7
        lea     32(%a0),%a2
2:      WIDTH1_FRAME
        WIDTH1_FRAME
        cmpa.l  %a2,%a0
        bne     2b
        cmpa.l  %a3,%a0
        bne     1b
        movea.l 40(%sp),%a1
        movem.l %d4-%d5,(%a1)
        movem.l (%sp),%d2-%d7/%a2-%a3
        lea     32(%sp),%sp
        rts
