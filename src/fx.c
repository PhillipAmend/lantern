/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN effects. The send effects run at half rate (22.05 kHz): half the memory, half the cost,
 * and the soft top end of an old rack unit.
 *   reverb: a figure-eight plate tank after Dattorro's (1997) topology, modulated, our own tuning
 *   delay:  a ping-pong tape echo, filtered and saturated in the loop, with gentle wow
 *   chorus: two modulated taps, 90 degrees apart
 *   master: glue compressor, tape drive, width, soft limiter */
#include "lt.h"
#include "lt_dsp.h"

/* ---- reverb ---------------------------------------------------------------------------- */
/* lengths at 22.05 kHz */
#define R_PRE 1024
#define AP1 105
#define AP2 79
#define AP3 281
#define AP4 205
#define TAPL 520  /* modulated tank allpass, + excursion room */
#define DL1 3300
#define TAP2 1334
#define DL2 2757
#define TAPR 696
#define DR1 3125
#define TAP4 1968
#define DR2 2344

static int16_t r_pre[R_PRE] POOL, r_ap1[AP1] POOL, r_ap2[AP2] POOL, r_ap3[AP3] POOL, r_ap4[AP4] POOL;
static int16_t r_tl[TAPL] POOL, r_dl1[DL1] POOL, r_t2[TAP2] POOL, r_dl2[DL2] POOL;
static int16_t r_tr[TAPR] POOL, r_dr1[DR1] POOL, r_t4[TAP4] POOL, r_dr2[DR2] POOL;
typedef struct {
  int16_t *b;
  uint16_t n, i;
} line_t;
static line_t Lpre, Lap1, Lap2, Lap3, Lap4, Ltl, Ldl1, Lt2, Ldl2, Ltr, Ldr1, Lt4, Ldr2;
static int32_t r_bw, r_dampL, r_dampR, r_fbL, r_fbR;
static uint32_t r_lfo;
static int32_t r_prevL, r_prevR, r_curL, r_curR, r_lpL, r_lpR;

static void line_init(line_t *l, int16_t *b, uint16_t n) {
  l->b = b, l->n = n, l->i = 0;
  memset(b, 0, n * sizeof(int16_t));
}
static inline int32_t line_tap(const line_t *l, uint32_t d) { /* d samples ago (1..n) */
  int32_t j = (int32_t)l->i - (int32_t)d;
  if (j < 0)
    j += l->n;
  return l->b[j];
}
static inline void line_push(line_t *l, int32_t x) {
  l->b[l->i] = (int16_t)CLAMP(x, -32767, 32767);
  if (++l->i >= l->n)
    l->i = 0;
}
static inline int32_t line_out(const line_t *l) { return l->b[l->i]; } /* the oldest = n ago */
/* lattice allpass, g Q15 */
static inline int32_t ap_run(line_t *l, int32_t x, int32_t g) {
  int32_t d = line_out(l);
  int32_t w = x - mul15(d, g);
  line_push(l, w);
  return d + mul15(w, g);
}
/* allpass with a modulated length: delay = base + mod (Q8 samples) */
static inline int32_t ap_mod(line_t *l, int32_t x, int32_t g, uint32_t base, int32_t mod8) {
  int32_t d8 = CLAMP((int32_t)(base << 8) + mod8, 1 << 8, (int32_t)(l->n - 2) << 8);   /* never past the line */
  uint32_t di = (uint32_t)d8 >> 8, f = (uint32_t)d8 & 255u;
  int32_t a = line_tap(l, di), b = line_tap(l, di + 1);
  int32_t d = a + (((b - a) * (int32_t)f) >> 8);
  int32_t w = x - mul15(d, g);
  line_push(l, w);
  return d + mul15(w, g);
}

static void rev_init(void) {
  line_init(&Lpre, r_pre, R_PRE);
  line_init(&Lap1, r_ap1, AP1);
  line_init(&Lap2, r_ap2, AP2);
  line_init(&Lap3, r_ap3, AP3);
  line_init(&Lap4, r_ap4, AP4);
  line_init(&Ltl, r_tl, TAPL);
  line_init(&Ldl1, r_dl1, DL1);
  line_init(&Lt2, r_t2, TAP2);
  line_init(&Ldl2, r_dl2, DL2);
  line_init(&Ltr, r_tr, TAPR);
  line_init(&Ldr1, r_dr1, DR1);
  line_init(&Lt4, r_t4, TAP4);
  line_init(&Ldr2, r_dr2, DR2);
  r_bw = r_dampL = r_dampR = r_fbL = r_fbR = 0;
}

