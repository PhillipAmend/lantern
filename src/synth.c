/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN instrument voices: one pool shared by the five instrument tracks.
 * Engines: VA (two band-limited oscillators + sub + noise), FM (2-op with feedback and an index
 * envelope: tines, bells, basses), KS (plucked string). Every voice ends in the same saturating TPT
 * filter and amp envelope. Control rate = SUB frames (envelopes, LFO, pitch, cutoff); per sample
 * only oscillators, filter and a linear amp ramp. */
#include "lt.h"
#include "lt_dsp.h"

#define EFULL (1 << 24)

typedef struct {
  uint8_t gate, active, trk, note, vel, stage, fstage, fast;   /* fast: being cut for the voice cap */
  uint32_t age;
  int32_t pitch8, target8;
  uint32_t ph1, ph2, phs, phm;
  int32_t fbz;
  int32_t aenv, fenv, ienv;   /* Q24 */
  int32_t amp_prev;           /* Q15 */
  uint32_t lfo_ph;
  int32_t vfade;              /* Q15 vibrato fade-in */
  uint32_t nz;
  svf_t f;
  /* KS */
  uint16_t ks_pos, ks_d;      /* write position, integer delay */
  uint16_t ks_frac;           /* Q16 fractional delay */
  int16_t ks_prev;
  uint32_t ks_damp;           /* Q16 loop gain */
} voice_t;

static voice_t V[NVOICE];
static int16_t ks_buf[NVOICE][KS_LEN] POOL;
static uint32_t age_ctr;
/* mono note stacks */
static uint8_t mstack[NMEL][8], mstack_n[NMEL];

static inline const patch_t *pt(int trk) { return &P.pat[trk - 1]; }
volatile uint8_t voice_cap = NVOICE;   /* lowered by audio() when the chip runs hot */

/* one oscillator for a whole sub-block: the waveform is chosen once, not per sample.
 * add = 0 writes o[], 1 adds to it; g = level (Q15) */
static void osc_fill(int32_t *o, int w, uint32_t *ph, uint32_t inc, uint32_t pw, uint32_t *nz, uint32_t n, int32_t g, int add) {
  uint32_t p = *ph;
  int32_t t[SUB];
  switch (w) {
  case W_SAW: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = osc_saw(p, inc); break;
  case W_SQR: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = osc_pulse(p, inc, 0x80000000u); break;
  case W_PUL: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = osc_pulse(p, inc, pw); break;
  case W_TRI: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = osc_tri(p); break;
  case W_SIN: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = sin_q(p); break;
  default: for (uint32_t i = 0; i < n; i++, p += inc) t[i] = (int32_t)lt_rand(nz) >> 17; break;
  }
  *ph = p;
  if (add)
    for (uint32_t i = 0; i < n; i++) o[i] += mul15(t[i], g);
  else
    for (uint32_t i = 0; i < n; i++) o[i] = mul15(t[i], g);
}

void synth_init(void) {
  memset(V, 0, sizeof V);
  for (int i = 0; i < NVOICE; i++)
    V[i].nz = 0x9E3779B9u * (uint32_t)(i + 1);
  memset(mstack_n, 0, sizeof mstack_n);
}

static int clamp7(int v) { return v < 0 ? 0 : v > 127 ? 127 : v; }

