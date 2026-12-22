/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN's screens and controls.
 *
 *   SELECT  track          PRESETS  sound / kit          ALGORITHM  section (waits for the bar end)
 *   PLAY    play / stop    REC      record (overdub)     ARP        note / chord / 7th / arp
 *   HOME    the alley      SEQ      steps                EDIT       sound pages (again: next)
 *   FX      effects (again: next)   ENV  mixer           GLO        song          LFO  groove
 *   SAVE    save           OCT-/+   octave (both: 0)
 *   hold SEL: lower keys 1-6 pick the track, 9-16 the section; SEL+REC clears the track here,
 *   SEL+SAVE copies this section to the next one. */
#include <stddef.h>
#include "lt.h"
#include "gfx.h"

void scene_init(void);
void scene_draw(uint32_t tick);
extern const uint8_t TRK_COL[NTRK][3];
extern volatile uint8_t seq_cmd;
extern const char *const SYNC_NAMES[7];

enum { PG_HOME, PG_SEQ, PG_EDIT, PG_FX, PG_MIX, PG_SONG, PG_GROOVE };
static int page, sub, seq_bar, song_cur, held_step = -1, held_clear;   /* held_clear: a filled step pressed: clear it on release unless a knob moved */
static int dirty = 1;
static uint32_t tick, last_scene, last_panel;
static char toast[24];
static uint32_t toast_until;
static uint8_t last_step = 255, last_play = 255;
static uint32_t led_shadow_k, led_shadow_b;

static const uint8_t SEC_COL[NSEC] = {C_CYAN, C_AMBER, C_PINK, C_VIOLET, C_LIME, C_CORAL, C_LAV, C_CREAM};
static const char *const LANE_SHORT[] = {"KK", "SN", "CP", "HH", "TM", "RM", "BL", "SH", "ZP"};
static const char *const LANE_NAME[] = {"KICK", "SNARE", "CLAP", "HAT", "TOM", "RIM", "BELL", "SHAKER", "ZAP"};
static const char *const KM_NAMES[NKM] = {"NOTES", "CHORDS", "7TH CHORDS", "ARP"};

static void say(const char *s) {
  int i = 0;
  for (; s[i] && i < 23; i++)
    toast[i] = s[i];
  toast[i] = 0;
  toast_until = millis() + 1300;
  dirty = 1;
}

static const char *trk_name(int t) { return t == 0 ? "DRUMS" : CAT_NAMES[P.pat[t - 1].cat]; }
static const char *preset_name(int t) { return t == 0 ? P.kit.name : P.pat[t - 1].name; }
static const char *lane_short(int l) {
  const dvoice_t *v = &P.kit.v[l];
  if (v->model == DM_HAT)
    return v->decay < 50 ? "CH" : "OH";
  return LANE_SHORT[v->model];
}
static const char *lane_name(int l) {
  const dvoice_t *v = &P.kit.v[l];
  if (v->model == DM_HAT)
    return v->decay < 50 ? "CLOSED HAT" : "OPEN HAT";
  return LANE_NAME[v->model];
}

/* ---------------------------------------------------------------- parameters */
typedef struct {
  const char *label;
  uint8_t kind;      /* 0 patch u8, 1 patch s8, 2 track u8, 3 track s8, 4 fx u8, 5 kit voice u8, 6 kit voice s8, 7 kit u8, 8 special */
  uint16_t off;
  int16_t lo, hi;
} prm_t;
#define PU(l, f) {l, 0, offsetof(patch_t, f), 0, 127}
#define PS(l, f) {l, 1, offsetof(patch_t, f), -64, 63}
#define TU(l, f) {l, 2, offsetof(track_t, f), 0, 127}
#define TS(l, f, lo, hi) {l, 3, offsetof(track_t, f), lo, hi}
#define FU(l, f, hi) {l, 4, offsetof(fxset_t, f), 0, hi}
#define DU(l, f) {l, 5, offsetof(dvoice_t, f), 0, 127}
#define DS(l, f) {l, 6, offsetof(dvoice_t, f), -32, 32}
#define KU(l, f) {l, 7, offsetof(kit_t, f), 0, 127}

static const prm_t EDIT_PG[4][4] = {
    {PU("CUTOFF", cutoff), PU("RESO", reso), PS("ENV AMT", fenv), PU("DRIVE", drive)},
    {PU("ATTACK", aa), PU("DECAY", ad), PU("SUSTAIN", as), PU("RELEASE", ar)},
    {PU("LFO SPD", lrate), PU("VIBRATO", vib), PU("WOBBLE", wob), PU("GLIDE", glide)},
    {PU("DETUNE", detune), PU("OSC 2", mix), PU("SUB", sub), PU("NOISE", noise)},
};
static const prm_t EDIT_FM[4] = {{"RATIO", 0, offsetof(patch_t, ratio), 1, 64}, PU("DEPTH", index), PU("BARK", idecay), PU("FEEDBK", fb)};
static const prm_t EDIT_KS[4] = {PU("PICK", cutoff), PU("BODY", mix), PU("BRIGHT", fb), PU("RING", ad)};
static const char *const EDIT_TITLE[4] = {"FILTER", "ENVELOPE", "MOTION", "ENGINE"};
static const prm_t DRUM_PG[2][4] = {
    {DU("TUNE", tune), DU("DECAY", decay), DU("TONE", tone), DU("SNAP", snap)},
    {DU("LEVEL", level), DS("PAN", pan), KU("DUST", crush), KU("PUNCH", drive)},
};
static const prm_t HOME_MEL[4] = {TS("TONE", tone, -64, 63), TS("DECAY", decay, -64, 63), TU("SPACE", space), TU("ECHO", echo)};
static const prm_t HOME_DRM[4] = {KU("DUST", crush), KU("PUNCH", drive), TU("SPACE", space), TU("ECHO", echo)};
static const prm_t FX_PG[3][4] = {
    {FU("SIZE", size, 127), FU("DAMP", damp, 127), FU("PRE", predelay, 127), FU("LEVEL", rlevel, 127)},
    {FU("TIME", dtime, 6), FU("FEEDBACK", dfb, 127), FU("TONE", dtone, 127), FU("LEVEL", dlevel, 127)},
    {FU("DRIVE", drive, 127), FU("GLUE", glue, 127), FU("PUMP", pump, 127), FU("WIDTH", width, 127)},
};
static const char *const FX_TITLE[3] = {"REVERB", "TAPE ECHO", "MASTER"};
static const prm_t MIX_K[4] = {TU("VOLUME", vol), TS("PAN", pan, -32, 32), TU("DUCK", duck), TU("SPACE", space)};