/* one half-rate sample: mono in, stereo out */
static void rev_tick(int32_t in, int32_t *ol, int32_t *or_) {
  const fxset_t *f = &P.fx;
  int32_t decay = 9000 + f->size * 180;                 /* 0.27 .. 0.97 */
  uint32_t damp = LT_OP_COEF[CLAMP(135 - f->damp / 2 - 20, 40, 135)];
  uint32_t pre = 1u + (uint32_t)f->predelay * 7u;
  line_push(&Lpre, in);
  int32_t x = line_tap(&Lpre, pre);
  op_lp(&r_bw, x, 50000);                                /* input bandwidth */
  x = ap_run(&Lap1, r_bw, 24576);
  x = ap_run(&Lap2, x, 24576);
  x = ap_run(&Lap3, x, 20480);
  x = ap_run(&Lap4, x, 20480);
  /* the tank: two halves feeding each other */
  r_lfo += 140000u;                                      /* ~0.7 Hz at 22 kHz */
  int32_t m1 = sin_q(r_lfo) * 3 >> 6, m2 = sin_q(r_lfo + 0x40000000u) * 3 >> 6; /* +-6 samples, Q8 (sin_q is Q15) */
  int32_t a = x + mul15(r_fbR, decay);
  a = ap_mod(&Ltl, a, 22938, 498, m1);                   /* decay diffusion 1: 0.70 */
  line_push(&Ldl1, a);
  a = line_out(&Ldl1);
  op_lp(&r_dampL, a, damp);
  a = mul15(r_dampL, decay);
  a = ap_run(&Lt2, a, 16384);                            /* decay diffusion 2: 0.50 */
  line_push(&Ldl2, a);
  r_fbL = line_out(&Ldl2);

  int32_t b = x + mul15(r_fbL, decay);
  b = ap_mod(&Ltr, b, 22938, 673, m2);
  line_push(&Ldr1, b);
  b = line_out(&Ldr1);
  op_lp(&r_dampR, b, damp);
  b = mul15(r_dampR, decay);
  b = ap_run(&Lt4, b, 16384);
  line_push(&Ldr2, b);
  r_fbR = line_out(&Ldr2);

  /* output taps spread across both halves (decorrelated left / right) */
  int32_t yl = line_tap(&Ldr1, 197) + line_tap(&Ldr1, 2204) - line_tap(&Lt4, 1417) + line_tap(&Ldr2, 1479) -
               line_tap(&Ldl1, 1474) - line_tap(&Lt2, 139) - line_tap(&Ldl2, 790);
  int32_t yr = line_tap(&Ldl1, 262) + line_tap(&Ldl1, 2687) - line_tap(&Lt2, 910) + line_tap(&Ldl2, 1981) -
               line_tap(&Ldr1, 1564) - line_tap(&Lt4, 248) - line_tap(&Ldr2, 90);
  *ol = yl >> 1;
  *or_ = yr >> 1;
}

/* ---- delay ----------------------------------------------------------------------------- */
#define DLEN 16384
static int16_t d_l[DLEN] POOL, d_r[DLEN] POOL;
static uint32_t d_w;
static int32_t d_pos8;       /* the delay now, Q8 half-rate samples (glides like tape) */
static int32_t d_lpl, d_lpr, d_hpl, d_hpr;
static uint32_t d_wow;
static int32_t d_prevL, d_prevR, d_curL, d_curR;

/* sync: in 16ths x 2 (so dotted / triplet fit): 1/16, 1/8T, 1/8, 1/8., 1/4, 1/4., 1/2 */
static const uint8_t SYNC_H16[7] = {2, 3, 4, 6, 8, 12, 16};   /* x 1/2 sixteenth; 1/8T = 4/3 -> 3 approx */
const char *const SYNC_NAMES[7] = {"1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2"};

static int32_t delay_target8(void) {
  /* half-rate samples per 16th = 22050 * 60 / (bpm * 4) = 3307500 / bpm10 */
  uint32_t s16 = 3307500u / (P.bpm10 ? P.bpm10 : 900u);
  uint32_t idx = P.fx.dtime > 6 ? 6 : P.fx.dtime;
  uint32_t d = idx == 1 ? (s16 * 4u) / 3u : s16 * SYNC_H16[idx] / 2u;
  if (d > DLEN - 64u)
    d = DLEN - 64u;
  return (int32_t)(d << 8);
}