static void ks_excite(voice_t *v, const patch_t *p) {
  /* the loop: delay = fs / f - 0.5 (the averaging filter's half sample) */
  uint32_t inc = pitch_inc(v->note << 8);
  /* fs/f = 2^32 / inc; in Q16: 2^48 / inc: compute (2^32 / (inc >> 16)) carefully */
  uint32_t d16 = inc >> 8 ? (uint32_t)(0xFFFFFFFFu / (inc >> 8)) : 0xFFFFFFu;   /* Q8 */
  d16 = d16 << 8;                                                                  /* Q16 */
  if (d16 > ((KS_LEN - 4u) << 16))
    d16 = (KS_LEN - 4u) << 16;
  /* the loop filter's own delay: half a sample, less as BRIGHT mixes in the undelayed path */
  d16 -= (32768u * (65536u - (uint32_t)p->fb * 516u)) >> 16;
  v->ks_d = (uint16_t)(d16 >> 16);
  v->ks_frac = (uint16_t)(d16 & 0xFFFFu);
  v->ks_pos = 0;
  v->ks_prev = 0;
  /* excitation: noise lowpassed by "cutoff" (pick brightness), plus a bit of saw (body) by "mix" */
  int16_t *b = ks_buf[v - V];
  int32_t z = 0, z2 = 0;
  uint32_t k = LT_OP_COEF[clamp7(p->cutoff + (v->vel >> 2))];
  int32_t lvl = 9000 + v->vel * 140;
  uint32_t n = v->ks_d + 2u;
  for (uint32_t i = 0; i < KS_LEN; i++)
    b[i] = 0;
  for (uint32_t i = 0; i < n && i < KS_LEN; i++) {
    int32_t nz = (int32_t)lt_rand(&v->nz) >> 17;
    int32_t saw = (int32_t)((i * 65536u) / n) - 32768;
    int32_t x = nz * 2 + ((saw * p->mix) >> 7);
    op_lp(&z, x, k);
    op_lp(&z2, z, k);
    b[i] = (int16_t)CLAMP((z2 * lvl) >> 15, -32000, 32000);
  }
  v->ks_pos = (uint16_t)(n & (KS_LEN - 1));
  /* loop gain per period from the decay time (the same decay at every pitch): 1 - coef * D / SUB */
  uint32_t loss = ((uint32_t)LT_ENV_COEF[clamp7(p->ad + P.trk[v->trk].decay / 2)] * v->ks_d) / SUB;
  if (loss > 16000u)
    loss = 16000u;
  v->ks_damp = 65535u - loss;
}

static int voice_alloc(int trk) {
  int best = -1, active = 0;
  uint32_t best_age = 0xFFFFFFFFu;
  for (int i = 0; i < NVOICE; i++)
    active += V[i].active;
  if (active < voice_cap)
    for (int i = 0; i < NVOICE; i++)
      if (!V[i].active)
        return i;
  for (int i = 0; i < NVOICE; i++) /* oldest released */
    if (!V[i].gate && V[i].age < best_age)
      best = i, best_age = V[i].age;
  if (best >= 0)
    return best;
  for (int i = 0; i < NVOICE; i++) /* oldest of this track */
    if (V[i].trk == trk && V[i].age < best_age)
      best = i, best_age = V[i].age;
  if (best >= 0)
    return best;
  for (int i = 0; i < NVOICE; i++)
    if (V[i].age < best_age)
      best = i, best_age = V[i].age;
  return best < 0 ? 0 : best;
}

static void voice_start(voice_t *v, int trk, int note, int vel, int legato) {
  const patch_t *p = pt(trk);
  v->trk = (uint8_t)trk;
  v->note = (uint8_t)note;
  v->vel = (uint8_t)vel;
  v->gate = 1;
  v->fast = 0;
  v->age = ++age_ctr;
  v->target8 = note << 8;
  if (!v->active || !p->glide)
    v->pitch8 = v->target8;
  if (!legato) {
    v->stage = 1;
    v->fstage = 1;
    v->ienv = EFULL;
    v->vfade = 0;
    if (!v->active) {
      v->aenv = 0;
      v->fenv = 0;
      v->amp_prev = 0;
      v->f.s1 = v->f.s2 = 0;
      v->ph1 = lt_rand(&v->nz);
      v->ph2 = lt_rand(&v->nz);
      v->phs = 0;
      v->phm = 0;
      v->fbz = 0;
      v->lfo_ph = lt_rand(&v->nz);
    }
    if (p->eng == ENG_FM && v->aenv < (EFULL >> 6)) {
      v->ph1 = 0, v->phm = 0, v->fbz = 0;   /* same bark on every fresh note; a sounding voice keeps its phase (no click) */
    }
    if (p->eng == ENG_KS)
      ks_excite(v, p);
  }
  v->active = 1;
}