static uint8_t *prm_ptr(const prm_t *p, int trk) {
  switch (p->kind) {
  case 0:
  case 1: return (uint8_t *)&P.pat[trk - 1] + p->off;
  case 2:
  case 3: return (uint8_t *)&P.trk[trk] + p->off;
  case 4: return (uint8_t *)&P.fx + p->off;
  case 5:
  case 6: return (uint8_t *)&P.kit.v[L.drum_lane] + p->off;
  case 7: return (uint8_t *)&P.kit + p->off;
  }
  return 0;
}
static int prm_get(const prm_t *p, int trk) {
  uint8_t *q = prm_ptr(p, trk);
  if (!q) return 0;
  return (p->kind == 1 || p->kind == 3 || p->kind == 6) ? (int)*(int8_t *)q : (int)*q;
}
static void prm_add(const prm_t *p, int trk, int d) {
  uint8_t *q = prm_ptr(p, trk);
  if (!q || !d) return;
  int range = p->hi - p->lo;
  int step = range > 40 ? (d > 1 || d < -1 ? d * 4 : d * 2) : d;
  int v = prm_get(p, trk) + step;
  v = v < p->lo ? p->lo : v > p->hi ? p->hi : v;
  if (p->kind == 1 || p->kind == 3 || p->kind == 6)
    *(int8_t *)q = (int8_t)v;
  else
    *q = (uint8_t)v;
  dirty = 1;
}
static void prm_fmt(const prm_t *p, int v, char *b) {
  if (p->kind == 4 && p->off == offsetof(fxset_t, dtime)) {
    const char *s = SYNC_NAMES[v];
    while ((*b++ = *s++)) {}
    return;
  }
  if (p->kind == 0 && p->off == offsetof(patch_t, ratio)) { /* x4: 1:1 = 4 */
    g_num(b, v / 4);
    while (*b) b++;
    if (v & 3) {
      *b++ = '.';
      g_num(b, (v & 3) * 25);
    }
    return;
  }
  if ((p->kind == 3 || p->kind == 6) && p->lo < 0 && p->off == offsetof(track_t, pan) && p->kind == 3) {
    if (v == 0) { b[0] = 'C', b[1] = 0; return; }
  }
  if (p->kind == 1 || p->kind == 3 || p->kind == 6) {
    if (v > 0) *b++ = '+';
  }
  g_num(b, v);
}

/* ---------------------------------------------------------------- drawing */
static const int8_t ARC[25][2] = {{-4, 4}, {-4, 3}, {-5, 2}, {-5, 1}, {-5, 0}, {-5, -1}, {-5, -2}, {-4, -3}, {-4, -4}, {-3, -4}, {-2, -5}, {-1, -5}, {0, -5}, {1, -5}, {2, -5}, {3, -4}, {4, -4}, {4, -3}, {5, -2}, {5, -1}, {5, 0}, {5, 1}, {5, 2}, {4, 3}, {4, 4}};
static const int8_t PTR[25][2] = {{-2, 2}, {-2, 2}, {-3, 1}, {-3, 1}, {-3, 0}, {-3, -1}, {-3, -1}, {-2, -2}, {-2, -2}, {-2, -2}, {-1, -3}, {-1, -3}, {0, -3}, {1, -3}, {1, -3}, {2, -2}, {2, -2}, {2, -2}, {3, -1}, {3, -1}, {3, 0}, {3, 1}, {3, 1}, {2, 2}, {2, 2}};

static void knob(int cx, int cy, int v, int lo, int hi, int col, int dim, const char *label, const char *val) {
  int pos = hi > lo ? (v - lo) * 24 / (hi - lo) : 0;
  int bipolar = lo < 0;
  /* body: a soft disc */
  for (int j = -3; j <= 3; j++)
    for (int i = -3; i <= 3; i++)
      if (i * i + j * j <= 10)
        g_px(cx + i, cy + j, C_KNOB);
  g_px(cx - 1, cy - 2, C_MUTED);
  g_px(cx - 2, cy - 1, C_MUTED);
  for (int k = 0; k < 25; k++) {
    int on = bipolar ? ((k >= 12 && k <= pos) || (k <= 12 && k >= pos)) : k <= pos;
    g_px(cx + ARC[k][0], cy + ARC[k][1], on ? col : dim);
  }
  g_px(cx + PTR[pos][0], cy + PTR[pos][1], C_CREAM);
  g_px(cx + PTR[pos][0] / 2, cy + PTR[pos][1] / 2, C_CREAM2);
  g_text3(cx - g_text3_w(label) / 2, cy + 8, label, C_LAV);
  g_text3(cx - g_text3_w(val) / 2, cy + 14, val, C_CREAM);
}

