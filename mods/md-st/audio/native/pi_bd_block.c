/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_bd_block.c - PI-BD's bd_block, word for word mdkit's (mdkit/src/pi/bd/
 * mdkit_pi_bd.c), with the generated helpers. What changes:
 * - The three delay lines are 512 words each (0x135600 + 0x200 i), so a pointer's
 *   step of 1 is base | ((p + 1) & 0x1ff): mdkit_pi_bd_modal_wrap(p, 1, 511).
 * - A word written from an accumulator is taken once (mdkit takes it up to three
 *   times); the input and the branch filters keep their accumulators (A0 carries).
 * - The delay writes: a word of three products is mdkit's mpy, mac, mac (or sub) as
 *   one exact sum, x K + fb (u + v) or x K + fb (u - v) (md_acc_word2: v may be 25
 *   bits). The order of the three stores (p2, p1, p0) is mdkit's.
 * - The feedback loop: a is a sum of words (no product): its word is the limited sum;
 *   b is mpy 0x59999a, x0 less mpy 0x400000, old plus mac 0x400000, new, one exact sum
 *   0x59999a x0 + 0x400000 (new - old); the output's word is limit(4 (w + x0)).
 * Included by the generated voice in place of the function (tools/md_port.py,
 * NATIVE). tests/test_md_st.py compares every word.
 */
#define BD_NEXT(p) (((p) & ~0x1ffu) | (((p) + 1u) & 0x1ffu))

