/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN defaults and the demo song "Rain on Neon": F minor, 90 BPM, lo-fi swing.
 * Fm9 - Dbmaj9 - Abmaj9 - Eb7, four bars, voice-led so the hands barely move. */
#include "lt.h"

enum { T_DR, T_BASS, T_KEYS, T_LEAD, T_PAD, T_BELL };

static int lib_find(const char *name) {
  for (int i = 0; i < LIB_N; i++) {
    const char *a = LIB[i].name, *b = name;
    while (*a && *a == *b)
      a++, b++;
    if (!*a && !*b)
      return i;
  }
  return 0;
}

void project_reset(void) {
  memset(&P, 0, sizeof P);
  P.magic = 0x4E544E4Cu;
  P.version = 1;
  P.bpm10 = 900;
  P.swing = 20;
  P.key = 5;   /* F */
  P.scale = 1; /* minor */
  static const char *const DEF[NTRK] = {"", "ROUND BASS", "TINE EP", "NEON LEAD", "NEON HAZE", "KALIMBA"};
  track_set_preset(0, 3);
  for (int t = 1; t < NTRK; t++)
    track_set_preset(t, lib_find(DEF[t]));
  for (int t = 0; t < NTRK; t++) {
    P.trk[t].vol = 108;
    P.trk[t].pan = 0;
  }
  P.trk[0].space = 22;
  P.trk[0].echo = 0;
  P.fx = (fxset_t){.size = 92, .damp = 64, .predelay = 18, .rlevel = 92, .dtime = 3, .dfb = 58, .dtone = 60, .dlevel = 70, .drive = 30, .glue = 50, .pump = 40, .width = 64};
  for (int s = 0; s < NSEC; s++)
    P.sec[s].bars = 4;
  P.chain_len = 1;
  P.chain[0] = (chain_t){0, 1};
}

/* ---- writing helpers */
static void dr(int sec, int step, int lane, int v) {
  for (int s = step; s < NSTEP; s += 64)
    P.sec[sec].drum[s] = DSET(P.sec[sec].drum[s], lane, v);
  P.sec[sec].used = 1;
}
/* a one-bar drum line on every bar of the section: "x" hit, "X" accent, "o" ghost */
static void drline(int sec, int lane, const char *pat) {
  for (int bar = 0; bar < P.sec[sec].bars; bar++)
    for (int i = 0; i < 16 && pat[i]; i++) {
      int v = pat[i] == 'X' ? 3 : pat[i] == 'x' ? 2 : pat[i] == 'o' ? 1 : 0;
      if (v)
        dr(sec, bar * 16 + i, lane, v);
    }
}
static void nt(int sec, int trk, int step, int note, int len, int vel) {
  mstep_t *m = &P.sec[sec].mel[trk - 1][step];
  for (int k = 0; k < 4; k++)
    if (!m->note[k]) {
      m->note[k] = (uint8_t)note;
      break;
    }
  m->len = (uint8_t)len;
  m->vel = (uint8_t)vel;
  P.sec[sec].used = 1;
}
static void chord(int sec, int trk, int step, const uint8_t *c, int len, int vel) {
  for (int k = 0; k < 4 && c[k]; k++)
    nt(sec, trk, step, c[k], len, vel);
}

/* a 4-bar drum part, one character a step: "x" hit, "X" accent, "o" ghost, "." rest ("|" and spaces ignored) */
static void drpat(int sec, int lane, const char *pat) {
  for (int st = 0; *pat && st < NSTEP; pat++) {
    if (*pat == '|' || *pat == ' ')
      continue;
    int v = *pat == 'X' ? 3 : *pat == 'x' ? 2 : *pat == 'o' ? 1 : 0;
    if (v)
      dr(sec, st, lane, v);
    st++;
  }
}
typedef struct {
  uint8_t step, note, len, vel;
} ev_t;
static void notes(int sec, int trk, const ev_t *e, int n, int transpose, int dvel) {
  for (int i = 0; i < n; i++)
    nt(sec, trk, e[i].step, e[i].note + transpose, e[i].len, CLAMP(e[i].vel + dvel, 20, 127));
}
typedef struct {
  uint8_t step, len, vel;
} rh_t;   /* a rhythm: where, how long, how hard */
#define N_(a) (int)(sizeof(a) / sizeof((a)[0]))