static void knobs4(const prm_t *ps, int trk, int col, int dim) {
  static const uint8_t KX[4] = {15, 45, 75, 105};
  for (int k = 0; k < 4; k++) {
    char b[12];
    int v = prm_get(&ps[k], trk);
    prm_fmt(&ps[k], v, b);
    knob(KX[k], 90, v, ps[k].lo, ps[k].hi, col, dim, ps[k].label, b);
  }
}

static void panel_frame(void) {
  g_fill(0, 64, CW, 56, C_NIGHT0);
  g_hline(0, 64, CW, C_WOOD1);
  g_hline(0, 65, CW, C_WOOD0);
  for (int x = 3; x < CW; x += 38)
    g_px(x, 64, C_WOOD2);
  g_dirty(64, 120);
}

static void topbar(void) {
  g_fill(0, 0, CW, 8, C_VOID);
  g_hline(0, 7, CW, C_NIGHT2);
  int s = L.cur_sec;
  g_fill(0, 0, 7, 7, SEC_COL[s]);
  char c[2] = {(char)('A' + s), 0};
  g_text3(2, 1, c, C_VOID);
  g_text3(9, 1, SEC_NAMES[s], SEC_COL[s]);
  int x = 9 + g_text3_w(SEC_NAMES[s]) + 3;
  if (L.next_sec != L.cur_sec && (tick & 2)) {
    char q[3] = {'>', (char)('A' + L.next_sec), 0};
    g_text3(x, 1, q, SEC_COL[L.next_sec]);
  }
  if (L.song_mode && L.playing) {
    char q[8] = "SONG ";
    q[5] = (char)('1' + L.chain_pos % 9);
    q[6] = 0;
    g_text3(x, 1, q, C_LAV);
  }
  /* transport */
  g_text(64, 0, L.playing ? "{" : "}", L.playing ? C_LIME : C_MUTED);
  char b[12];
  g_num(b, P.bpm10 / 10);
  int bx = g_text3(72, 1, b, C_CREAM);
  g_text3(bx + 1, 1, "BPM", C_MUTED);
  /* bar.beat */
  if (L.playing && L.countin) {
    char bb[6] = "IN 4";
    bb[3] = (char)('0' + (L.countin + 3) / 4);
    g_text3(94, 1, bb, C_RED);
  } else if (L.playing) {
    char bb[6];
    bb[0] = (char)('1' + L.step / 16);
    bb[1] = '.';
    bb[2] = (char)('1' + (L.step / 4) % 4);
    bb[3] = 0;
    g_text3(98, 1, bb, C_LAV);
  }
  if (L.rec)
    g_text(113, 0, "|", (tick & 4) || !L.playing ? C_RED : C_PINKD);
  g_dirty(0, 8);
}

static void hint(int y, const char *s) { g_text3(2, y, s, C_MUTED); }

static void draw_home(void) {
  int t = L.sel;
  const uint8_t *tc = TRK_COL[t];
  g_fill(2, 68, 5, 5, tc[0]);
  char hd[16] = "T1 ";
  hd[1] = (char)('1' + t);
  int x = g_text3(9, 68, hd, C_MUTED);
  g_text3(x, 68, trk_name(t), tc[0]);
  if (t) {
    const char *km = KM_NAMES[L.kmode];
    g_text3(CW - 2 - g_text3_w(km), 68, km, L.kmode ? C_CREAM : C_MUTED);
  }
  g_text(2, 75, preset_name(t), C_CREAM);
  knobs4(t ? HOME_MEL : HOME_DRM, t, tc[0], tc[2]);
  /* status */
  char st[24], *p = st;
  const char *k = NOTE_NAMES[P.key];
  while (*k) *p++ = *k++;
  *p++ = ' ';
  k = SCALE_NAMES[P.scale];
  for (int i = 0; i < 3 && k[i]; i++) *p++ = k[i];
  *p = 0;
  g_text3(2, 114, st, C_LAV);
  char o[8] = "OCT+0";
  o[3] = L.oct < 0 ? '-' : '+';
  o[4] = (char)('0' + (L.oct < 0 ? -L.oct : L.oct));
  g_text3(30, 114, o, L.oct ? C_CREAM : C_MUTED);
  /* the chip's load: now / peak (the peak is reset every few seconds), and the voices allowed */
  extern volatile uint8_t voice_cap;
  static uint32_t peak_shown, peak_at;
  uint32_t load = L.load_us * 100u / 5805u, pk = L.load_peak * 100u / 5805u;
  if (pk > peak_shown || millis() - peak_at > 4000) {
    peak_shown = pk;
    peak_at = millis();
    L.load_peak = 0;
  }
  char lb[24] = "CPU ", *q = lb + 4;
  g_num(q, (int)load);
  while (*q) q++;
  *q++ = '/';
  g_num(q, (int)peak_shown);
  while (*q) q++;
  *q++ = '%';
  *q++ = ' ';
  *q++ = 'V';
  g_num(q, voice_cap);
  g_text3(CW - 2 - g_text3_w(lb), 114, lb, peak_shown > 85 || voice_cap < NVOICE ? C_RED : C_MUTED);
}

