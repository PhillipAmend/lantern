/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN sequencer: the transport, sections and the song, the keys played live, recording, chords
 * and the arpeggiator. All of it runs in the audio thread (seq_block per SUB frames,
 * seq_live_keys once per block), so a played note is heard within one block (5.8 ms) and lands
 * in the pattern exactly where it was heard. The UI talks to it through seq_cmd / the event ring. */
#include "lt.h"
#include "lt_dsp.h"

/* ---- UI -> audio */
typedef struct {
  uint8_t trk, note, vel, on;
} ev_t;
static ev_t ring[32];
static volatile uint8_t ring_w, ring_r;
volatile uint8_t seq_cmd;   /* 1 start, 2 stop */

void seq_midi(int note, int vel, int on) { seq_preview(0xFF, note, vel, on ? 1 : 0); }

void seq_preview(int trk, int note, int vel, int on) {
  uint8_t w = ring_w, nw = (uint8_t)((w + 1u) & 31u);
  if (nw == ring_r)
    return;
  ring[w] = (ev_t){(uint8_t)trk, (uint8_t)note, (uint8_t)vel, (uint8_t)on};
  ring_w = nw;
}

/* ---- the transport */
static int32_t spd8;          /* frames per step, Q8 (straight) */
static int32_t ctr8;          /* frames into the step, Q8 */
static int32_t cur_len8;      /* this step's length with swing */
static uint8_t pass_id;       /* bumps every time the section loops (recording: add vs replace) */
static uint8_t rec_pass[NMEL][NSTEP];
static int16_t rec_guard[NTRK];   /* a step just recorded live: don't play it again this pass */
static int16_t dguard_step = -1;  /* the same for drums, per lane: only the drums just played are skipped */
static uint8_t dguard_mask;
static int32_t clk8, clk_len8;    /* MIDI clock out: 24 per beat, straight (no swing) */
static uint8_t free_step;     /* the arp's clock when the transport is stopped */
static int32_t free_ctr8;

typedef struct {
  uint8_t note, trk;
  int32_t left;               /* frames until the note-off */
} off_t;
static off_t offs[48];

static void off_add(int trk, int note, int32_t frames) {
  for (int i = 0; i < 48; i++) /* a note already waiting for its off: move its time */
    if (offs[i].note == note && offs[i].trk == trk) {
      offs[i].left = frames;
      return;
    }
  for (int i = 0; i < 48; i++)
    if (!offs[i].note) {
      offs[i] = (off_t){(uint8_t)note, (uint8_t)trk, frames};
      return;
    }
}

static int32_t step_len8(int step) {
  int32_t sw = (spd8 >> 8) * P.swing / 300;   /* 0 .. 1/3 step */
  return spd8 + ((step & 1) ? -(sw << 8) : (sw << 8));
}

static void tempo_update(void) {
  /* frames per 16th = 44100 * 60 / (bpm * 4) = 6615000 / bpm10; Q8 */
  uint32_t b = P.bpm10 < 300 ? 300 : P.bpm10 > 2400 ? 2400 : P.bpm10;
  spd8 = (int32_t)((6615000u / b) << 8) + (int32_t)(((6615000u % b) << 8) / b);
}

static int sec_steps(int s) { return (P.sec[s].bars ? P.sec[s].bars : 1) * 16; }

void seq_init(void) {
  memset(offs, 0, sizeof offs);
  memset(rec_guard, 0xFF, sizeof rec_guard);
  tempo_update();
  ctr8 = 0;
  cur_len8 = spd8;
}

/* ---- chords: diatonic, built on the scale's degrees, voice-led to stay near the last one */
static int32_t last_center = 60 << 4;