void synth_note_on(int trk, int note, int vel) {
  if (trk < 1 || trk >= NTRK || note <= 0 || note > 127)
    return;
  const patch_t *p = pt(trk);
  if (vel < 1)
    vel = 1;
  if (p->mono) {
    int t = trk - 1;
    /* push on the stack */
    int n = mstack_n[t];
    for (int i = 0; i < n; i++)
      if (mstack[t][i] == note) {
        for (int j = i; j < n - 1; j++)
          mstack[t][j] = mstack[t][j + 1];
        n--;
        break;
      }
    if (n == 8) {
      for (int j = 0; j < 7; j++)
        mstack[t][j] = mstack[t][j + 1];
      n = 7;
    }
    mstack[t][n++] = (uint8_t)note;
    mstack_n[t] = (uint8_t)n;
    for (int i = 0; i < NVOICE; i++)
      if (V[i].active && V[i].trk == trk) {
        int legato = V[i].gate && p->glide;
        voice_start(&V[i], trk, note, vel, legato);
        return;
      }
    voice_start(&V[voice_alloc(trk)], trk, note, vel, 0);
    return;
  }
  /* retrigger the same note on the same voice (no doubled voices) */
  for (int i = 0; i < NVOICE; i++)
    if (V[i].active && V[i].trk == trk && V[i].note == note) {
      voice_start(&V[i], trk, note, vel, 0);
      return;
    }
  voice_start(&V[voice_alloc(trk)], trk, note, vel, 0);
}

void synth_note_off(int trk, int note) {
  if (trk < 1 || trk >= NTRK)
    return;
  const patch_t *p = pt(trk);
  if (p->mono) {
    int t = trk - 1, n = mstack_n[t];
    for (int i = 0; i < n; i++)
      if (mstack[t][i] == note) {
        for (int j = i; j < n - 1; j++)
          mstack[t][j] = mstack[t][j + 1];
        n--;
        break;
      }
    mstack_n[t] = (uint8_t)n;
    for (int i = 0; i < NVOICE; i++)
      if (V[i].active && V[i].trk == trk && V[i].gate) {
        if (n > 0 && V[i].note == note) {
          int vel = V[i].vel;
          voice_start(&V[i], trk, mstack[t][n - 1], vel, 1); /* fall back to the note still held */
        } else if (n == 0) {
          V[i].gate = 0;
          V[i].stage = 4;
          V[i].fstage = 4;
        }
      }
    return;
  }
  for (int i = 0; i < NVOICE; i++)
    if (V[i].active && V[i].trk == trk && V[i].note == note && V[i].gate) {
      V[i].gate = 0;
      V[i].stage = 4;
      V[i].fstage = 4;
    }
}

void synth_all_off(int trk) {
  for (int i = 0; i < NVOICE; i++)
    if (V[i].active && (trk < 0 || V[i].trk == trk)) {
      V[i].gate = 0;
      V[i].stage = 4;
      V[i].fstage = 4;
    }
  if (trk < 0)
    memset(mstack_n, 0, sizeof mstack_n);
  else if (trk >= 1)
    mstack_n[trk - 1] = 0;
}

void synth_patch_changed(int trk) { (void)trk; }
int synth_active(void) {
  int n = 0;
  for (int i = 0; i < NVOICE; i++)
    n += V[i].active && !V[i].fast;
  return n;
}