static void draw_edit(void) {
  int t = L.sel;
  const uint8_t *tc = TRK_COL[t];
  if (t == 0) {
    int pg = sub % 2;
    g_text3(2, 68, pg ? "VOICE MIX 2/2" : "VOICE 1/2", tc[0]);
    g_text(2, 75, lane_name(L.drum_lane), C_CREAM);
    knobs4(DRUM_PG[pg], 0, tc[0], tc[2]);
    hint(114, "HIT A PAD TO PICK IT");
    return;
  }
  int pg = sub % 4;
  const patch_t *pt = &P.pat[t - 1];
  char hd[20], *p = hd;
  const char *s = EDIT_TITLE[pg];
  while (*s) *p++ = *s++;
  *p++ = ' ';
  *p++ = (char)('1' + pg);
  *p++ = '/';
  *p++ = '4';
  *p = 0;
  g_text3(2, 68, hd, tc[0]);
  static const char *const ENG_N[3] = {"ANALOG", "FM", "STRING"};
  g_text3(CW - 2 - g_text3_w(ENG_N[pt->eng]), 68, ENG_N[pt->eng], C_MUTED);
  g_text(2, 75, pt->name, C_CREAM);
  const prm_t *ps = EDIT_PG[pg];
  if (pg == 3)
    ps = pt->eng == ENG_FM ? EDIT_FM : pt->eng == ENG_KS ? EDIT_KS : EDIT_PG[3];
  knobs4(ps, t, tc[0], tc[2]);
  hint(114, "EDIT AGAIN: NEXT PAGE");
}

static void draw_fx(void) {
  int pg = sub % 3;
  char hd[20], *p = hd;
  const char *s = FX_TITLE[pg];
  while (*s) *p++ = *s++;
  *p++ = ' ';
  *p++ = (char)('1' + pg);
  *p++ = '/';
  *p++ = '3';
  *p = 0;
  g_text3(2, 68, hd, C_CYAN);
  g_text(2, 75, pg == 0 ? "PLATE" : pg == 1 ? "PING-PONG" : "MIX BUS", C_CREAM);
  knobs4(FX_PG[pg], 0, C_CYAN, C_CYAND);
  hint(114, "FX AGAIN: NEXT PAGE");
}

static void draw_mix(void) {
  g_text3(2, 68, "MIXER", C_CREAM);
  g_text3(26, 68, "KEYS 1-6: MUTE", C_MUTED);
  for (int t = 0; t < NTRK; t++) {
    int x = 3 + t * 19;
    const uint8_t *tc = TRK_COL[t];
    const track_t *tr = &P.trk[t];
    if (t == L.sel)
      g_box(x - 1, 75, 17, 37, C_EDGE);
    g_fill(x + 6, 78, 3, 26, C_NIGHT2);
    int h = tr->vol * 26 / 127;
    g_fill(x + 6, 104 - h, 3, h, tr->mute ? C_MUTED : tc[0]);
    g_fill(x + 4, 103 - h, 7, 2, C_CREAM2);  /* the fader cap */
    int px = x + 7 + tr->pan * 6 / 32;
    g_px(px, 76, C_LAV);
    char nm[4] = {0};
    const char *n = trk_name(t);
    nm[0] = n[0], nm[1] = n[1], nm[2] = n[2];
    g_text3(x + 2, 106, nm, tr->mute ? C_MUTED : tc[0]);
    if (tr->mute)
      g_text3(x + 6, 92, "M", C_RED);
    if (tr->duck && t)
      g_px(x + 13, 104, C_PINK);
  }
  char b[40], *p = b;
  const char *s = "K1 VOL K2 PAN K3 DUCK K4 SPC";
  while ((*p++ = *s++)) {}
  hint(114, b);
}

static void draw_song(void) {
  g_text3(2, 68, "SONG", C_CREAM);
  g_text3(22, 68, "PLAY HERE: WHOLE SONG", C_MUTED);
  for (int i = 0; i < NCHAIN; i++) {
    int x = 4 + (i % 8) * 14, y = 76 + (i / 8) * 16;
    if (i < P.chain_len) {
      int s = P.chain[i].sec;
      int playing = L.playing && L.song_mode && L.chain_pos == i;
      g_fill(x, y, 13, 13, playing && (tick & 2) ? SEC_COL[s] : C_NIGHT2);
      g_hline(x, y, 13, SEC_COL[s]);
      char c[2] = {(char)('A' + s), 0};
      g_text(x + 4, y + 2, c, playing && (tick & 2) ? C_VOID : SEC_COL[s]);
      char r[4] = {'*', (char)('0' + P.chain[i].reps), 0};
      if (P.chain[i].reps > 1)
        g_text3(x + 5, y + 9 > y + 8 ? y + 9 : y + 9, r + 1, C_LAV);
    } else {
      g_dither(x, y, 13, 13, C_NIGHT1, 0);
    }
    if (i == song_cur)
      g_box(x - 1, y - 1, 15, 15, C_CREAM);
  }
  /* which sections hold music */
  g_text3(4, 108, "FILLED:", C_MUTED);
  for (int s = 0; s < NSEC; s++) {
    char c[2] = {(char)('A' + s), 0};
    g_text3(36 + s * 8, 108, c, P.sec[s].used ? SEC_COL[s] : C_NIGHT3);
  }
  hint(115, "K1 POS K2 SEC K3 REPS K4 LEN");
}

static void draw_groove(void) {
  g_text3(2, 68, "GROOVE", C_AMBER);
  g_text(2, 75, "TIME AND KEY", C_CREAM);
  static const uint8_t KX[4] = {15, 45, 75, 105};
  char b[12];
  g_num(b, P.bpm10 / 10);
  knob(KX[0], 90, P.bpm10 / 10, 60, 180, C_AMBER, C_AMBERD, "BPM", b);
  g_num(b, P.swing);
  knob(KX[1], 90, P.swing, 0, 100, C_AMBER, C_AMBERD, "SWING", b);
  knob(KX[2], 90, P.key, 0, 11, C_AMBER, C_AMBERD, "KEY", NOTE_NAMES[P.key]);
  knob(KX[3], 90, P.scale, 0, NSCALE - 1, C_AMBER, C_AMBERD, "SCALE", SCALE_NAMES[P.scale]);
  hint(114, "CHORDS FOLLOW KEY+SCALE");
}