int seq_chord(int note, int mode, uint8_t out[4]) {
  const uint8_t *sc = SCALES[P.scale % NSCALE];
  int pc = ((note - P.key) % 12 + 12) % 12, deg = 0;
  for (int d = 0; d < 7; d++)
    if (sc[d] <= pc)
      deg = d;
  int root = note - (pc - sc[deg]);
  int n = mode == KM_SEVEN ? 4 : 3, tones[4];
  for (int i = 0; i < n; i++) {
    int dd = deg + 2 * i;
    tones[i] = root + sc[dd % 7] - sc[deg] + 12 * (dd / 7);
  }
  /* pick the inversion closest to the last chord (smooth movement, no jumps) */
  int best[4], bestd = 1 << 30;
  int center_target = (int)(last_center >> 4);
  for (int inv = 0; inv < n; inv++)
    for (int oct = -1; oct <= 0; oct++) {
      int c[4], sum = 0;
      for (int i = 0; i < n; i++) {
        c[i] = tones[i] + 12 * oct + (i < inv ? 12 : 0);
        sum += c[i];
      }
      int ctr = sum / n, d = ctr - center_target;
      d = d < 0 ? -d : d;
      /* keep the chord near the keyboard octave the player is in */
      int rd = ctr - (note + 4);
      d += (rd < 0 ? -rd : rd) / 3;
      if (d < bestd) {
        bestd = d;
        for (int i = 0; i < n; i++)
          best[i] = c[i];
      }
    }
  int sum = 0;
  for (int i = 0; i < 4; i++) {
    out[i] = i < n ? (uint8_t)CLAMP(best[i], 1, 127) : 0;
    if (i < n)
      sum += best[i];
  }
  last_center += (((sum / n) << 4) - last_center) >> 1;
  return n;
}

/* ---- firing a step */
static void fire_step(int step) {
  section_t *s = &P.sec[L.cur_sec];
  if (!P.trk[0].mute) {
    dstep_t d = s->drum[step];
    uint8_t skip = dguard_step == step ? dguard_mask : 0;
    if (d)
      for (int l = 0; l < NDRUM; l++) {
        uint32_t v = DGET(d, l);
        if (v && !(skip >> l & 1u))
          drums_hit(l, v == 1 ? 50 : v == 2 ? 100 : 127);
      }
  }
  if (dguard_step == step)
    dguard_step = -1, dguard_mask = 0;
  for (int t = 0; t < NMEL; t++) {
    int trk = t + 1;
    if (rec_guard[trk] == step) {
      rec_guard[trk] = -1;
      continue;
    }
    if (P.trk[trk].mute)
      continue;
    const mstep_t *m = &s->mel[t][step];
    if (!m->len)
      continue;
    int32_t gate = (spd8 >> 8) * m->len - 300;
    if (gate < 600)
      gate = 600;
    for (int k = 0; k < 4; k++)
      if (m->note[k]) {
        synth_note_on(trk, m->note[k], m->vel);
        off_add(trk, m->note[k], gate);
      }
    L.act[trk] = 255;
  }
}

static void section_end(void) {
  pass_id++;
  if (L.song_mode && P.chain_len) {
    if (++L.chain_rep >= P.chain[L.chain_pos].reps) {
      L.chain_rep = 0;
      L.chain_pos = (uint8_t)((L.chain_pos + 1u) % P.chain_len);
    }
    L.cur_sec = L.next_sec = P.chain[L.chain_pos].sec;
  } else if (L.next_sec != L.cur_sec) {
    L.cur_sec = L.next_sec;
  }
}

void seq_start(void) {
  tempo_update();
  memset(rec_guard, 0xFF, sizeof rec_guard);
  if (L.song_mode && P.chain_len) {
    L.chain_pos = 0;
    L.chain_rep = 0;
    L.cur_sec = L.next_sec = P.chain[0].sec;
  } else {
    L.cur_sec = L.next_sec;
  }
  L.step = 0;
  ctr8 = 0;
  cur_len8 = spd8;
  dguard_step = -1;
  L.countin = L.rec ? 16 : 0;   /* recording from a stop: one bar of clicks first */
  L.playing = 1;
  L.beat_pulse++;
  clk8 = 0;
  clk_len8 = spd8 / 6;
  if (!L.countin) {
    cur_len8 = step_len8(0);
    midi_send(0xFA, 0, 0);
    midi_send(0xF8, 0, 0);
    fire_step(0);
  }
}