/* envelope step (control rate). t: time params, returns 0 when the envelope has ended */
static int env_step(int32_t *e, uint8_t *stage, int a, int d, int s, int r, int gate) {
  int32_t sus = (int32_t)((uint32_t)s * (EFULL / 127));
  switch (*stage) {
  case 1: /* attack: an RC curve aimed above the top, like an analog envelope */
    *e += mul16((EFULL + (EFULL >> 2)) - *e, LT_ENV_COEF[a]);
    if (*e >= EFULL) {
      *e = EFULL;
      *stage = 2;
    }
    break;
  case 2:
    *e += mul16(sus - *e, LT_ENV_COEF[d]);
    if (*e - sus < (EFULL >> 12))
      *stage = 3;
    break;
  case 3:
    *e = sus;
    break;
  case 4:
    *e += mul16(-*e, LT_ENV_COEF[r]);
    if (*e < (EFULL >> 13)) {
      *e = 0;
      *stage = 0;
      return 0;
    }
    break;
  default:
    return 0;
  }
  if (!gate && *stage && *stage < 4)
    *stage = 4;
  return 1;
}

static int32_t trk_buf[NMEL][2 * SUB];   /* each instrument track in stereo: voices spread across it */
static const uint8_t CAT_SPREAD[NCAT] = {8, 16, 0, 0, 14, 8, 10};   /* keys pad lead bass strings pluck bell */