static void note_name(int n, char *b) {
  const char *s = NOTE_NAMES[n % 12];
  while (*s) *b++ = *s++;
  *b++ = (char)('0' + (n / 12 - 1));
  *b = 0;
}

static void draw_seq(void) {
  int t = L.sel;
  const uint8_t *tc = TRK_COL[t];
  section_t *s = &P.sec[L.cur_sec];
  int bars = s->bars ? s->bars : 1;
  if (seq_bar >= bars)
    seq_bar = 0;
  char hd[24] = "STEPS ";
  g_text3(2, 68, hd, tc[0]);
  g_text3(26, 68, trk_name(t), tc[0]);
  char bb[12] = "BAR 1/4";
  bb[4] = (char)('1' + seq_bar);
  bb[6] = (char)('0' + bars);
  g_text3(CW - 2 - g_text3_w(bb), 68, bb, C_CREAM);
  int play_col = L.playing && L.step / 16 == seq_bar ? L.step % 16 : -1;
  if (t == 0) {
    for (int l = 0; l < NDRUM; l++) {
      int y = 75 + l * 5;
      if (l == L.drum_lane) {   /* a little arrow at the row being edited */
        g_vline(5, y, 4, C_CREAM);
        g_vline(6, y + 1, 2, C_CREAM);
      } else {
        g_px(5, y + 1, C_NIGHT3);
      }
      for (int i = 0; i < 16; i++) {
        int x = 11 + i * 6 + (i / 4);
        uint32_t v = DGET(s->drum[seq_bar * 16 + i], l);
        int c = v == 3 ? tc[1] : v == 2 ? tc[0] : v == 1 ? tc[2] : ((i & 3) == 0 ? C_NIGHT3 : C_NIGHT2);
        if (!v && l == L.drum_lane)
          c = (i & 3) == 0 ? C_EDGE : C_NIGHT3;
        g_fill(x, y, 5, 4, c);
        if (i == play_col)
          g_hline(x, y + 3, 5, C_CREAM);
        if (l == L.drum_lane && seq_bar * 16 + i == held_step)
          g_box(x - 1, y - 1, 7, 6, C_CREAM);
      }
    }
    if (held_step >= 0) {
      hint(115, "K3: SOFT / HIT / ACCENT");
    } else {
      char ln[28] = "", *q = ln;
      const char *a = lane_name(L.drum_lane);
      while (*a) *q++ = *a++;
      a = " - BLACK KEYS: LANE";
      while ((*q++ = *a++)) {}
      g_text3(2, 115, ln, C_LAV);
    }
    return;
  }
  /* instrument: a little piano roll of this bar */
  int lo = 127, hi = 0;
  for (int i = 0; i < 16; i++) {
    const mstep_t *m = &s->mel[t - 1][seq_bar * 16 + i];
    if (!m->len) continue;
    for (int k = 0; k < 4; k++)
      if (m->note[k]) {
        if (m->note[k] < lo) lo = m->note[k];
        if (m->note[k] > hi) hi = m->note[k];
      }
  }
  if (lo > hi) lo = 55, hi = 67;
  if (hi - lo < 12) {
    int c = (lo + hi) / 2;
    lo = c - 6, hi = c + 6;
  }
  int span = hi - lo;
  for (int i = 0; i < 16; i++) {
    int x = 11 + i * 6 + (i / 4);
    g_fill(x, 75, 5, 31, (i & 3) == 0 ? C_NIGHT2 : C_NIGHT1);
    if (i == play_col)
      g_fill(x, 106, 5, 1, C_CREAM);
    if (seq_bar * 16 + i == held_step)
      g_box(x - 1, 74, 7, 33, C_CREAM);
  }
  for (int i = 0; i < 16; i++) {
    const mstep_t *m = &s->mel[t - 1][seq_bar * 16 + i];
    if (!m->len) continue;
    int x = 11 + i * 6 + (i / 4);
    for (int k = 0; k < 4; k++)
      if (m->note[k]) {
        int y = 104 - (m->note[k] - lo) * 28 / span;
        int w = m->len * 6 - 1 + (m->len / 4);
        if (x + w > 108) w = 108 - x;
        g_fill(x, y, w, 2, tc[2]);
        g_fill(x, y, 5, 2, m->vel > 100 ? tc[1] : tc[0]);
      }
  }
  char nb[8];
  note_name(lo, nb);
  g_text3(1, 101, nb[1] == '#' ? "" : "", C_MUTED);
  char line[32] = "BRUSH ", *p = line + 6;
  if (L.brush_n) {
    note_name(L.brush[0], p);
    while (*p) p++;
    if (L.brush_n > 1) {
      *p++ = '+';
      *p++ = (char)('0' + L.brush_n - 1);
    }
    *p = 0;
  } else {
    const char *q = "PLAY A NOTE";
    while ((*p++ = *q++)) {}
  }
  g_text3(2, 109, line, C_LAV);
  hint(115, held_step >= 0 ? "K1 NOTE K2 OCT K3 VEL K4 LEN" : "K1 BAR K2 BARS  TAP: PAINT");
}