void seq_stop(void) {
  if (L.playing && !L.countin)
    midi_send(0xFC, 0, 0);
  L.playing = 0;
  L.countin = 0;
  for (int i = 0; i < 48; i++)
    if (offs[i].note) {
      synth_note_off(offs[i].trk, offs[i].note);
      offs[i].note = 0;
    }
}

/* ---- live keys */
static uint32_t kprev;
static uint8_t kchord[KEY_COUNT][4];   /* what each held key is sounding */
static uint8_t ktrk[KEY_COUNT];
static uint8_t krec_step[KEY_COUNT];   /* where its recording landed (for the length) */
static uint8_t krec_on[KEY_COUNT];
static uint32_t kpress_frames[KEY_COUNT];
/* arp */
static uint8_t arp_i, arp_note_on, arp_trk;

static const int8_t WHITE_OF[KEY_COUNT] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6, 7, -1, 8, -1, 9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15};
static const int8_t BLACK_OF[KEY_COUNT] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, 4, -1, -1, 5, -1, 6, -1, 7, -1, -1, 8, -1, 9, -1, -1, 10, -1};

/* where a note played now lands: the nearest step; sets the guard when it is the next one */
static int rec_target(int trk, int *guard) {
  int total = sec_steps(L.cur_sec);
  int st = L.step;
  *guard = 0;
  if (ctr8 * 2 >= cur_len8) {
    st = (st + 1) % total;
    *guard = 1;
  }
  if (*guard && trk)
    rec_guard[trk] = (int16_t)st;
  return st;
}

static void rec_note(int trk, int key, const uint8_t *notes, int n, int vel) {
  if (!(L.rec && L.playing) || L.countin)
    return;
  int guard, st = rec_target(trk, &guard);
  section_t *s = &P.sec[L.cur_sec];
  s->used = 1;
  if (trk == 0) {
    if (guard) {
      if (dguard_step != st)
        dguard_step = (int16_t)st, dguard_mask = 0;
      for (int i = 0; i < n; i++)
        dguard_mask |= (uint8_t)(1u << notes[i]);
    }
    for (int i = 0; i < n; i++) {
      int l = notes[i], v = vel < 70 ? 1 : vel > 120 ? 3 : 2;
      uint32_t old = DGET(s->drum[st], l);
      if ((uint32_t)v > old)
        s->drum[st] = DSET(s->drum[st], l, v);
    }
    return;
  }
  mstep_t *m = &s->mel[trk - 1][st];
  if (rec_pass[trk - 1][st] != pass_id || !m->len) {
    memset(m->note, 0, 4);   /* a new pass replaces what was there */
    rec_pass[trk - 1][st] = pass_id;
  }
  for (int i = 0; i < n; i++) {
    int k;
    for (k = 0; k < 4; k++)
      if (m->note[k] == notes[i])
        break;
    if (k == 4)
      for (k = 0; k < 4; k++)
        if (!m->note[k]) {
          m->note[k] = notes[i];
          break;
        }
  }
  m->vel = (uint8_t)vel;
  m->len = 1;
  if (key >= 0) {
    krec_step[key] = (uint8_t)st;
    krec_on[key] = 1;
    kpress_frames[key] = L.frames;
  }
}

static void rec_release(int key) {
  if (key < 0 || !krec_on[key])
    return;
  krec_on[key] = 0;
  if (!(L.rec && L.playing))
    return;
  int trk = ktrk[key];
  if (trk == 0)
    return;
  uint32_t held = L.frames - kpress_frames[key];
  if (held > (1u << 22))
    held = 1u << 22;
  int len = (int)((held * 256u + (uint32_t)spd8 / 2u) / (uint32_t)spd8);   /* no 64-bit division on the FM-1 */
  len = CLAMP(len, 1, 64);
  mstep_t *m = &P.sec[L.cur_sec].mel[trk - 1][krec_step[key]];
  if (m->len)
    m->len = (uint8_t)len;
}