static inline int32_t dtap(const int16_t *b, int32_t pos8) {
  int32_t p = (int32_t)(d_w << 8) - pos8;
  uint32_t i = (uint32_t)(p >> 8) & (DLEN - 1u), f = (uint32_t)p & 255u;
  int32_t a = b[i], c = b[(i + 1u) & (DLEN - 1u)];
  return a + (((c - a) * (int32_t)f) >> 8);
}

static void dly_tick(int32_t in, int32_t *ol, int32_t *or_) {
  const fxset_t *f = &P.fx;
  int32_t tgt = delay_target8();
  d_pos8 += (tgt - d_pos8) >> 11;
  d_wow += 9000u;
  int32_t pos = d_pos8 + (sin_q(d_wow) >> 7);
  int32_t l = dtap(d_l, pos), r = dtap(d_r, pos);
  int32_t fb = f->dfb * 230;                         /* up to ~0.9 */
  uint32_t tone = LT_OP_COEF[CLAMP(70 + f->dtone / 2, 60, 134)];
  /* the loop: lowpass, a little high-pass, saturation */
  int32_t wl = in + mul15(r, fb);
  int32_t wr = mul15(l, fb);
  op_lp(&d_lpl, wl, tone);
  op_lp(&d_lpr, wr, tone);
  op_lp(&d_hpl, d_lpl, 2000);
  op_lp(&d_hpr, d_lpr, 2000);
  wl = sat(d_lpl - d_hpl);
  wr = sat(d_lpr - d_hpr);
  d_l[d_w] = (int16_t)wl;
  d_r[d_w] = (int16_t)wr;
  d_w = (d_w + 1u) & (DLEN - 1u);
  *ol = l;
  *or_ = r;
}

/* ---- chorus ---------------------------------------------------------------------------- */
#define CLEN 1024
static int16_t c_b[CLEN] POOL;
static uint32_t c_w, c_lfo;
static inline int32_t ctap(int32_t d8) {
  int32_t p = (int32_t)(c_w << 8) - d8;
  uint32_t i = (uint32_t)(p >> 8) & (CLEN - 1u), f = (uint32_t)p & 255u;
  int32_t a = c_b[i], c = c_b[(i + 1u) & (CLEN - 1u)];
  return a + (((c - a) * (int32_t)f) >> 8);
}

/* ---- master ---------------------------------------------------------------------------- */
static int32_t comp_env, comp_gain = 32767;

void fx_init(void) {
  rev_init();
  memset(d_l, 0, sizeof d_l);
  memset(d_r, 0, sizeof d_r);
  memset(c_b, 0, sizeof c_b);
  d_w = 0;
  d_pos8 = delay_target8();
  comp_env = 0;
  comp_gain = 32767;
}

/* linear up to T, then a tanh knee into the ceiling C */
static inline int32_t soft_limit(int32_t x) {
  const int32_t T = 23000, C = 31500 - 23000;
  int32_t a = x < 0 ? -x : x;
  if (a <= T)
    return x;
  int32_t d = a - T;
  if (d > 60000)
    d = 60000;
  int32_t y = T + mul15(sat((d << 15) / C), C);
  return x < 0 ? -y : y;
}