static void draw_panel(void) {
  panel_frame();
  switch (page) {
  case PG_HOME: draw_home(); break;
  case PG_SEQ: draw_seq(); break;
  case PG_EDIT: draw_edit(); break;
  case PG_FX: draw_fx(); break;
  case PG_MIX: draw_mix(); break;
  case PG_SONG: draw_song(); break;
  case PG_GROOVE: draw_groove(); break;
  }
  if (button_held(BTN_SEL)) {
    g_fill(4, 72, 112, 44, C_NIGHT1);
    g_box(4, 72, 112, 44, C_LAV);
    g_text3(8, 76, "HOLD SEL +", C_CREAM);
    g_text3(8, 84, "KEYS 1-6   TRACK", C_LAV);
    g_text3(8, 90, "KEYS 9-16  SECTION A-H", C_LAV);
    g_text3(8, 96, "REC        CLEAR TRACK", C_LAV);
    g_text3(8, 102, "SAVE       COPY TO NEXT", C_LAV);
    g_text3(8, 108, "HOME X2    NEW PROJECT", C_LAV);
  }
  if (toast[0] && millis() < toast_until) {
    int w = g_text_w(toast) + 10;
    int x = (CW - w) / 2;
    g_fill(x, 84, w, 13, C_VOID);
    g_box(x, 84, w, 13, C_AMBER);
    g_text(x + 5, 87, toast, C_CREAM);
  } else if (toast[0]) {
    toast[0] = 0;
  }
}

/* ---------------------------------------------------------------- input */
static const int8_t WHITE_OF[KEY_COUNT] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6, 7, -1, 8, -1, 9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15};
static const int8_t BLACK_OF[KEY_COUNT] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, 4, -1, -1, 5, -1, 6, -1, 7, -1, -1, 8, -1, 9, -1, -1, 10, -1};
static int white_key(int idx) {
  for (int k = 0; k < KEY_COUNT; k++)
    if (WHITE_OF[k] == idx) return k;
  return -1;
}

int ui_page(void) { return page; }   /* for the host's video renderer */

static void go(int pg) {
  if (page == pg && (pg == PG_EDIT || pg == PG_FX))
    sub++;
  else if (page != pg)
    sub = 0;
  page = pg;
  held_step = -1;
  dirty = 1;
}

static void seq_keys(void) {
  int t = L.sel;
  section_t *s = &P.sec[L.cur_sec];
  for (int k = 0; k < KEY_COUNT; k++) {
    int w = WHITE_OF[k], b = BLACK_OF[k];
    if (key_pressed(k)) {
      if (w >= 0) {
        int st = seq_bar * 16 + w;
        /* press: an empty step is painted at once; a filled one is picked for editing and cleared on release
         * only if no knob turned meanwhile (so recorded and demo steps can be edited too) */
        held_clear = 0;
        if (t == 0) {
          uint32_t v = DGET(s->drum[st], L.drum_lane);
          if (!v)
            s->drum[st] = DSET(s->drum[st], L.drum_lane, 2);
          else
            held_clear = 1;
          seq_preview(0, L.drum_lane, v == 1 ? 50 : v == 3 ? 127 : 100, 1);
          held_step = st;
        } else {
          mstep_t *m = &s->mel[t - 1][st];
          if (m->len) {
            held_clear = 1;
          } else if (L.brush_n) {
            for (int i = 0; i < 4; i++)
              m->note[i] = L.brush[i];
            m->vel = L.brush_vel ? L.brush_vel : 100;
            m->len = 2;
          } else {
            say("PLAY A NOTE FIRST");
          }
          if (m->len)
            for (int i = 0; i < 4; i++)
              if (m->note[i])
                seq_preview(t, m->note[i], m->vel, 1);
          held_step = m->len ? st : -1;
        }
        s->used = 1;
        dirty = 1;
      } else if (b >= 0) {
        if (t == 0 && b < NDRUM) {
          L.drum_lane = (uint8_t)b;
          seq_preview(0, b, 100, 1);
        } else if (t && b < 4) {
          seq_bar = b;
        }
        dirty = 1;
      }
    }
    if (key_released(k) && w >= 0 && held_step == seq_bar * 16 + w) {
      if (held_clear) {             /* a tap on a filled step: clear it */
        if (t == 0)
          s->drum[held_step] = DSET(s->drum[held_step], L.drum_lane, 0);
        else
          memset(&s->mel[t - 1][held_step], 0, sizeof(mstep_t));
      }
      held_step = -1;
      held_clear = 0;
      dirty = 1;
    }
  }
}

static void step_edit(int e, int d) {
  held_clear = 0;   /* a knob moved: the step stays */
  section_t *s = &P.sec[L.cur_sec];
  mstep_t *m = &s->mel[L.sel - 1][held_step];
  if (!m->len) return;
  if (e == 0 || e == 1) {
    int dn = e == 0 ? d : d * 12;
    for (int i = 0; i < 4; i++)
      if (m->note[i])
        m->note[i] = (uint8_t)CLAMP(m->note[i] + dn, 12, 120);
    seq_preview(L.sel, m->note[0], m->vel, 1);
  } else if (e == 2) {
    m->vel = (uint8_t)CLAMP(m->vel + d * 4, 10, 127);
  } else {
    m->len = (uint8_t)CLAMP(m->len + d, 1, 64);
  }
  dirty = 1;
}