static void set_brush(const uint8_t *notes, int n, int vel) {
  for (int i = 0; i < 4; i++)
    L.brush[i] = i < n ? notes[i] : 0;
  L.brush_n = (uint8_t)n;
  L.brush_vel = (uint8_t)vel;
}

static void key_down(int k) {
  int trk = L.sel, vel = 100;
  ktrk[k] = (uint8_t)trk;
  if (trk == 0) {
    int w = WHITE_OF[k], b = BLACK_OF[k], lane = -1;
    if (w >= 0)
      lane = w & 7, vel = w < 8 ? 105 : 55;
    else if (b >= 0 && b < 8)
      lane = b, vel = 127;
    if (lane < 0)
      return;
    drums_hit(lane, vel);
    L.drum_lane = (uint8_t)lane;
    kchord[k][0] = (uint8_t)(lane + 1);
    uint8_t ln = (uint8_t)lane;
    rec_note(0, k, &ln, 1, vel);
    return;
  }
  int note = KEY_FIRST_NOTE + k + 12 * L.oct - 12 * (trk == 1 ? 1 : 0); /* track 1 (bass) sits an octave down */
  uint8_t ch[4] = {0, 0, 0, 0};
  int n = 1;
  if (L.kmode == KM_NOTE || L.kmode == KM_ARP) {
    ch[0] = (uint8_t)CLAMP(note, 1, 127);
    if (L.kmode == KM_ARP)
      n = seq_chord(note, KM_TRIAD, ch);
  } else {
    n = seq_chord(note, L.kmode, ch);
  }
  for (int i = 0; i < 4; i++)
    kchord[k][i] = ch[i];
  if (L.kmode == KM_ARP) {
    arp_trk = (uint8_t)trk;
    return;   /* the arpeggiator plays it */
  }
  for (int i = 0; i < n; i++)
    synth_note_on(trk, ch[i], vel);
  set_brush(ch, n, vel);
  L.act[trk] = 255;
  rec_note(trk, k, ch, n, vel);
}

static void key_up(int k) {
  int trk = ktrk[k];
  if (trk == 0) {
    kchord[k][0] = 0;
    return;
  }
  if (L.kmode != KM_ARP || 1)
    for (int i = 0; i < 4; i++)
      if (kchord[k][i]) {
        /* only release a note no other held key still sounds */
        int still = 0;
        for (int j = 0; j < KEY_COUNT; j++)
          if (j != k && (kprev >> j & 1u))
            for (int q = 0; q < 4; q++)
              if (kchord[j][q] == kchord[k][i])
                still = 1;
        if (!still && L.kmode != KM_ARP)
          synth_note_off(trk, kchord[k][i]);
      }
  memset(kchord[k], 0, 4);
  rec_release(k);
}