/* render n (= SUB) frames into the buses */
void synth_render(int32_t *dry, int32_t *rev, int32_t *dly, int32_t *cho, uint32_t n, const int32_t *g) {
  memset(trk_buf, 0, sizeof trk_buf);
  /* over the voice cap (the chip is busy): the oldest voices fade out fast, even held ones */
  {
    int active = 0;
    for (int i = 0; i < NVOICE; i++)
      active += V[i].active && !V[i].fast;
    while (active > voice_cap) {
      int old = -1;
      for (int i = 0; i < NVOICE; i++)
        if (V[i].active && !V[i].fast && (old < 0 || V[i].age < V[old].age))
          old = i;
      if (old < 0)
        break;
      V[old].fast = 1;
      V[old].gate = 0;
      V[old].stage = 4;
      V[old].fstage = 4;
      active--;
    }
  }
  int any[NMEL] = {0};
  for (int vi = 0; vi < NVOICE; vi++) {
    voice_t *v = &V[vi];
    if (!v->active)
      continue;
    const patch_t *p = pt(v->trk);
    const track_t *t = &P.trk[v->trk];
    int dm = t->decay / 2;
    /* ---- control rate */
    int alive = env_step(&v->aenv, &v->stage, clamp7(p->aa + dm / 2), clamp7(p->ad + dm), p->as, v->fast ? 12 : clamp7(p->ar + dm), v->gate);
    env_step(&v->fenv, &v->fstage, clamp7(p->fa + dm / 2), clamp7(p->fd + dm), p->fs, clamp7(p->fr + dm), v->gate);
    if (!alive) {
      v->active = 0;
      continue;
    }
    if (p->eng == ENG_FM)
      v->ienv -= mul16(v->ienv, LT_ENV_COEF[p->idecay]);
    if (p->glide && v->pitch8 != v->target8) {
      int32_t d = v->target8 - v->pitch8;
      int32_t step = mul16(d, LT_ENV_COEF[clamp7(p->glide)]);
      if (step == 0)
        step = d > 0 ? 1 : -1;
      v->pitch8 += step;
    }
    v->lfo_ph += LT_LFO_INC[p->lrate];
    int32_t lfo = sin_q(v->lfo_ph);
    if (v->vfade < 32767)
      v->vfade += p->vdelay ? (int32_t)(LT_ENV_COEF[p->vdelay] >> 1) : 32767;
    if (v->vfade > 32767)
      v->vfade = 32767;
    int32_t vibd = mul15(mul15(lfo, p->vib * 2), v->vfade);       /* 1/256 semitone units */
    int32_t pitch = v->pitch8 + vibd;
    uint32_t inc1 = pitch_inc(pitch);
    int32_t cut = (p->cutoff << 8) + (t->tone << 8) + (((v->note - 60) * p->ktrack) << 1) +
                  ((((v->fenv >> 8) * p->fenv) >> 8) * (160 + v->vel) >> 8) + mul15(lfo, p->wob * 64);
    svf_c fc;
    svf_set(&fc, cut, p->reso);
    /* amp: env, velocity, level, tremolo; squared env for a natural decay */
    int32_t e15 = v->aenv >> 9;
    e15 = mul15(e15, e15) + (e15 >> 2);
    if (e15 > 32767) e15 = 32767;
    int32_t vg = 11000 + v->vel * 170;
    int32_t amp = mul15(mul15(e15, vg), LT_LEVEL[p->level]);
    if (p->trem)
      amp = mul15(amp, 32767 - mul15((lfo + 32767) >> 1, p->trem * 200));
    int32_t a0 = v->amp_prev, da = (amp - a0) / (int32_t)n;
    v->amp_prev = amp;
    int32_t *tb = trk_buf[v->trk - 1];
    int32_t vo[SUB];
    any[v->trk - 1] = 1;
    int ft = p->ftype;
    /* ---- per sample */
    if (p->eng == ENG_VA) {
      uint32_t inc2 = pitch_inc(pitch + (p->semi2 << 8) + p->detune);
      uint32_t incs = inc1 >> 1;
      uint32_t pw = (uint32_t)(p->pw + 1) << 25;
      int32_t g2 = p->mix * 258, g1 = 32767 - (g2 >> 1);
      int32_t gs = p->sub * 200, gn = p->noise * 160;
      int32_t drv = p->drive ? 32768 + p->drive * 700 : 0;
      int32_t ob[SUB];
      osc_fill(ob, p->w1, &v->ph1, inc1, pw, &v->nz, n, g1, 0);
      if (g2)
        osc_fill(ob, p->w2, &v->ph2, inc2, pw, &v->nz, n, g2, 1);
      if (gs)
        osc_fill(ob, W_SIN, &v->phs, incs, 0, &v->nz, n, gs, 1);
      if (gn) {
        uint32_t dummy = 0;
        osc_fill(ob, W_NOISE, &dummy, 0, 0, &v->nz, n, gn, 1);
      }
      for (uint32_t i = 0; i < n; i++) {
        int32_t s = ob[i];
        if (drv)
          s = sat(mul16(s, (uint32_t)drv >> 1) * 2);
        s = svf_run(&v->f, &fc, s >> 1, ft);
        int32_t o = mul15(CLAMP(s, -65535, 65535), a0);
        a0 += da;
        vo[i] = o;
      }
    } else if (p->eng == ENG_FM) {
      uint32_t incm = (inc1 >> 2) * p->ratio;
      /* index: depth x envelope x velocity (harder = brighter, like a real tine) */
      int32_t ie = v->ienv >> 9;
      uint32_t ev = (uint32_t)((ie * (12000 + v->vel * 160)) >> 15);
      uint32_t idx = ((uint32_t)p->index * 980u * ev) >> 15;
      uint32_t fbk = (uint32_t)p->fb * 200u;
      int32_t drv = p->drive ? 32768 + p->drive * 700 : 0;
      /* the tine: a high partial (semi2 = its harmonic) that rings out fast, like a struck tine or bar */
      uint32_t inct = p->semi2 > 0 ? inc1 * (uint32_t)p->semi2 : 0;
      int32_t gt = mul15(mul15(ie, ie), p->mix * 258);
      for (uint32_t i = 0; i < n; i++) {
        int32_t m = sin_q(v->phm + (uint32_t)v->fbz * fbk);
        v->fbz = (m + v->fbz) >> 1;
        int32_t c = sin_q(v->ph1 + (uint32_t)m * idx);
        v->phm += incm;
        v->ph1 += inc1;
        int32_t s = c;
        if (inct) {
          s += mul15(sin_q(v->ph2), gt);
          v->ph2 += inct;
        }
        if (drv)
          s = sat(mul16(s, (uint32_t)drv >> 1) * 2);
        s = svf_run(&v->f, &fc, s >> 1, ft);
        int32_t o = mul15(CLAMP(s, -65535, 65535), a0);
        a0 += da;
        vo[i] = o;
      }
    } else { /* KS */
      int16_t *b = ks_buf[vi];
      uint32_t mask = KS_LEN - 1u, fr = v->ks_frac, d = v->ks_d;
      uint32_t bright = (uint32_t)p->fb * 516u;   /* 0..65535: how little the loop filter darkens */
      for (uint32_t i = 0; i < n; i++) {
        uint32_t r = (v->ks_pos - d) & mask;
        int32_t y0 = b[r], y1 = b[(r - 1u) & mask];
        int32_t y = y0 + mul16(y1 - y0, fr);
        int32_t avg = (y + v->ks_prev) >> 1;
        int32_t lp = avg + mul16(y - avg, bright);
        v->ks_prev = (int16_t)y;
        int32_t w = mul16(lp, v->ks_damp);
        b[v->ks_pos] = (int16_t)CLAMP(w, -32767, 32767);
        v->ks_pos = (uint16_t)((v->ks_pos + 1u) & mask);
        int32_t s = svf_run(&v->f, &fc, y, ft);   /* a string is quieter than an oscillator: no halving */
        int32_t o = mul15(CLAMP(s, -65535, 65535), a0);
        a0 += da;
        vo[i] = o;
      }
    }
    /* place the voice: chord tones fan out by pitch (a fixed spot per note, so a chord always looks the same) */
    int spread = CAT_SPREAD[p->cat < NCAT ? p->cat : 0];
    if (spread) {
      int pos = CLAMP(32 + ((int)(v->note * 7u % 5u) - 2) * spread / 2, 0, 64);
      int32_t gl = LT_PAN[64 - pos], gr = LT_PAN[pos];   /* -3 dB in the middle, as the track pan (both <= 32767) */
      for (uint32_t i = 0; i < n; i++) {
        int32_t a = mul15(vo[i], gl), b = mul15(vo[i], gr);   /* |vo| < 2^16: the products stay in 32 bits */
        tb[2 * i] += a + (a >> 1) - (a >> 3) - (a >> 5);      /* x 1.34: back to unity in the middle */
        tb[2 * i + 1] += b + (b >> 1) - (b >> 3) - (b >> 5);
      }
    } else {
      for (uint32_t i = 0; i < n; i++) {
        tb[2 * i] += vo[i];
        tb[2 * i + 1] += vo[i];
      }
    }
  }
  /* ---- tracks -> buses: pan, sends */
  for (int t = 0; t < NMEL; t++) {
    if (!any[t])
      continue;
    int trk = t + 1;
    const track_t *tr = &P.trk[trk];
    const patch_t *p = pt(trk);
    int32_t gain = g[trk];
    if (!gain)
      continue;
    int pan = CLAMP(tr->pan + 32, 0, 64);
    int32_t gl = mul15(gain, LT_PAN[64 - pan]), gr = mul15(gain, LT_PAN[pan]);
    int32_t gv = mul15(gain, tr->space * 258), gd = mul15(gain, tr->echo * 258), gc = mul15(gain, p->chorus * 258);
    int32_t *tb = trk_buf[t];
    for (uint32_t i = 0; i < n; i++) {
      int32_t l = CLAMP(tb[2 * i], -65535, 65535), r = CLAMP(tb[2 * i + 1], -65535, 65535), s = (l + r) >> 1;
      dry[2 * i] += mul15(l, gl);
      dry[2 * i + 1] += mul15(r, gr);
      rev[i] += mul15(s, gv);
      dly[i] += mul15(s, gd);
      cho[i] += mul15(s, gc);
    }
  }
}

/* ---- presets */
void track_set_preset(int trk, int preset) {
  if (trk == 0) {
    preset = ((preset % KITS_N) + KITS_N) % KITS_N;
    P.trk[0].preset = (uint8_t)preset;
    P.kit = KITS[preset];
    return;
  }
  preset = ((preset % LIB_N) + LIB_N) % LIB_N;
  P.trk[trk].preset = (uint8_t)preset;
  P.pat[trk - 1] = LIB[preset];
  P.trk[trk].space = LIB[preset].space;
  P.trk[trk].echo = LIB[preset].echo;
}