static void knob_input(void) {
  for (int e = 0; e < 4; e++) {
    int d = encoder(ENC_KNOB1 + e);
    if (!d) continue;
    int t = L.sel;
    switch (page) {
    case PG_HOME: prm_add(t ? &HOME_MEL[e] : &HOME_DRM[e], t, d); break;
    case PG_EDIT:
      if (t == 0)
        prm_add(&DRUM_PG[sub % 2][e], 0, d);
      else {
        int pg = sub % 4;
        const patch_t *pt = &P.pat[t - 1];
        const prm_t *ps = EDIT_PG[pg];
        if (pg == 3) ps = pt->eng == ENG_FM ? EDIT_FM : pt->eng == ENG_KS ? EDIT_KS : EDIT_PG[3];
        prm_add(&ps[e], t, d);
      }
      break;
    case PG_FX: prm_add(&FX_PG[sub % 3][e], 0, d); break;
    case PG_MIX: prm_add(&MIX_K[e], t, d); break;
    case PG_GROOVE:
      if (e == 0) P.bpm10 = (uint16_t)CLAMP(P.bpm10 + d * 10, 600, 1800);
      if (e == 1) P.swing = (uint8_t)CLAMP(P.swing + d * 2, 0, 100);
      if (e == 2) P.key = (uint8_t)((P.key + 12 + d % 12) % 12);
      if (e == 3) P.scale = (uint8_t)((P.scale + NSCALE + d % NSCALE) % NSCALE);
      dirty = 1;
      break;
    case PG_SONG:
      if (e == 0) song_cur = CLAMP(song_cur + d, 0, NCHAIN - 1);
      if (e == 1 && song_cur < P.chain_len) P.chain[song_cur].sec = (uint8_t)((P.chain[song_cur].sec + NSEC + d % NSEC) % NSEC);
      if (e == 2 && song_cur < P.chain_len) P.chain[song_cur].reps = (uint8_t)CLAMP(P.chain[song_cur].reps + d, 1, 8);
      if (e == 3) {
        int n = CLAMP(P.chain_len + d, 1, NCHAIN);
        for (int i = P.chain_len; i < n; i++)
          P.chain[i] = (chain_t){i > 0 ? P.chain[i - 1].sec : 0, 1};
        P.chain_len = (uint8_t)n;
        if (song_cur >= n) song_cur = n - 1;
      }
      dirty = 1;
      break;
    case PG_SEQ:
      if (held_step >= 0 && L.sel == 0) {
        if (e == 2) {
          held_clear = 0;
          section_t *s = &P.sec[L.cur_sec];
          int v = CLAMP((int)DGET(s->drum[held_step], L.drum_lane) + (d > 0 ? 1 : -1), 1, 3);
          s->drum[held_step] = DSET(s->drum[held_step], L.drum_lane, v);
          seq_preview(0, L.drum_lane, v == 1 ? 50 : v == 2 ? 100 : 127, 1);
          dirty = 1;
        }
      } else if (held_step >= 0 && L.sel) {
        step_edit(e, d);
      } else if (e == 0) {
        int bars = P.sec[L.cur_sec].bars;
        seq_bar = (seq_bar + bars + (d > 0 ? 1 : -1)) % bars;
        dirty = 1;
      } else if (e == 1) {
        section_t *s = &P.sec[L.cur_sec];
        int b = s->bars;
        b = d > 0 ? (b == 1 ? 2 : 4) : (b == 4 ? 2 : 1);
        s->bars = (uint8_t)b;
        dirty = 1;
      }
      break;
    }
  }
}

static void update_leds(void) {
  uint32_t k = 0, b = 0;
  if (page == PG_SEQ) {
    section_t *s = &P.sec[L.cur_sec];
    for (int i = 0; i < 16; i++) {
      int st = seq_bar * 16 + i, on;
      if (L.sel == 0)
        on = DGET(s->drum[st], L.drum_lane) != 0;
      else
        on = s->mel[L.sel - 1][st].len != 0;
      if (L.playing && L.step == st)
        on = !on;
      int key = white_key(i);
      if (on && key >= 0) k |= 1u << key;
    }
  } else if (page == PG_MIX) {
    for (int t = 0; t < NTRK; t++)
      if (!P.trk[t].mute) k |= 1u << white_key(t);
  }
  if (L.playing) b |= 1u << BTN_PLAY;
  if (L.rec) b |= 1u << BTN_REC;
  if (L.kmode) b |= 1u << BTN_ARP;
  static const uint8_t PB[] = {BTN_HOME, BTN_SEQ, BTN_EDIT, BTN_FX, BTN_ENV, BTN_GLO, BTN_LFO};
  b |= 1u << PB[page];
  for (int i = 0; i < KEY_COUNT; i++)
    if ((k ^ led_shadow_k) >> i & 1u) led_key(i, (int)(k >> i & 1u));
  for (int i = 0; i < BTN_COUNT; i++)
    if ((b ^ led_shadow_b) >> i & 1u) led_button(i, (int)(b >> i & 1u));
  led_shadow_k = k, led_shadow_b = b;
}

void ui_init(void) {
  g_init();
  scene_init();
  led_backlight(1);
  tick = 0;
  scene_draw(0);
  topbar();
  draw_panel();
  g_flush();
  say("LANTERN");
}