#if defined(MD_PI_BODY_QUARTER) && defined(MD_AP_STRUCT)
/* The feedback delay retains the high sixteen bits of each 24-bit word. */
typedef int16_t md_bd_delay_word __attribute__((may_alias));
static inline md_bd_delay_word md_bd_pack_delay(int32_t value)
{
    return (md_bd_delay_word)(md_q6_double_twice(value + 8192) >> 16);
}
static void bd_block(mdkit_pi_bd *s)
{
    mdkit_pi_bd_modal *c = &s->body;
    uint32_t *w = c->work, *y = c->fraction;
    int32_t delayed[3][8], source[8];
    static const unsigned duration[3] = {62,65,83};
    int32_t bus[8], drive[8];
    const uint32_t attack = s->attack;
    s->attack = mdkit_acc_to_word(mdkit_mpy(attack, 0x7c28f6));
    uint64_t tune = mdkit_add(mdkit_mpy(s->tension, attack), mdkit_from24(0x400000));
    tune = mdkit_asl(mdkit_mpy(mdkit_acc_to_word(tune), s->pitch), 1);
    y[0xfe] = mdkit_acc_to_word(tune);
    md_quarter_excitation(c, &s->phase_hi, &s->phase_lo, mdkit_asr(tune, 22), 0x142859, bus);
    const uint32_t index = mdkit_acc_to_word(mdkit_mpy(0x42, s->decay));
    const int32_t coupling = md_s(mdkit_pi_bd_modal_x(c, 0x142b49 + index));
    const int32_t cross = md_mul_shift_exact(coupling, 0x5a827a, 23);
    const int32_t hammer = md_s(s->hammer), damp = md_s(s->damp);
    const int32_t h2=md_sat(2*hammer-md_mul_shift_exact(hammer,hammer,23));
    const int32_t d2=md_sat(2*damp-md_mul_shift_exact(damp,damp,23));
    const int32_t h=MD_EX(md_sat(2*h2-md_mul_shift_exact(h2,h2,23)));
    const int32_t d=MD_EX(md_sat(2*d2-md_mul_shift_exact(d2,d2,23)));
    int32_t input = (int32_t)((uint32_t)md_s(s->excitation_filter) << 6);
    for (unsigned j = 0; j < 8; ++j) {
        const int32_t x = bus[j];
        source[j] = md_sat(input >> 6);
        drive[j] = MD_EX(source[j]);
        input += md_ar1s(h, MD_EY(x - source[j])) + (int32_t)(j & 1u);
    }
    s->excitation_filter = md_w24(md_sat(input >> 6));
    md_bd_delay_word *ring[3];
    unsigned position[3];
    for (unsigned k=0; k<3; ++k) {
        ring[k] = (md_bd_delay_word *)(void *)s->delay + ((s->delay_pointer[k] - 0x135600u) & ~0x1ffu);
        position[k] = s->delay_pointer[k] & 0x1ffu;
        unsigned read=position[k]-duration[k];
        int32_t tail = (int32_t)((uint32_t)md_s(s->delay_filter[k]) << 6);
        for (unsigned j=0; j<8; ++j) {
            const int32_t a=md_sat(tail >> 6);
            delayed[k][j]=a;
            tail += md_ar1s(d, MD_EY(((int32_t)ring[k][read++ & 511] * 256) - a)) + (int32_t)(j & 1u);
        }
        s->delay_filter[k]=md_w24(md_sat(tail >> 6));
    }
    int32_t previous = md_s(s->feedback_prev), feedback = md_s(s->feedback_hi);
    for (unsigned j=0; j<8; ++j) {
        const int32_t x = source[j], middle = delayed[1][j], last = delayed[2][j];
        const int32_t shared = md_ar1(x, 0x51eb8);
        ring[2][(position[2]+j)&511] = md_bd_pack_delay(shared + md_ar1(coupling, delayed[0][j]));
        ring[1][(position[1]+j)&511] = md_bd_pack_delay(shared + md_ar1(cross, middle + last));
        ring[0][(position[0]+j)&511] = md_bd_pack_delay(shared + md_ar1(cross, last - middle));
        const int32_t now = md_sat(last - middle + delayed[0][j]);
        bus[j] = md_sat((x+feedback)*4);
        feedback = md_acc_word2(0x1ebb99, feedback, 0x700000, now - previous);
        feedback = md_s((uint32_t)feedback);
        previous = now;
    }
    for (unsigned k=0; k<3; ++k) s->delay_pointer[k] = (s->delay_pointer[k] & ~0x1ffu) | ((position[k]+8)&511);
    s->feedback_hi = md_w24(feedback);
    s->feedback_prev = md_w24(previous);
    const uint32_t tune_key = y[0xfe] >> 13;
    if (!s->quarter_key[0] || s->quarter_key[1] != tune_key || s->quarter_key[2] != s->decay) {
        mdkit_pi_bd_modal_coefficients(c, y[0xfe], s->decay, 0x142279, 0x142289);
        md_quarter_prepare(c, s->quarter_coefficients);
        s->quarter_key[0] = 1u;
        s->quarter_key[1] = tune_key;
        s->quarter_key[2] = s->decay;
    }
    md_quarter_modes(c, s->quarter_coefficients, drive, bus);
    int32_t carry=md_s(w[0x7f]);
    for (unsigned j=0; j<8; ++j) {
        const int32_t value=bus[j];
        const int32_t difference=value-carry;
#ifdef MD_PI_AIR
        #if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        const int32_t edge=(difference >> 3)*MD_PI_AIR;
#endif
#if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        s->block[4*j]=(uint32_t)(md_sat(carry+(difference>>2)+edge));
#endif
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        s->block[4*j+1] = (uint32_t)(carry + (difference >> 2) + (difference >> 4));
#else
        s->block[4*j+1]=(uint32_t)(md_sat(((carry+value)>>1)-edge));
#endif
#if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        s->block[4*j+2]=(uint32_t)(md_sat(value-((difference+3)>>2)-edge));
#endif
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        s->block[4*j+3] = (uint32_t)md_sat(value + (difference >> 3));
#else
        s->block[4*j+3]=(uint32_t)(md_sat(value+edge));
#endif
#else
        s->block[4*j]=md_w24(carry+(difference>>2));
        s->block[4*j+1]=md_w24((carry+value)>>1);
        s->block[4*j+2]=md_w24(value-((difference+3)>>2));
        s->block[4*j+3]=md_w24(value);
#endif
        carry=value;
    }
    w[0x7f]=md_w24(carry);
}
#else
static void bd_block(mdkit_pi_bd *s) {
  mdkit_pi_bd_modal *c = &s->body;
  uint32_t *w = c->work, *y = c->fraction;
  uint32_t delayed[3][32];
  uint32_t old = s->attack;
  s->attack = mdkit_acc_to_word(mdkit_mpy(old, 0x7c28f6));
  uint64_t a = mdkit_add(mdkit_mpy(s->tension, old), mdkit_from24(0x400000));
  a = mdkit_asl(mdkit_mpy(mdkit_acc_to_word(a), s->pitch), 1);
  y[0xfe] = mdkit_acc_to_word(a);
  mdkit_pi_bd_modal_excitation(c, &s->phase_hi, &s->phase_lo, mdkit_asr(a, 22), 0x142859);
  const uint32_t idx = mdkit_acc_to_word(mdkit_mpy(0x42, s->decay));
  const uint32_t coupling = mdkit_pi_bd_modal_x(c, 0x142b49 + idx);
  const uint32_t feedback = mdkit_acc_to_word(mdkit_mpy(coupling, 0x5a827a));
  const int32_t CP = md_s(coupling), FB = md_s(feedback), H = md_s(s->hammer), D = md_s(s->damp);
  w[0xfb] = coupling;
  w[0xfc] = feedback;

  /* the input (branch 0 only) and the three delay branches */
#ifdef MD_AP_ACC
  /* MD_AP_ACC: each branch's one-pole as one word, floor(acc / 2^18), stepped by the EMAC's
   * read and a unit every other sample: the same words as md_acc with the read's half units
   * (native/pi_delays.c says why). The hammer filter stays exact (-76 dBFS with the read)
   * but under MD_AP_STRUCT, where it takes the same form. */
  {
    static const unsigned stride[3] = {0x10b, 0xff, 0xb5};
#ifdef MD_AP_STRUCT
    int32_t input = (int32_t)((uint32_t)md_s(s->excitation_filter) << 6);
    for (unsigned i = 0; i < 32; ++i) {
      const int32_t source = md_s(w[0x40 + i]), word = md_sat(input >> 6);
      w[0x40 + i] = w[0x60 + i] = md_w24(word);
      input += md_ar1(H, source - word) + (int32_t)(i & 1u);
    }
    s->excitation_filter = md_w24(md_sat(input >> 6));
#else
    md_acc input = md_acc_from24(s->excitation_filter);
    for (unsigned i = 0; i < 32; ++i) {
      const int32_t source = md_s(w[0x40 + i]);
      const uint32_t word = md_acc_acc_to_word(input);
      w[0x40 + i] = word; w[0x60 + i] = word;
      input = md_acc_mac_diff_x(input, H, source, md_s(word)); /* mac then sub mpy, one product */
    }
    s->excitation_filter = md_acc_acc_to_word(input);
#endif
#ifdef MD_AP_STRUCT
    /* MD_AP_STRUCT: the three delay lines at half rate, as PI-SD's (pi_delays.c): 16 words a
     * block a line, their delays (512 - stride: 245, 257, 331) halved and rounded to whole words
     * (123, 129, 166), the one-poles' gain for two steps (2 g - g^2), the words between as means */
    {
      static const unsigned half[3] = {123, 129, 166};
      int32_t d2 = 2 * D - md_mul_shift_exact(D, D, 23);
      if (d2 > 0x7fffff) d2 = 0x7fffff;
      for (unsigned branch = 0; branch < 3; ++branch) {
        const uint32_t *ring = s->delay + ((s->delay_pointer[branch] - 0x135600u) & ~0x1ffu);
        const unsigned start = (s->delay_pointer[branch] - half[branch]) & 0x1ffu;
        int32_t b = (int32_t)((uint32_t)md_s(s->delay_filter[branch]) << 6), last = md_sat(b >> 6);
        uint32_t *out = delayed[branch];
        out[0] = md_w24(last);
        for (unsigned j = 0; j < 16; ++j) {
          if (j) { const int32_t word = md_sat(b >> 6); out[2 * j - 1] = md_w24((last + word) >> 1); out[2 * j] = md_w24(word); last = word; }
          b += md_ar1(d2, md_s(ring[(start + j) & 0x1ffu]) - last) + (int32_t)(j & 1u);
        }
        out[31] = md_w24((last + md_sat(b >> 6)) >> 1);
        s->delay_filter[branch] = md_w24(md_sat(b >> 6));
      }
    }
#else
    for (unsigned branch = 0; branch < 3; ++branch) {
      /* the line's 512 words and the index in them: its one or two runs (BD_NEXT's wrap) */
      const uint32_t pointer = mdkit_pi_bd_modal_wrap(s->delay_pointer[branch], stride[branch], 511);
      const uint32_t *ring = s->delay + ((pointer - 0x135600u) & ~0x1ffu), *in = ring + (pointer & 0x1ffu);
      int32_t b = (int32_t)((uint32_t)md_s(s->delay_filter[branch]) << 6);
      uint32_t *out = delayed[branch];
      unsigned i = 0, run = 512u - (pointer & 0x1ffu);
      if (run > 32u) run = 32u;
      for (; i < run; ++i) {
        const int32_t word = md_sat(b >> 6);
        out[i] = md_w24(word);
        b += md_ar1(D, md_s(in[i]) - word) + (int32_t)(i & 1u);
      }
      in = ring - run;
      for (; i < 32u; ++i) {
        const int32_t word = md_sat(b >> 6);
        out[i] = md_w24(word);
        b += md_ar1(D, md_s(in[i]) - word) + (int32_t)(i & 1u);
      }
      s->delay_filter[branch] = md_w24(md_sat(b >> 6));
    }
#endif
  }
#else
  {
    md_acc input = md_acc_from24(s->excitation_filter);
    static const unsigned stride[3] = {0x10b, 0xff, 0xb5};
    for (unsigned branch = 0; branch < 3; ++branch) {
      uint32_t pointer = mdkit_pi_bd_modal_wrap(s->delay_pointer[branch], stride[branch], 511);
      md_acc b = md_acc_from24(s->delay_filter[branch]);
      uint32_t *out = delayed[branch];
      int32_t delayed = md_s(s->delay[pointer - 0x135600]);
      pointer = BD_NEXT(pointer);
      if (!branch)
        for (unsigned i = 0; i < 32; ++i) {
          const int32_t source = md_s(w[0x40 + i]);
          const uint32_t word = md_acc_acc_to_word(input);
          w[0x40 + i] = word; w[0x60 + i] = word;
          input = md_acc_mac_diff_x(input, H, source, md_s(word)); /* mac then sub mpy, one product */
        }
      for (unsigned i = 0; i < 32; ++i) {
        const uint32_t word = md_acc_acc_to_word(b);
        out[i] = word;
        b = md_acc_mac_diff(b, D, delayed, md_s(word));
        delayed = md_s(s->delay[pointer - 0x135600]);
        pointer = BD_NEXT(pointer);
      }
      s->delay_filter[branch] = md_acc_acc_to_word(b);
    }
    s->excitation_filter = md_acc_acc_to_word(input);
  }
#endif

  /* the delay writes: x K + coupling y (va), x K + fb (u + v) (vb), x K + fb (v - u) (p0) */
  {
    /* each line's 512 words and the index in them (BD_NEXT steps the index) */
    uint32_t *r0 = s->delay + ((s->delay_pointer[0] - 0x135600u) & ~0x1ffu), *r1 = s->delay + ((s->delay_pointer[1] - 0x135600u) & ~0x1ffu),
             *r2 = s->delay + ((s->delay_pointer[2] - 0x135600u) & ~0x1ffu);
    unsigned p0 = s->delay_pointer[0] & 0x1ffu, p1 = s->delay_pointer[1] & 0x1ffu, p2 = s->delay_pointer[2] & 0x1ffu;
#ifdef MD_AP_STRUCT
    for (unsigned j = 0; j < 16; ++j) {        /* 16 words a block, from the source's pair means */
      const int32_t x = (md_s(w[0x60 + 2 * j]) + md_s(w[0x61 + 2 * j])) >> 1, middle = md_s(delayed[1][2 * j]), last = md_s(delayed[2][2 * j]);
      const int32_t shared = md_ar1(x, 0x51eb8);
      r2[p2] = md_w24(md_sat((shared + md_ar1(CP, md_s(delayed[0][2 * j]))) >> 6));
      p2 = (p2 + 1u) & 0x1ffu;
      r1[p1] = md_w24(md_sat((shared + md_ar1(FB, middle + last)) >> 6));
      p1 = (p1 + 1u) & 0x1ffu;
      r0[p0] = md_w24(md_sat((shared + md_ar1(FB, last - middle)) >> 6));
      p0 = (p0 + 1u) & 0x1ffu;
    }
#else
    for (unsigned i = 0; i < 32; ++i) {
      const int32_t x = md_s(w[0x60 + i]), middle = md_s(delayed[1][i]), last = md_s(delayed[2][i]);
      r2[p2] = md_acc_word2(x, 0x51eb8, CP, md_s(delayed[0][i]));
      p2 = (p2 + 1u) & 0x1ffu;
      r1[p1] = md_acc_word2(x, 0x51eb8, FB, middle + last);
      p1 = (p1 + 1u) & 0x1ffu;
      r0[p0] = md_acc_word2(x, 0x51eb8, FB, last - middle);
      p0 = (p0 + 1u) & 0x1ffu;
    }
#endif
    s->delay_pointer[0] = (s->delay_pointer[0] & ~0x1ffu) | p0;
    s->delay_pointer[1] = (s->delay_pointer[1] & ~0x1ffu) | p1;
    s->delay_pointer[2] = (s->delay_pointer[2] & ~0x1ffu) | p2;
  }

  /* the feedback loop */
  {
    int32_t previous = md_s(s->feedback_prev), xb = md_s(s->feedback_hi);   /* b starts as a word */
    for (unsigned i = 0; i < 32; ++i) {
      const int32_t now = md_sat(md_s(delayed[2][i]) - md_s(delayed[1][i]) + md_s(delayed[0][i]));
      const int32_t next = md_s(md_acc_word2(0x59999a, xb, 0x400000, now - previous));
      w[0x40 + i] = md_w24(md_sat((md_s(w[0x40 + i]) + xb) * 4));
      previous = now; xb = next;
    }
    s->feedback_hi = md_w24(xb);
    s->feedback_prev = md_w24(previous);
  }
  mdkit_pi_bd_modal_coefficients(c, y[0xfe], s->decay, 0x142279, 0x142289);
  mdkit_pi_bd_modal_filter(c);
  for (unsigned i = 0; i < 32; ++i)
    s->block[i] = w[0x40 + i];
}
#undef BD_NEXT

#endif