/* ---- the harmony, F minor. Rootless voicings: the bass plays the roots */
static const uint8_t VERSE[4][4] = {{56, 60, 63, 67}, {56, 60, 63, 65}, {55, 60, 63, 67}, {55, 58, 61, 64}}; /* Fm9 Dbmaj9 Abmaj7 C7b9 */
static const uint8_t V_ROOT[4] = {41, 37, 44, 36};
static const uint8_t HOOK[4][4] = {{60, 63, 65, 68}, {58, 63, 65, 67}, {58, 63, 67, 72}, {60, 63, 67, 68}};  /* Dbmaj9 Eb6/9 Cm7 Fm9 */
static const uint8_t H_ROOT[4] = {37, 39, 36, 41};
static const uint8_t BRK[4][4] = {{53, 56, 60, 61}, {53, 56, 60, 63}, {53, 56, 60, 63}, {53, 55, 58, 60}};    /* Bbm9 Fm7 Dbmaj9 C7sus */
static const uint8_t B_ROOT[4] = {34, 41, 37, 36};

/* the hook: a rising call, an answer that falls back, and a home phrase */
static const ev_t HOOK_MEL[] = {
    {0, 72, 2, 96}, {2, 75, 2, 88}, {4, 77, 3, 100}, {7, 80, 5, 108}, {12, 79, 2, 90}, {14, 77, 2, 86},
    {16, 79, 3, 102}, {19, 77, 1, 80}, {20, 75, 4, 94}, {26, 70, 2, 84}, {28, 72, 2, 90}, {30, 75, 2, 94},
    {32, 75, 2, 96}, {34, 79, 3, 106}, {37, 77, 3, 94}, {40, 75, 2, 90}, {42, 72, 4, 96}, {46, 70, 2, 84},
    {48, 72, 6, 100}, {54, 68, 2, 84}, {56, 67, 2, 80}, {58, 68, 2, 86}, {60, 65, 4, 92},
};
/* ...and in the drop, with runs filling its rests */
static const ev_t DROP_FILL[] = {
    {24, 79, 1, 82}, {25, 77, 1, 76}, {62, 72, 1, 84}, {63, 75, 1, 90},
};
/* the hook slowed to half speed, on the bells: the intro and the outro hint at it */
static const ev_t THEME_SLOW[] = {
    {0, 72, 4, 74}, {4, 75, 4, 70}, {8, 77, 4, 76}, {12, 80, 4, 80},
    {16, 79, 6, 76}, {22, 77, 2, 66}, {24, 75, 8, 72},
    {32, 75, 4, 72}, {36, 79, 4, 78}, {40, 77, 4, 72}, {44, 75, 4, 68},
    {48, 72, 8, 76}, {56, 68, 4, 66}, {60, 67, 4, 62},
};

static void comp(int sec, const uint8_t (*ch)[4], const rh_t *rh, int n, int dvel) {   /* a rhythm on every bar's chord */
  for (int b = 0; b < 4; b++)
    for (int i = 0; i < n; i++)
      chord(sec, T_KEYS, b * 16 + rh[i].step, ch[b], rh[i].len, CLAMP(rh[i].vel + dvel, 20, 127));
}
static void pad(int sec, const uint8_t (*ch)[4], int vel) {
  for (int b = 0; b < 4; b++) {
    uint8_t c[4] = {ch[b][1], ch[b][2], ch[b][3], 0};   /* the top three: airy above the keys */
    chord(sec, T_PAD, b * 16, c, 16, vel);
  }
}
static void bass(int sec, const uint8_t *root, const ev_t *rh, int n) {   /* note = semitones over the root; 99 = approach */
  for (int b = 0; b < 4; b++) {
    int r = root[b], nx = root[(b + 1) & 3];
    for (int i = 0; i < n; i++) {
      int note = rh[i].note == 99 ? nx + (nx > r ? -1 : 1) : r + rh[i].note;
      nt(sec, T_BASS, b * 16 + rh[i].step, note, rh[i].len, rh[i].vel);
    }
  }
}
static void bells_arp(int sec, const uint8_t (*ch)[4], int every, int vel) {
  static const int8_t UPDN[8] = {0, 1, 2, 3, 2, 1, 0, 1};
  for (int b = 0; b < 4; b++)
    for (int i = 0, k = 0; i < 16; i += every, k++)
      nt(sec, T_BELL, b * 16 + i, ch[b][UPDN[k & 7]] + 12, every, vel - (k & 1) * 16);
}

