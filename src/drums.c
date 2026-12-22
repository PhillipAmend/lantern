/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN drums: every sound is synthesized (no samples), so a kit is just a set of numbers.
 * Models after the classic analog circuits: a swept sine kick with a click, a two-tone snare with
 * filtered noise, a burst clap, six detuned square waves through a band-pass for the metal,
 * swept-sine toms and congas, a two-square cowbell, a shaker and a chip "zap".
 * Envelopes run at control rate (SUB frames) and are interpolated per sample. */
#include "lt.h"
#include "lt_dsp.h"

typedef struct {
  uint8_t on, model, accent, _p;
  int32_t vg;               /* Q15 velocity gain */
  int32_t e, e2, pe;        /* Q16 envelopes: main, secondary (tone / tail), pitch */
  int32_t e_prev, e2_prev;
  uint32_t ph[6];
  uint32_t inc_prev;
  svf_t f1, f2;
  svf_c c1, c2;
  uint32_t nz;
  uint16_t t;               /* sub-blocks since the hit */
  int32_t z;
} lane_t;

static lane_t D[NDRUM];
volatile uint16_t kick_trig;
static int32_t crush_hold_l, crush_hold_r;
static uint32_t crush_ph;

/* the 808's six metal oscillators, Hz x 2^32 / 44100 */
static const uint32_t METAL[6] = {19995003u, 29646233u, 35996059u, 50906791u, 52590876u, 77912668u};

void drums_init(void) {
  memset(D, 0, sizeof D);
  for (int i = 0; i < NDRUM; i++)
    D[i].nz = 0x2545F491u * (uint32_t)(i + 3);
}

static int32_t tune8(const dvoice_t *v, int base_note, int range_div) { return (base_note << 8) + (((int32_t)v->tune - 64) << 8) / range_div; }

void drums_hit(int lane, int vel) {
  if ((unsigned)lane >= NDRUM)
    return;
  const dvoice_t *dv = &P.kit.v[lane];
  lane_t *d = &D[lane];
  /* closed hat chokes the open hat */
  if (dv->model == DM_HAT && dv->decay < 50)
    for (int i = 0; i < NDRUM; i++)
      if (i != lane && D[i].on && P.kit.v[i].model == DM_HAT && P.kit.v[i].decay >= 50)
        D[i].e = D[i].e >> 3;
  d->model = dv->model;
  d->accent = vel > 110;
  d->vg = 6000 + vel * 210;
  d->e = 65535;
  d->e2 = 65535;
  d->pe = 65535;
  d->e_prev = 0;  /* a 0.7 ms ramp: punch without a click */
  d->e2_prev = 0;
  d->t = 0;
  d->z = 0;
  d->f1.s1 = d->f1.s2 = d->f2.s1 = d->f2.s2 = 0;
  for (int i = 0; i < 6; i++)
    d->ph[i] = lt_rand(&d->nz);
  d->ph[0] = 0;
  d->ph[1] = 0;
  d->inc_prev = 0;
  int tone = dv->tone;
  switch (d->model) {
  case DM_SNARE:
    svf_set(&d->c1, (60 + tone / 2) << 8, 20);       /* noise high-pass */
    break;
  case DM_CLAP:
    svf_set(&d->c1, (78 + tone / 6) << 8, 70);       /* band-pass ~1 kHz */
    break;
  case DM_HAT:
    svf_set(&d->c1, (110 + tone / 8) << 8, 60);      /* band-pass 7..12 kHz */
    svf_set(&d->c2, (100 + tone / 10) << 8, 10);     /* then high-pass */
    break;
  case DM_RIM:
    svf_set(&d->c1, (96 + tone / 8) << 8, 90);
    break;
  case DM_BELL:
    svf_set(&d->c1, (86 + tone / 10) << 8, 80);      /* ~2.6 kHz */
    break;
  case DM_SHAKE:
    svf_set(&d->c1, (108 + tone / 8) << 8, 40);
    break;
  case DM_TOM:
    svf_set(&d->c1, (90 + tone / 6) << 8, 10);
    break;
  default:
    break;
  }
  d->on = 1;
#ifdef LT_HOST
  { extern uint32_t dbg_hits[NDRUM]; extern void dbg_hit_log(int, int); dbg_hits[lane]++; dbg_hit_log(lane, vel); }
#endif
  if (d->model == DM_KICK)
    kick_trig++;
  L.act[0] = 255;
}

static inline int32_t nz15(lane_t *d) { return (int32_t)lt_rand(&d->nz) >> 17; }