void ui_loop(void) {
  uint32_t now = millis();
  /* ---- transport and modes */
  int sel_held = button_held(BTN_SEL);
  if (button_pressed(BTN_PLAY)) {
    if (L.playing)
      seq_cmd = 2;
    else {
      L.song_mode = page == PG_SONG;
      seq_cmd = 1;
    }
    dirty = 1;
  }
  if (button_pressed(BTN_REC)) {
    if (sel_held) {
      seq_clear_track(L.cur_sec, L.sel);
      say("CLEARED");
    } else {
      L.rec = !L.rec;
      dirty = 1;
    }
  }
  if (button_pressed(BTN_SAVE)) {
    if (sel_held) {
      int to = (L.cur_sec + 1) % NSEC;
      seq_copy_section(L.cur_sec, to);
      L.next_sec = (uint8_t)to;
      char m[16] = "COPIED TO A";
      m[10] = (char)('A' + to);
      say(m);
    } else if (L.playing) {
      say("STOP TO SAVE");
    } else {
      /* a flash write stops the CPU for ~150 ms and the sound hardware would loop its last buffer: go quiet first */
      L.hush_blocks = 0;
      L.hush = 1;
#if !defined(LT_HOST) && !defined(__wasm__)
      for (uint32_t t0 = millis(); L.hush_blocks < 3 && millis() - t0 < 100;) {
      }
#endif
      int r = store_save();
      L.hush = 0;
      say(r == 0 ? "SAVED" : r == -2 ? "TOO FULL" : "SAVE FAILED");
    }
  }
  if (button_pressed(BTN_ARP)) {
    L.kmode = (uint8_t)((L.kmode + 1) % NKM);
    say(KM_NAMES[L.kmode]);
  }
  if (button_pressed(BTN_OCT_DOWN) || button_pressed(BTN_OCT_UP)) {
    if (button_held(BTN_OCT_DOWN) && button_held(BTN_OCT_UP))
      L.oct = 0;
    else
      L.oct = (int8_t)CLAMP(L.oct + (button_pressed(BTN_OCT_UP) ? 1 : -1), -3, 3);
    dirty = 1;
  }
  if (button_pressed(BTN_HOME) && sel_held) {
    static uint32_t armed;
    if (armed && now - armed < 2000) {
      seq_cmd = 2;
      project_reset();
      L.next_sec = 0;
      say("NEW PROJECT");
      armed = 0;
    } else {
      armed = now;
      say("AGAIN: NEW PROJECT");
    }
  } else if (button_pressed(BTN_HOME)) go(PG_HOME);
  if (button_pressed(BTN_SEQ)) go(PG_SEQ);
  if (button_pressed(BTN_EDIT)) go(PG_EDIT);
  if (button_pressed(BTN_FX)) go(PG_FX);
  if (button_pressed(BTN_ENV)) go(PG_MIX);
  if (button_pressed(BTN_GLO)) go(PG_SONG);
  if (button_pressed(BTN_LFO)) go(PG_GROOVE);
  if (button_pressed(BTN_SEL) || button_released(BTN_SEL)) dirty = 1;
  /* ---- encoders */
  int d = CLAMP(encoder(ENC_SELECT), -NTRK + 1, NTRK - 1);
  if (d) {
    L.sel = (uint8_t)((L.sel + NTRK + d) % NTRK);
    held_step = -1;
    dirty = 1;
  }
  d = CLAMP(encoder(ENC_PRESETS), -8, 8);
  if (d) {
    track_set_preset(L.sel, P.trk[L.sel].preset + d);
    if (page != PG_HOME)
      say(preset_name(L.sel));   /* the name, wherever you are */
    dirty = 1;
  }
  d = CLAMP(encoder(ENC_ALGORITHM), -NSEC + 1, NSEC - 1);
  if (d) {
    L.next_sec = (uint8_t)((L.next_sec + NSEC + d) % NSEC);
    if (page == PG_SONG && song_cur < P.chain_len)
      P.chain[song_cur].sec = L.next_sec;
    dirty = 1;
  }
  knob_input();

  /* ---- keys: who owns them */
  L.keys_live = (uint8_t)(!(sel_held || page == PG_SEQ || page == PG_MIX));
  if (sel_held) {
    for (int k = 0; k < KEY_COUNT; k++)
      if (key_pressed(k) && WHITE_OF[k] >= 0) {
        int w = WHITE_OF[k];
        if (w < NTRK) L.sel = (uint8_t)w;
        else if (w >= 8) L.next_sec = (uint8_t)(w - 8);
        dirty = 1;
      }
  } else if (page == PG_SEQ) {
    seq_keys();
  } else if (page == PG_MIX) {
    for (int k = 0; k < KEY_COUNT; k++)
      if (key_pressed(k) && WHITE_OF[k] >= 0 && WHITE_OF[k] < NTRK) {
        int t = WHITE_OF[k];
        P.trk[t].mute = !P.trk[t].mute;
        L.sel = (uint8_t)t;
        dirty = 1;
      }
  } else if (page == PG_EDIT && L.sel == 0) {
    static uint8_t lane_seen;
    if (lane_seen != L.drum_lane) lane_seen = L.drum_lane, dirty = 1;
  }
  /* activity decays (the lanterns dim) */
  static uint32_t last_decay;
  if (now - last_decay >= 16) {
    last_decay = now;
    for (int t = 0; t < NTRK; t++)
      if (L.act[t]) L.act[t] = (uint8_t)(L.act[t] > 12 ? L.act[t] - 12 : 0);
  }
  if (L.step != last_step || L.playing != last_play) {
    if (page == PG_SEQ || page == PG_SONG) dirty = 1;
    last_step = L.step;
    last_play = L.playing;
  }
  update_leds();
  /* ---- the screen: the scene ~10 fps, the panel when it changed; never both in one pass */
  if (now - last_scene >= 100) {
    last_scene = now;
    tick++;
    scene_draw(tick);
    topbar();
    g_flush();
    return;
  }
  if (toast[0] && now >= toast_until) dirty = 1;
  if (page == PG_HOME && now - last_panel > 500) dirty = 1;  /* the load meter */
  if (dirty) {
    dirty = 0;
    last_panel = now;
    draw_panel();
    g_flush();
  }
}
