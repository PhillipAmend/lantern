/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN fixed-point DSP kit. Samples: int32, 32767 = one voice at full scale.
 * Every inner-loop product stays inside 32 bits (no 64-bit math per sample on the FM-1). */
#pragma once
#include <stdint.h>
#include "lt_tables.h"

#ifndef CLAMP
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#endif

static inline int32_t mul15(int32_t a, int32_t b) { return (a * b) >> 15; }   /* |a| < 2^16, b Q15 */
/* a * k / 65536 for any int32 a and k in 0..65535 (two 32-bit products) */
static inline int32_t mul16(int32_t a, uint32_t k) {
  return (a >> 16) * (int32_t)k + (int32_t)(((uint32_t)a & 0xFFFFu) * k >> 16);
}

static inline uint32_t lt_rand(uint32_t *s) {
  uint32_t x = *s;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return *s = x;
}

/* sine of a 32-bit phase, Q15, interpolated */
static inline int32_t sin_q(uint32_t ph) {
  uint32_t i = ph >> 22;
  int32_t a = LT_SINE[i], b = LT_SINE[i + 1];
  return a + (((b - a) * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}

/* tanh saturation: x in sample units (32768 = 1.0), out Q15 */
static inline int32_t sat(int32_t x) {
  int32_t u = x + 131072;
  if (u <= 0)
    return -32767;
  if (u >= 262144)
    return 32767;
  uint32_t i = (uint32_t)u >> 8, f = (uint32_t)u & 255u;
  int32_t a = LT_TANH[i], b = LT_TANH[i + 1];
  return a + (((b - a) * (int32_t)f) >> 8);
}

/* polyBLEP residual (Q15) around a phase wrap */
static inline int32_t blep(uint32_t ph, uint32_t inc) {
  uint32_t d = inc >> 15;
  int32_t x;
  if (!d)
    return 0;
  if (ph < inc) {
    x = (int32_t)(ph / d);
    return x + x - ((x * x) >> 15) - 32768;
  }
  if (ph > 0xFFFFFFFFu - inc) {
    x = -(int32_t)((0xFFFFFFFFu - ph) / d);
    return ((x * x) >> 15) + x + x + 32768;
  }
  return 0;
}
static inline int32_t osc_saw(uint32_t ph, uint32_t inc) { return ((int32_t)(ph >> 16) - 32768) - blep(ph, inc); }
static inline int32_t osc_pulse(uint32_t ph, uint32_t inc, uint32_t pw) { return (osc_saw(ph, inc) - osc_saw(ph + pw, inc)) >> 1; }
static inline int32_t osc_tri(uint32_t ph) {
  int32_t s = (int32_t)(ph >> 15);
  return s < 65536 ? s - 32768 : 98303 - s;
}

/* phase increment of a pitch in 1/256 semitones (note << 8), control rate */
static inline uint32_t pitch_inc(int32_t p8) {
  if (p8 < 0)
    p8 = 0;
  if (p8 > (124 << 8))
    p8 = 124 << 8;
  return (uint32_t)(((uint64_t)LT_INC[p8 >> 8] * LT_FRAC[p8 & 255]) >> 16);
}

/* ---- TPT state-variable filter (Zavalishin), states 8 bits above the samples */
typedef struct {
  int32_t s1, s2;
} svf_t;
typedef struct {
  uint32_t a1, a2, a3, k;   /* Q16 (k up to 2.0 = 131072) */
} svf_c;

/* cutoff in 1/256 semitones, reso 0..127, control rate */
static inline void svf_set(svf_c *c, int32_t cut8, uint32_t reso) {
  if (cut8 < 0)
    cut8 = 0;
  if (cut8 > (135 << 8))
    cut8 = 135 << 8;
  uint32_t n = (uint32_t)cut8 >> 8, f = (uint32_t)cut8 & 255u;
  uint32_t g = LT_SVF_G[n] + (uint32_t)((((uint64_t)(LT_SVF_G[n + 1] - LT_SVF_G[n])) * f) >> 8);
  uint32_t k = 131072u - (reso * 1020u);          /* 2.0 .. ~0.02 */
  uint32_t den = 65536u + (uint32_t)(((uint64_t)g * (g + k)) >> 16);
  c->a1 = 0xFFFFFFFFu / den;
  c->a2 = (uint32_t)(((uint64_t)g * c->a1) >> 16);
  c->a3 = (uint32_t)(((uint64_t)g * c->a2) >> 16);
  if (c->a1 > 65535u) c->a1 = 65535u;
  if (c->a2 > 65535u) c->a2 = 65535u;
  if (c->a3 > 65535u) c->a3 = 65535u;
  c->k = k;
}

/* one sample; x in sample units; returns LP/BP/HP by type (sample units) */
static inline int32_t svf_run(svf_t *s, const svf_c *c, int32_t x, int type) {
  int32_t v0 = x << 8;
  int32_t v3 = v0 - s->s2;
  int32_t v1 = mul16(s->s1, c->a1) + mul16(v3, c->a2);
  int32_t v2 = s->s2 + mul16(s->s1, c->a2) + mul16(v3, c->a3);
  /* soft limit of the band state: resonance growls instead of exploding */
  if (v1 > (3 << 23)) v1 = (3 << 23) + ((v1 - (3 << 23)) >> 3);
  else if (v1 < -(3 << 23)) v1 = -(3 << 23) + ((v1 + (3 << 23)) >> 3);
  s->s1 = 2 * v1 - s->s1;
  s->s2 = 2 * v2 - s->s2;
  if (type == F_LP)
    return v2 >> 8;
  if (type == F_BP)
    return v1 >> 8;
  return (v0 - 2 * mul16(v1, c->k >> 1) - v2) >> 8;
}

/* one-pole lowpass, coefficient Q16 */
static inline int32_t op_lp(int32_t *z, int32_t x, uint32_t k) {
  *z += mul16(x - *z, k);
  return *z;
}