/* one lane, n frames, mono into o[] */
static void lane_render(lane_t *d, const dvoice_t *v, int32_t *o, uint32_t n) {
  int32_t e0 = d->e_prev, e20 = d->e2_prev;
  int32_t dec = LT_DECAY[v->decay];
  /* ---- control rate */
  if (d->t > 0) {
    d->e = mul16(d->e, (uint32_t)dec);
  }
  d->t++;
  int32_t e1 = d->e, e21;
  int32_t de, de2;
  uint32_t inc0 = d->inc_prev, inc1 = 0;
  switch (d->model) {
  case DM_KICK: {
    d->pe = mul16(d->pe, LT_DECAY[v->tone / 4]);               /* pitch sweep: 4..~40 ms */
    int32_t sweep = (14 + (v->snap * 30) / 127) << 8;
    inc1 = pitch_inc(tune8(v, 31, 4) + mul16(sweep, (uint32_t)d->pe));
    d->e2 = d->t < 4 ? 65535 : 0;                               /* click: the first ~2 ms */
    break;
  }
  case DM_TOM:
  case DM_ZAP: {
    int z = d->model == DM_ZAP;
    d->pe = mul16(d->pe, LT_DECAY[z ? 8 + v->tone / 6 : 30 + v->tone / 6]);
    int32_t sweep = (z ? 36 : 7) << 8;
    inc1 = pitch_inc(tune8(v, z ? 64 : 45, 2) + mul16(sweep, (uint32_t)d->pe));
    d->e2 = mul16(d->e2, LT_DECAY[10]);
    break;
  }
  case DM_SNARE:
    d->pe = mul16(d->pe, LT_DECAY[20]);
    inc1 = pitch_inc(tune8(v, 54, 4) + mul16(5 << 8, (uint32_t)d->pe));
    d->e2 = mul16(d->e2, LT_DECAY[v->decay > 30 ? v->decay - 30 : 0]);  /* body dies before the wires */
    break;
  case DM_CLAP: {
    /* three bursts 0.7 ms apart x ~10, then the tail */
    uint32_t t = d->t;
    int32_t b = 0;
    if (t < 42) {
      uint32_t ph = t % 14u;
      b = ph < 12 ? 65535 - (int32_t)ph * 5000 : 0;
    }
    d->e2 = b;
    break;
  }
  case DM_RIM:
    inc1 = pitch_inc(tune8(v, 83, 4));
    break;
  case DM_BELL:
    inc1 = pitch_inc(tune8(v, 73, 6));                          /* 540 Hz (+ 800 Hz partner) */
    d->e2 = mul16(d->e2, LT_DECAY[12]);                         /* the strike, then the ring */
    break;
  case DM_SHAKE:
    d->e2 = d->t < 4 ? (int32_t)d->t * 16384 : 65535;           /* a soft attack: shaken, not hit */
    break;
  default:
    break;
  }
  e21 = d->e2;
  if (!inc0)
    inc0 = inc1;
  d->inc_prev = inc1;
  de = (e1 - e0) / (int32_t)n;
  de2 = (e21 - e20) / (int32_t)n;
  d->e_prev = e1;
  d->e2_prev = e21;
  int32_t dinc = ((int32_t)inc1 - (int32_t)inc0) / (int32_t)n;
  uint32_t inc = inc0;
  int32_t lvl = mul15(d->vg, LT_LEVEL[v->level]);
  int32_t snap = v->snap * 258;
  /* ---- per sample */
  for (uint32_t i = 0; i < n; i++) {
    int32_t s = 0, ea = e0 >> 1, eb = e20 >> 1;   /* Q15 */
    switch (d->model) {
    case DM_KICK: {
      int32_t body = sin_q(d->ph[0]);
      d->ph[0] += inc;
      body = sat(body + (body >> 1) + (v->snap > 90 ? body : 0));  /* round, then pushed */
      int32_t click = mul15(nz15(d) + (body >> 1), mul15(eb, snap));
      s = mul15(body, ea) + click;
      break;
    }
    case DM_TOM: {
      int32_t body = sin_q(d->ph[0]);
      d->ph[0] += inc;
      int32_t nzs = svf_run(&d->f1, &d->c1, nz15(d), F_BP);
      s = mul15(body, ea) + mul15(mul15(nzs, eb), snap >> 1);
      break;
    }
    case DM_ZAP: {
      int32_t sq = (int32_t)(d->ph[0] >> 31) ? 16000 : -16000;
      d->ph[0] += inc;
      s = mul15(sq + (sin_q(d->ph[0]) >> 1), ea) * 2;
      break;
    }
    case DM_SNARE: {
      int32_t a = sin_q(d->ph[0]), b = sin_q(d->ph[1]);
      d->ph[0] += inc;
      d->ph[1] += inc + (inc >> 1) + (inc >> 3);                /* the second head mode, x 1.62 */
      int32_t body = mul15(a + (b >> 1), eb);
      int32_t wires = svf_run(&d->f1, &d->c1, nz15(d) * 2, F_HP);
      s = (body >> 1) + mul15(mul15(wires, ea), 8000 + snap);
      break;
    }
    case DM_CLAP: {
      int32_t nzs = svf_run(&d->f1, &d->c1, nz15(d) * 2, F_BP);
      int32_t env = eb > (ea >> 1) ? eb : (ea >> 1);
      s = mul15(nzs, env) * 2;
      break;
    }
    case DM_HAT: {
      int32_t m = 0;
      for (int k = 0; k < 6; k++) {
        uint32_t ik = METAL[k] + (uint32_t)(((int32_t)METAL[k] >> 7) * ((int32_t)v->tune - 64) >> 3);
        d->ph[k] += ik;
        m += (int32_t)(d->ph[k] >> 31) ? 5000 : -5000;
      }
      m += mul15(nz15(d), snap >> 2);                           /* "snap": a little noise in the metal */
      int32_t b = svf_run(&d->f1, &d->c1, m, F_BP);
      b = svf_run(&d->f2, &d->c2, b, F_HP);
      s = mul15(b, ea) * 8;
      break;
    }
    case DM_RIM: {
      int32_t a = sin_q(d->ph[0]);
      d->ph[0] += inc;
      int32_t b = svf_run(&d->f1, &d->c1, a + nz15(d) / 2, F_BP);
      s = mul15(b + a / 2, ea) * 2;
      break;
    }
    case DM_BELL: {
      int32_t a = (int32_t)(d->ph[0] >> 31) ? 12000 : -12000;
      int32_t b = (int32_t)(d->ph[1] >> 31) ? 12000 : -12000;
      d->ph[0] += inc;
      d->ph[1] += inc + (inc >> 1) - (inc >> 5);                /* x 1.48 */
      int32_t bp = svf_run(&d->f1, &d->c1, a + b, F_BP);
      int32_t env = (eb >> 1) + (ea >> 1);
      s = mul15(bp, env) * 2;
      break;
    }
    case DM_SHAKE: {
      int32_t bp = svf_run(&d->f1, &d->c1, nz15(d) * 2, F_HP);
      s = mul15(mul15(bp, ea), eb) * 3;
      break;
    }
    }
    o[i] += mul15(CLAMP(s, -65535, 65535) >> 1, lvl);
    e0 += de;
    e20 += de2;
    inc = (uint32_t)((int32_t)inc + dinc);
  }
  if (d->e < 8 && d->t > 4)
    d->on = 0;
}

