/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN project storage: the settings area holds SETTINGS_MAX (~12 KiB). A full project in RAM is
 * bigger (8 sections x 6 tracks x 64 steps), so only the steps that hold something are written. */
#include "lt.h"

#define MAGIC 0x4E544E4Cu /* "LNTN" */
#define VERSION 1
static uint8_t sbuf[SETTINGS_MAX] POOL;

typedef struct {
  uint8_t *p;
  uint32_t n, cap;
  int err;
} wr_t;
static void wb(wr_t *w, const void *d, uint32_t n) {
  if (w->n + n > w->cap) {
    w->err = 1;
    return;
  }
  memcpy(w->p + w->n, d, n);
  w->n += n;
}
static void w8(wr_t *w, uint32_t v) {
  uint8_t b = (uint8_t)v;
  wb(w, &b, 1);
}

int store_save(void) {
  wr_t w = {sbuf, 0, SETTINGS_MAX, 0};
  uint32_t magic = MAGIC;
  wb(&w, &magic, 4);
  w8(&w, VERSION);
  w8(&w, sizeof(patch_t));
  w8(&w, sizeof(kit_t));
  w8(&w, sizeof(track_t));
  wb(&w, &P.bpm10, 2);
  w8(&w, P.swing);
  w8(&w, P.key);
  w8(&w, P.scale);
  w8(&w, P.chain_len);
  wb(&w, P.trk, sizeof P.trk);
  wb(&w, P.pat, sizeof P.pat);
  wb(&w, &P.kit, sizeof P.kit);
  wb(&w, &P.fx, sizeof P.fx);
  wb(&w, P.chain, sizeof P.chain);
  for (int s = 0; s < NSEC; s++) {
    const section_t *S = &P.sec[s];
    w8(&w, S->bars);
    w8(&w, S->used);
    int c = 0;
    for (int i = 0; i < NSTEP; i++)
      c += S->drum[i] != 0;
    w8(&w, c);
    for (int i = 0; i < NSTEP; i++)
      if (S->drum[i]) {
        w8(&w, i);
        wb(&w, &S->drum[i], 2);
      }
    for (int t = 0; t < NMEL; t++) {
      c = 0;
      for (int i = 0; i < NSTEP; i++)
        c += S->mel[t][i].len != 0;
      w8(&w, c);
      for (int i = 0; i < NSTEP; i++)
        if (S->mel[t][i].len) {
          w8(&w, i);
          wb(&w, &S->mel[t][i], sizeof(mstep_t));
        }
    }
  }
  if (w.err)
    return -2; /* full */
  memset(sbuf + w.n, 0, SETTINGS_MAX - w.n);   /* always the full area: the platform's header holds the length */
  return settings_save(sbuf, SETTINGS_MAX) ? -1 : 0;
}

static int rb(const uint8_t **p, const uint8_t *end, void *d, uint32_t n) {
  if (*p + n > end)
    return -1;
  memcpy(d, *p, n);
  *p += n;
  return 0;
}

int store_load(void) {
  uint32_t n = SETTINGS_MAX;
  if (settings_load(sbuf, n) != 0)
    return -1;
  const uint8_t *p = sbuf, *end = sbuf + n;
  uint32_t magic;
  uint8_t v[4];
  if (rb(&p, end, &magic, 4) || magic != MAGIC || rb(&p, end, v, 4) || v[0] != VERSION || v[1] != sizeof(patch_t) ||
      v[2] != sizeof(kit_t) || v[3] != sizeof(track_t))
    return -1;
  static project_t T POOL;
  T = P;
  if (rb(&p, end, &T.bpm10, 2) || rb(&p, end, &T.swing, 1) || rb(&p, end, &T.key, 1) || rb(&p, end, &T.scale, 1) ||
      rb(&p, end, &T.chain_len, 1) || rb(&p, end, T.trk, sizeof T.trk) || rb(&p, end, T.pat, sizeof T.pat) ||
      rb(&p, end, &T.kit, sizeof T.kit) || rb(&p, end, &T.fx, sizeof T.fx) || rb(&p, end, T.chain, sizeof T.chain))
    return -1;
  memset(T.sec, 0, sizeof T.sec);
  for (int s = 0; s < NSEC; s++) {
    section_t *S = &T.sec[s];
    uint8_t c, i;
    if (rb(&p, end, &S->bars, 1) || rb(&p, end, &S->used, 1) || rb(&p, end, &c, 1))
      return -1;
    while (c--) {
      if (rb(&p, end, &i, 1) || i >= NSTEP || rb(&p, end, &S->drum[i], 2))
        return -1;
    }
    for (int t = 0; t < NMEL; t++) {
      if (rb(&p, end, &c, 1))
        return -1;
      while (c--) {
        if (rb(&p, end, &i, 1) || i >= NSTEP || rb(&p, end, &S->mel[t][i], sizeof(mstep_t)))
          return -1;
      }
    }
  }
  P = T;
  project_sanitize();
  return 0;
}