/* a MIDI keyboard: notes play the selected track (drums: the General MIDI drum notes, or any 8 in a row) */
static uint32_t mpress[128 / 32];
static uint8_t mstep_of[128];
static uint32_t mframes[128];
static uint8_t mchord[128][4];   /* what each MIDI note is sounding (chord modes) */
static int8_t gm_lane(int note) {
  switch (note) {
  case 35: case 36: return 0;           /* kick */
  case 38: case 40: return 1;           /* snare */
  case 39: return 2;                    /* clap */
  case 42: case 44: return 3;           /* closed hat */
  case 46: return 4;                    /* open hat */
  case 41: case 43: case 45: case 47: case 48: case 50: return 5; /* toms */
  case 37: return 6;                    /* rim */
  case 56: case 54: case 70: case 49: case 51: return 7; /* cowbell, tambourine, maracas, cymbals */
  }
  return (int8_t)(((note % 12) + 12) % 12 < 8 ? note % 12 : -1);
}
static void midi_live(int note, int vel, int on) {
  int trk = L.sel;
  if (note < 0 || note > 127)
    return;
  if (trk == 0) {
    if (!on)
      return;
    int lane = gm_lane(note);
    if (lane < 0)
      return;
    drums_hit(lane, vel);
    L.drum_lane = (uint8_t)lane;
    uint8_t ln = (uint8_t)lane;
    rec_note(0, -1, &ln, 1, vel);
    return;
  }
  if (on) {
    uint8_t ch[4] = {(uint8_t)note, 0, 0, 0};
    int n = 1;
    if (L.kmode == KM_TRIAD || L.kmode == KM_SEVEN)   /* chord modes work from a MIDI keyboard too */
      n = seq_chord(note, L.kmode, ch);
    for (int i = 0; i < 4; i++)
      mchord[note][i] = ch[i];
    for (int i = 0; i < n; i++)
      synth_note_on(trk, ch[i], vel);
    L.act[trk] = 255;
    rec_note(trk, -1, ch, n, vel);
    set_brush(ch, n, vel);
    if (L.rec && L.playing && !L.countin) {
      int guard, st = L.step;
      if (ctr8 * 2 >= cur_len8)
        st = (st + 1) % sec_steps(L.cur_sec);
      (void)guard;
      mstep_of[note] = (uint8_t)st;
      mframes[note] = L.frames;
      mpress[note >> 5] |= 1u << (note & 31);
    }
  } else {
    for (int i = 0; i < 4; i++)
      if (mchord[note][i])
        synth_note_off(trk, mchord[note][i]);
    if (!mchord[note][0])
      synth_note_off(trk, note);
    memset(mchord[note], 0, 4);
    if (mpress[note >> 5] >> (note & 31) & 1u) {
      mpress[note >> 5] &= ~(1u << (note & 31));
      uint32_t held = L.frames - mframes[note];
      if (held > (1u << 22))
        held = 1u << 22;
      int len = CLAMP((int)((held * 256u + (uint32_t)spd8 / 2u) / (uint32_t)spd8), 1, 64);
      mstep_t *m = &P.sec[L.cur_sec].mel[trk - 1][mstep_of[note]];
      if (m->len)
        m->len = (uint8_t)len;
    }
  }
}

void seq_live_keys(void) {
  uint32_t now = keys_now() & ((1u << KEY_COUNT) - 1u);
  if (!L.keys_live)
    now = 0;   /* the UI owns the keys: release what was playing */
  uint32_t ch = now ^ kprev;
  if (ch) {
    uint32_t was = kprev;
    for (int k = 0; k < KEY_COUNT; k++)
      if (ch >> k & 1u) {
        if (now >> k & 1u) {
          kprev |= 1u << k;
          key_down(k);
        } else {
          kprev &= ~(1u << k);
          key_up(k);
        }
      }
    (void)was;
  }
  kprev = now;
  /* a MIDI keyboard, read here (the only reader of the platform's queue) so it is as quick as the keys */
  {
    uint8_t st, d1, d2;
    for (int guard = 0; guard < 32 && midi_read(&st, &d1, &d2); guard++) {
      uint8_t ty = st & 0xF0u;
      if (ty == 0x90 && d2)
        midi_live(d1, d2, 1);
      else if (ty == 0x80 || ty == 0x90)
        midi_live(d1, 0, 0);
    }
  }
  /* UI events */
  while (ring_r != ring_w) {
    ev_t e = ring[ring_r];
    ring_r = (uint8_t)((ring_r + 1u) & 31u);
    if (e.trk == 0xFF) {
      midi_live(e.note, e.vel, e.on);
      continue;
    }
    if (e.trk == 0) {
      if (e.on)
        drums_hit(e.note, e.vel);
    } else if (e.on) {
      synth_note_on(e.trk, e.note, e.vel);
      off_add(e.trk, e.note, (int32_t)(spd8 >> 8) * 2);
      L.act[e.trk] = 255;
    } else
      synth_note_off(e.trk, e.note);
  }
  if (seq_cmd == 1) {
    seq_cmd = 0;
    seq_start();
  } else if (seq_cmd == 2) {
    seq_cmd = 0;
    seq_stop();
  }
}