void drums_render(int32_t *dry, int32_t *rev, int32_t *dly, uint32_t n, int32_t gain) {
  int32_t mono[SUB], st[2 * SUB];
  int any = 0;
  memset(st, 0, sizeof st);
  for (int l = 0; l < NDRUM; l++) {
    if (!D[l].on)
      continue;
    memset(mono, 0, sizeof mono);
    lane_render(&D[l], &P.kit.v[l], mono, n);
    int pan = CLAMP(P.kit.v[l].pan + 32, 0, 64);
    int32_t gl = LT_PAN[64 - pan], gr = LT_PAN[pan];
    for (uint32_t i = 0; i < n; i++) {
      st[2 * i] += mul15(CLAMP(mono[i], -65535, 65535), gl);
      st[2 * i + 1] += mul15(CLAMP(mono[i], -65535, 65535), gr);
    }
    any = 1;
  }
  if (!any || !gain)
    return;
  /* the drum bus: grit (rate + bits), drive, then the track's level and sends */
  const kit_t *k = &P.kit;
  uint32_t crush = k->crush;
  uint32_t hold_inc = crush ? 0xFFFFFFFFu / (1u + crush / 40u) : 0;   /* 44.1 .. 14.7 kHz */
  int32_t mask = crush > 20 ? ~((1 << (crush / 24 + 2)) - 1) : ~0;       /* down to ~10 bits */
  int32_t drv = 32768 + k->drive * 500;
  const track_t *t = &P.trk[0];
  int32_t gv = mul15(gain, t->space * 258), gd = mul15(gain, t->echo * 258);
  for (uint32_t i = 0; i < n; i++) {
    int32_t l = st[2 * i], r = st[2 * i + 1];
    if (crush) {
      crush_ph += hold_inc;
      if (crush_ph < hold_inc || hold_inc == 0xFFFFFFFFu) {
        crush_hold_l = l & mask;
        crush_hold_r = r & mask;
      }
      l = crush_hold_l, r = crush_hold_r;
    }
    if (k->drive) {
      l = sat(mul16(l, (uint32_t)drv >> 1) * 2);
      r = sat(mul16(r, (uint32_t)drv >> 1) * 2);
    }
    l = mul15(CLAMP(l, -65535, 65535), gain) * 2;
    r = mul15(CLAMP(r, -65535, 65535), gain) * 2;
    dry[2 * i] += l;
    dry[2 * i + 1] += r;
    int32_t m = (l + r) >> 1;
    rev[i] += mul15(m, gv >> 0);
    dly[i] += mul15(m, gd);
  }
}