/* every value that indexes a table or an array, back in range (a damaged or older save can't crash anything) */
static void c7(uint8_t *v) { if (*v > 127) *v = 127; }
void project_sanitize(void) {
  if (P.bpm10 < 600 || P.bpm10 > 1800) P.bpm10 = 900;
  if (P.swing > 100) P.swing = 100;
  P.key %= 12;
  P.scale %= NSCALE;
  if (P.chain_len < 1 || P.chain_len > NCHAIN) P.chain_len = 1;
  for (int i = 0; i < NCHAIN; i++) {
    P.chain[i].sec %= NSEC;
    if (P.chain[i].reps < 1 || P.chain[i].reps > 8) P.chain[i].reps = 1;
  }
  for (int t = 0; t < NTRK; t++) {
    track_t *r = &P.trk[t];
    c7(&r->vol); c7(&r->space); c7(&r->echo); c7(&r->duck);
    r->pan = (int8_t)CLAMP(r->pan, -32, 32);
    r->mute = r->mute ? 1 : 0;
    if (t) r->preset = (uint8_t)(r->preset % LIB_N); else r->preset = (uint8_t)(r->preset % KITS_N);
  }
  for (int i = 0; i < NMEL; i++) {
    patch_t *p = &P.pat[i];
    uint8_t *u[] = {&p->detune, &p->mix, &p->sub, &p->noise, &p->pw, &p->index, &p->idecay, &p->fb, &p->cutoff, &p->reso,
                    &p->ktrack, &p->drive, &p->aa, &p->ad, &p->as, &p->ar, &p->fa, &p->fd, &p->fs, &p->fr, &p->lrate,
                    &p->vib, &p->wob, &p->trem, &p->vdelay, &p->glide, &p->level, &p->chorus, &p->space, &p->echo};
    for (unsigned k = 0; k < sizeof u / sizeof u[0]; k++) c7(u[k]);
    if (p->eng > ENG_KS) p->eng = ENG_VA;
    if (p->w1 > W_NOISE) p->w1 = W_SAW;
    if (p->w2 > W_NOISE) p->w2 = W_SAW;
    if (p->ftype > F_HP) p->ftype = F_LP;
    if (p->ratio < 1 || p->ratio > 64) p->ratio = 4;
    if (p->cat >= NCAT) p->cat = 0;
    p->name[sizeof p->name - 1] = 0;
  }
  for (int l = 0; l < NDRUM; l++) {
    dvoice_t *v = &P.kit.v[l];
    c7(&v->tune); c7(&v->decay); c7(&v->tone); c7(&v->snap); c7(&v->level);
    if (v->model > DM_ZAP) v->model = DM_KICK;
    v->pan = (int8_t)CLAMP(v->pan, -32, 32);
  }
  c7(&P.kit.crush); c7(&P.kit.drive); c7(&P.kit.space);
  P.kit.name[sizeof P.kit.name - 1] = 0;
  uint8_t *f[] = {&P.fx.size, &P.fx.damp, &P.fx.predelay, &P.fx.rlevel, &P.fx.dfb, &P.fx.dtone, &P.fx.dlevel, &P.fx.drive, &P.fx.glue, &P.fx.pump, &P.fx.width};
  for (unsigned k = 0; k < sizeof f / sizeof f[0]; k++) c7(f[k]);
  if (P.fx.dtime > 6) P.fx.dtime = 3;
  for (int s = 0; s < NSEC; s++) {
    section_t *S = &P.sec[s];
    if (S->bars != 1 && S->bars != 2 && S->bars != 4) S->bars = 4;
    for (int t = 0; t < NMEL; t++)
      for (int i = 0; i < NSTEP; i++) {
        mstep_t *m = &S->mel[t][i];
        if (m->len > 64) m->len = 64;
        for (int k = 0; k < 4; k++) if (m->note[k] > 127) m->note[k] = 0;
        if (m->len && !m->vel) m->vel = 100;
        c7(&m->vel);
      }
  }
}