/* the arpeggiator: up through the held keys' chord tones, one note per 16th */
static void arp_tick(void) {
  if (L.kmode != KM_ARP || !L.keys_live || L.sel == 0)
    return;
  uint8_t pool[16];
  int n = 0;
  for (int k = 0; k < KEY_COUNT && n < 16; k++)
    if (kprev >> k & 1u)
      for (int q = 0; q < 4 && n < 16; q++)
        if (kchord[k][q]) {
          int dup = 0;
          for (int j = 0; j < n; j++)
            if (pool[j] == kchord[k][q])
              dup = 1;
          if (!dup)
            pool[n++] = kchord[k][q];
        }
  if (!n) {
    arp_i = 0;
    return;
  }
  for (int i = 1; i < n; i++) /* sort */
    for (int j = i; j > 0 && pool[j - 1] > pool[j]; j--) {
      uint8_t t = pool[j];
      pool[j] = pool[j - 1];
      pool[j - 1] = t;
    }
  /* up two octaves */
  int total = n * 2, i = arp_i % total;
  int note = pool[i % n] + 12 * (i / n);
  arp_i++;
  int trk = arp_trk ? arp_trk : L.sel;
  synth_note_on(trk, note, 96);
  off_add(trk, note, (spd8 >> 8) * 6 / 10);
  arp_note_on = (uint8_t)note;
  L.act[trk] = 255;
  uint8_t nn = (uint8_t)note;
  rec_note(trk, -1, &nn, 1, 96);
  set_brush(&nn, 1, 96);
}

void seq_block(uint32_t n) {
  /* note-offs */
  for (int i = 0; i < 48; i++)
    if (offs[i].note) {
      offs[i].left -= (int32_t)n;
      if (offs[i].left <= 0) {
        synth_note_off(offs[i].trk, offs[i].note);
        offs[i].note = 0;
      }
    }
  static uint16_t last_bpm;
  if (last_bpm != P.bpm10) {
    last_bpm = P.bpm10;
    tempo_update();
  }
  if (!L.playing) {
    L.cur_sec = L.next_sec;
    free_ctr8 += (int32_t)n << 8;
    if (free_ctr8 >= spd8) {
      free_ctr8 -= spd8;
      free_step++;
      arp_tick();
      if ((free_step & 3) == 0)
        L.beat_pulse++;
    }
    return;
  }
  ctr8 += (int32_t)n << 8;
  if (L.countin) {
    while (ctr8 >= cur_len8 && L.countin) {
      ctr8 -= cur_len8;
      if (--L.countin == 0) {            /* the count-in is over: the section starts now */
        cur_len8 = step_len8(0);
        L.beat_pulse++;
        clk8 = 0;
        midi_send(0xFA, 0, 0);
        midi_send(0xF8, 0, 0);
        fire_step(0);
      } else if ((L.countin & 3) == 0)
        L.beat_pulse++;
    }
    return;
  }
  clk8 += (int32_t)n << 8;
  while (clk_len8 > 0 && clk8 >= clk_len8) {
    clk8 -= clk_len8;
    midi_send(0xF8, 0, 0);
  }
  while (ctr8 >= cur_len8) {
    ctr8 -= cur_len8;
    int total = sec_steps(L.cur_sec);
    int st = L.step + 1;
    if (st >= total) {
      st = 0;
      section_end();
    }
    L.step = (uint8_t)st;
    cur_len8 = step_len8(st);
    if ((st & 3) == 0)
      L.beat_pulse++;
    fire_step(st);
    arp_tick();
  }
}

/* ---- editing helpers (UI thread) */
void seq_clear_track(int sec, int trk) {
  section_t *s = &P.sec[sec];
  if (trk == 0)
    memset(s->drum, 0, sizeof s->drum);
  else
    memset(s->mel[trk - 1], 0, sizeof s->mel[0]);
}

void seq_copy_section(int from, int to) {
  if (from == to)
    return;
  P.sec[to] = P.sec[from];
  P.sec[to].used = 1;
}