void fx_process(int32_t *out, int32_t *dry, int32_t *rev, int32_t *dly, int32_t *cho, uint32_t n) {
  const fxset_t *f = &P.fx;
  int32_t rl = f->rlevel * 258, dl = f->dlevel * 258;
  int32_t pk_l = 0, pk_r = 0;
  /* ---- half-rate sends */
  for (uint32_t i = 0; i < n; i += 2) {
    int32_t rin = (CLAMP(rev[i], -65535, 65535) + CLAMP(rev[i + 1], -65535, 65535)) >> 1;
    int32_t din = (CLAMP(dly[i], -65535, 65535) + CLAMP(dly[i + 1], -65535, 65535)) >> 1;
    int32_t a, b;
    r_prevL = r_curL, r_prevR = r_curR;
    rev_tick(rin, &a, &b);
    r_curL = a, r_curR = b;
    d_prevL = d_curL, d_prevR = d_curR;
    dly_tick(din, &a, &b);
    d_curL = a, d_curR = b;
    /* upsample: linear between the last two half-rate outputs, then a gentle lowpass */
    for (int k = 0; k < 2; k++) {
      int32_t wl, wr;
      if (k == 0) {
        wl = mul15((r_prevL + r_curL) >> 1, rl) + mul15((d_prevL + d_curL) >> 1, dl);
        wr = mul15((r_prevR + r_curR) >> 1, rl) + mul15((d_prevR + d_curR) >> 1, dl);
      } else {
        wl = mul15(r_curL, rl) + mul15(d_curL, dl);
        wr = mul15(r_curR, rl) + mul15(d_curR, dl);
      }
      op_lp(&r_lpL, wl * 3 / 2, 40000);
      op_lp(&r_lpR, wr * 3 / 2, 40000);
      dry[2 * (i + k)] += r_lpL;
      dry[2 * (i + k) + 1] += r_lpR;
    }
  }
  /* ---- chorus (full rate) */
  for (uint32_t i = 0; i < n; i++) {
    c_b[c_w] = (int16_t)CLAMP(cho[i], -32767, 32767);
    c_w = (c_w + 1u) & (CLEN - 1u);
    c_lfo += 58000u;                                   /* ~0.6 Hz */
    int32_t m1 = sin_q(c_lfo), m2 = sin_q(c_lfo + 0x40000000u);
    int32_t l = ctap((560 << 8) + m1 * 3 / 2), r = ctap((610 << 8) + m2 * 3 / 2);
    /* mostly centred, a little spread: lush, and still fine in mono */
    int32_t mid = (l + r) >> 1, side = (l - r) >> 2;
    dry[2 * i] += (mid + side) * 5 >> 3;
    dry[2 * i + 1] += (mid - side) * 5 >> 3;
  }
  /* ---- master: glue compressor (control rate), drive, width, limiter */
  int32_t thr = 26000 - f->glue * 120;                 /* lower threshold = more glue */
  /* master gain: the buses keep headroom; here the mix comes up to level */
  for (uint32_t i = 0; i < 2 * n; i++)
    dry[i] = CLAMP(dry[i] * 5 / 2, -65535, 65535);
  for (uint32_t s0 = 0; s0 < n; s0 += SUB) {
    int32_t pk = 0;
    for (uint32_t i = s0; i < s0 + SUB; i++) {
      int32_t a = dry[2 * i], b = dry[2 * i + 1];
      a = a < 0 ? -a : a;
      b = b < 0 ? -b : b;
      if (a > pk) pk = a;
      if (b > pk) pk = b;
    }
    if (pk > comp_env)
      comp_env += (pk - comp_env) >> 2;                /* ~3 ms attack */
    else
      comp_env -= (comp_env - pk) >> 7;                /* ~100 ms release */
    int32_t tg = 32767;
    if (f->glue && comp_env > thr) {
      int32_t over = comp_env - thr;
      int32_t ratio_inv = 32767 - f->glue * 180;       /* 1:1 .. ~3:1 */
      int32_t want = thr + mul15(over, ratio_inv);
      tg = (int32_t)(((uint32_t)want << 15) / (uint32_t)comp_env);
    }
    int32_t g0 = comp_gain, dg = (tg - g0) / SUB;
    comp_gain = tg;
    int32_t drv = 32768 + f->drive * 400;
    int32_t width = f->width * 258;                    /* 0 = mono .. 64 = normal .. 127 = wide */
    for (uint32_t i = s0; i < s0 + SUB; i++) {
      int32_t l = mul15(CLAMP(dry[2 * i], -65535, 65535), g0), r = mul15(CLAMP(dry[2 * i + 1], -65535, 65535), g0);
      g0 += dg;
      if (f->drive) {
        /* tape: drive into the curve, blend back so quiet parts stay clean */
        int32_t sl = sat(mul16(l, (uint32_t)drv >> 1) * 2), sr = sat(mul16(r, (uint32_t)drv >> 1) * 2);
        int32_t bl = f->drive * 200;
        l = l + mul15(sl - l, bl);
        r = r + mul15(sr - r, bl);
      }
      /* DC blocker (strings and drive can leave a little offset), ~5 Hz */
      /* kept 12 bits finer than the samples and rounded on the way out: a coarser state sticks a few
       * steps off zero (the update rounds away) and leaves a small offset in the silence */
      static int32_t dcl, dcr;
      dcl += ((l << 12) - dcl) >> 11;
      dcr += ((r << 12) - dcr) >> 11;
      l -= (dcl + 2048) >> 12;
      r -= (dcr + 2048) >> 12;
      int32_t m = (l + r) >> 1, s = (l - r) >> 1;
      s = mul15(s, width) * 2;
      l = soft_limit(m + s);
      r = soft_limit(m - s);
      int32_t al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
      if (al > pk_l) pk_l = al;
      if (ar > pk_r) pk_r = ar;
      out[2 * i] += l;
      out[2 * i + 1] += r;
    }
  }
  L.meter_l = (int16_t)pk_l;
  L.meter_r = (int16_t)pk_r;
}