void demo_load(void) {
  project_reset();
  track_set_preset(T_KEYS, lib_find("DUSTY EP"));
  track_set_preset(T_PAD, lib_find("RAIN GLASS"));
  enum { A, B, C, D, E, F, G, H };
  static const rh_t LONG[] = {{0, 15, 80}};
  static const rh_t VCOMP[] = {{0, 5, 92}, {6, 2, 66}, {8, 3, 84}, {11, 2, 60}, {14, 2, 74}};
  static const rh_t HCOMP[] = {{0, 6, 90}, {7, 2, 64}, {10, 5, 84}};
  static const rh_t DSTAB[] = {{0, 2, 92}, {3, 1, 64}, {6, 2, 84}, {10, 2, 88}, {14, 1, 70}};
  static const ev_t BV[] = {{0, 0, 5, 112}, {7, 12, 2, 80}, {10, 0, 3, 100}, {14, 99, 2, 86}};
  static const ev_t BH[] = {{0, 0, 3, 112}, {3, 0, 2, 78}, {6, 7, 2, 92}, {8, 0, 4, 104}, {12, 12, 2, 88}, {14, 99, 2, 86}};
  static const ev_t BD[] = {{0, 0, 2, 118}, {3, 0, 1, 84}, {4, 0, 2, 100}, {6, 12, 2, 96}, {8, 0, 2, 106}, {10, 7, 2, 92}, {12, 0, 2, 102}, {14, 12, 2, 94}};
  static const ev_t BB[] = {{0, 0, 16, 104}};

  /* A INTRO: rain, keys and the glass pad; the bells hum the hook slowly; a snare pickup into the verse */
  comp(A, VERSE, LONG, 1, 0);
  pad(A, VERSE, 66);
  notes(A, T_BELL, THEME_SLOW, N_(THEME_SLOW), 0, 0);
  drpat(A, 5, "o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o...");
  drpat(A, 6, "................|................|....o.......o...|....o...........");
  drpat(A, 1, "................|................|................|........o.o.x.xX");

  /* B VERSE: the groove; keys comp, bass with approach notes, a ping of bells, a fill in bar 4 */
  comp(B, VERSE, VCOMP, N_(VCOMP), 0);
  chord(B, T_KEYS, 62, VERSE[0], 2, 70);                    /* bar 4 anticipates the loop's first chord */
  bass(B, V_ROOT, BV, N_(BV));
  pad(B, VERSE, 50);
  for (int b = 0; b < 4; b++) {
    nt(B, T_BELL, b * 16 + 6, VERSE[b][3] + 12, 2, 58);
    nt(B, T_BELL, b * 16 + 14, VERSE[b][2] + 12, 2, 48);
  }
  drpat(B, 0, "x......x..x.....|x......x..x..x..|x......x..x.....|x......x.x......");
  drpat(B, 1, "....x.......x...|....x.......x..o|....x.......x...|....x..o....x.oo");
  drpat(B, 3, "x.xox.x.x.xox.x.|x.xox.x.x.xox.x.|x.xox.x.x.xox.x.|x.xox.x.x.xo....");
  drpat(B, 4, "................|................|................|..............x.");
  drpat(B, 5, "o...o...o...o...|o...o...o...o...|o...o...o...o...|o...o...o...o...");
  drpat(B, 7, "................|................|................|.........o..x.x.");

  /* C HOOK: new chords, the melody, bells arpeggio, snare + clap and an open hat */
  comp(C, HOOK, HCOMP, N_(HCOMP), 0);
  bass(C, H_ROOT, BH, N_(BH));
  pad(C, HOOK, 58);
  notes(C, T_LEAD, HOOK_MEL, N_(HOOK_MEL), 0, 0);
  bells_arp(C, HOOK, 2, 66);
  drpat(C, 0, "x......x..x.....|x......x..x...x.|x......x..x.....|x......x..x.x...");
  drpat(C, 1, "....X.......X...|....X.......X..o|....X.......X...|....X.......X.oo");
  drpat(C, 2, "....x.......x...|....x.......x...|....x.......x...|....x.......x...");
  drpat(C, 3, "x.x.x.x.x.x.x...|x.x.x.x.x.x.x...|x.x.x.x.x.x.x...|x.x.x.x.x.x.x...");
  drpat(C, 4, "..............x.|..............x.|..............x.|..............x.");
  drpat(C, 5, "o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.");

  /* E BREAK: the drums fall away; low bass, the glass pad up front, slow bells, a snare roll to the drop */
  bass(E, B_ROOT, BB, N_(BB));
  pad(E, BRK, 74);
  comp(E, BRK, LONG, 1, -24);
  bells_arp(E, BRK, 4, 70);
  drpat(E, 6, "....x.......x...|....x.......x...|....x.......x...|....x...........");
  drpat(E, 5, "o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.o.o.o.o.|o.o.o.o.........");
  drpat(E, 1, "................|................|........o...o...|ooooxxxxxxXXXXXX");

  /* D DROP: house hats, stabs on the offbeats, octave bass, the hook with runs, bells doubling it */
  comp(D, HOOK, DSTAB, N_(DSTAB), 0);
  bass(D, H_ROOT, BD, N_(BD));
  pad(D, HOOK, 72);
  notes(D, T_LEAD, HOOK_MEL, N_(HOOK_MEL), 0, 4);
  notes(D, T_LEAD, DROP_FILL, N_(DROP_FILL), 0, 0);
  notes(D, T_BELL, HOOK_MEL, N_(HOOK_MEL), 12, -40);
  drpat(D, 0, "x..x...xx.x.....|x..x...xx.x.....|x..x...xx.x.....|x..x...x........");
  drpat(D, 1, "....X.......X...|....X.......X...|....X.......X...|....X.......X...");
  drpat(D, 2, "....x.......x...|....x.......x...|....x.......x...|....x.......x...");
  drpat(D, 3, "xo.oxo.oxo.oxo.o|xo.oxo.oxo.oxo.o|xo.oxo.oxo.oxo.o|xo.oxo.o........");
  drpat(D, 4, "..x...x...x...x.|..x...x...x...x.|..x...x...x...x.|..x...x.........");
  drpat(D, 7, "................|................|................|........x.x.x.xX");

  /* G OUTRO: back to the rain; the slow theme once more, and the last chord rings */
  comp(G, VERSE, LONG, 1, -6);
  pad(G, VERSE, 70);
  notes(G, T_BELL, THEME_SLOW, N_(THEME_SLOW), 0, -6);
  nt(G, T_BASS, 0, 41, 16, 90);
  drpat(G, 5, "o...o...o...o...|o...o...o...o...|o...o...o.......|................");
  drpat(G, 6, "....o.......o...|....o...........|................|................");

  /* the song: intro, verse twice, hook twice, the break, the drop twice, the hook, the outro */
  static const chain_t SONG[] = {{A, 1}, {B, 2}, {C, 2}, {E, 1}, {D, 2}, {C, 1}, {G, 1}};
  P.chain_len = N_(SONG);
  for (int i = 0; i < P.chain_len; i++)
    P.chain[i] = SONG[i];
  /* the mix */
  P.trk[T_DR].vol = 112;
  P.trk[T_BASS].vol = 110;
  P.trk[T_BASS].duck = 40;
  P.trk[T_KEYS].vol = 102;
  P.trk[T_KEYS].duck = 28;
  P.trk[T_KEYS].pan = -6;
  P.trk[T_LEAD].vol = 98;
  P.trk[T_LEAD].pan = 4;
  P.trk[T_LEAD].echo = 52;
  P.trk[T_PAD].vol = 92;
  P.trk[T_PAD].duck = 70;
  P.trk[T_BELL].vol = 90;
  P.trk[T_BELL].pan = 12;
}
