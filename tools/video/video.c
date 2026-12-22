/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN demo video: draws a 1920x1080 frame 30 times a second of simulated time — a pixel-art panel
 * with the firmware's real screen, the controls lighting up as the script presses them, and a caption
 * column — and pipes the frames to ffmpeg. Included by tools/host/host.c when built with -DLT_VIDEO
 * (tools/video/build.sh), so it sees the harness's panel state directly.
 *
 * script commands (added to the harness):
 *   video OUT.mp4        start (video only; the sound goes to a wav started at the same moment)
 *   videostop
 *   cap N|TITLE|BODY     caption: chapter N, a title and a body ([WORD] draws a control chip)
 *   card BIG|SMALL       full-frame title card (fades in); "card off" fades it out
 *   chapters A|B|C...    the chapter list shown in the column */
#include <math.h>
#include "lt_art.h"
int ui_page(void);
#undef RGB

#define VW 1920
#define VH 1080
#define FPS 30
#define FADE_IN_FRAMES (FPS * 6 / 5)   /* 1.2 s from black */
static uint8_t vf[VH][VW][3];      /* the frame */
static uint8_t vbg[VH][VW][3];     /* static layer: background and device body */
static uint8_t vmask[VH][VW];      /* 1 where the device is (no rain) */
#define VVW 1080                   /* the 9:16 cut: big screen, caption, panel, stacked */
#define VVH 1920
static uint8_t vv[VVH][VVW][3];
static FILE *vpipe, *vpipe2;
static uint32_t v_start_ms, v_frames;
static uint32_t v_now;

typedef struct { uint8_t r, g, b; } rgb_t;
static rgb_t PALR[NPAL];
#define RGB(h) ((rgb_t){(uint8_t)((h) >> 16), (uint8_t)((h) >> 8), (uint8_t)(h)})

/* the panel's colours, picked from the firmware palette's world */
#define K_NIGHT RGB(0x0e0a1c)
#define K_NIGHT2 RGB(0x1a1230)
#define K_BODY RGB(0x231a3a)
#define K_BODY_HI RGB(0x3b2f5c)
#define K_BODY_LO RGB(0x120d20)
#define K_OUTLINE RGB(0x07050f)
#define K_FACE RGB(0x2f2450)
#define K_FACE_HI RGB(0x4a3c70)
#define K_PAPER RGB(0xefe2c4)
#define K_MUTE RGB(0xa99cbf)
#define K_DIM RGB(0x6d5f8a)
#define K_AMBER RGB(0xffcf6b)
#define K_AMBERD RGB(0x6f5a2a)
#define K_CYAN RGB(0x4ff0ff)
#define K_PINK RGB(0xff4f9a)
#define K_LIME RGB(0x8bd450)
#define K_RED RGB(0xff3b3b)
#define K_WKEY RGB(0xcfc4dd)
#define K_WKEY_LO RGB(0xa99cbf)
#define K_BKEY RGB(0x1c1530)
#define K_RAIN RGB(0x6f7fd0)

/* every primitive draws into the target T (the 16:9 frame, or the 9:16 one for the title card) */
static uint8_t *T = &vf[0][0][0];
static int TW = VW, TH = VH;
static inline void px(int x, int y, rgb_t c) {
  if ((unsigned)x < (unsigned)TW && (unsigned)y < (unsigned)TH) {
    uint8_t *p = T + ((size_t)y * TW + x) * 3;
    p[0] = c.r, p[1] = c.g, p[2] = c.b;
  }
}
static inline void pxa(int x, int y, rgb_t c, int a) {   /* a: 0..256 */
  if ((unsigned)x >= (unsigned)TW || (unsigned)y >= (unsigned)TH) return;
  uint8_t *p = T + ((size_t)y * TW + x) * 3;
  p[0] = (uint8_t)(p[0] + (((int)c.r - p[0]) * a >> 8));
  p[1] = (uint8_t)(p[1] + (((int)c.g - p[1]) * a >> 8));
  p[2] = (uint8_t)(p[2] + (((int)c.b - p[2]) * a >> 8));
}
static inline void pxadd(int x, int y, rgb_t c, int a) {
  if ((unsigned)x >= (unsigned)TW || (unsigned)y >= (unsigned)TH) return;
  uint8_t *p = T + ((size_t)y * TW + x) * 3;
  int r = p[0] + (c.r * a >> 8), g = p[1] + (c.g * a >> 8), b = p[2] + (c.b * a >> 8);
  p[0] = (uint8_t)(r > 255 ? 255 : r), p[1] = (uint8_t)(g > 255 ? 255 : g), p[2] = (uint8_t)(b > 255 ? 255 : b);
}
static void fillr(int x, int y, int w, int h, rgb_t c) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) px(i, j, c);
}
static void fillra(int x, int y, int w, int h, rgb_t c, int a) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) pxa(i, j, c, a);
}
/* a stepped pixel-art glow: three 6 px rings, fading out */
static void glow(int x, int y, int w, int h, rgb_t c, int a) {
  static const int st[3] = {110, 60, 26};
  for (int s = 0; s < 3; s++) {
    int g = 6 * (s + 1), aa = st[s] * a >> 8;
    int x0 = x - g, y0 = y - g, x1 = x + w + g, y1 = y + h + g;
    for (int j = y0; j < y1; j++)
      for (int i = x0; i < x1; i++) {
        int in = i >= x - g + 6 && i < x + w + g - 6 && j >= y - g + 6 && j < y + h + g - 6;
        int corner = (i < x0 + 6 || i >= x1 - 6) && (j < y0 + 6 || j >= y1 - 6);
        if (!in && !corner) pxadd(i, j, c, aa);
      }
  }
}
/* a body with the corners cut by one cell, bevelled */
static void slab(int x, int y, int w, int h, rgb_t face, rgb_t hi, rgb_t lo, int u) {
  fillr(x + u, y, w - 2 * u, h, face);
  fillr(x, y + u, w, h - 2 * u, face);
  fillr(x + u, y, w - 2 * u, u, hi);
  fillr(x, y + u, u, h - 2 * u, hi);
  fillr(x + u, y + h - u, w - 2 * u, u, lo);
  fillr(x + w - u, y + u, u, h - 2 * u, lo);
}

/* ---- text: the firmware's own 5x7 font, scaled */
static int vtext(int x, int y, const char *s, int sc, rgb_t c) {
  for (; *s; s++) {
    int ch = (uint8_t)*s;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *g = FONT5 + (ch - 32) * 7;
    for (int r = 0; r < 7; r++)
      for (int i = 0; i < 5; i++)
        if (g[r] >> (4 - i) & 1) fillr(x + i * sc, y + r * sc, sc, sc, c);
    x += 6 * sc;
  }
  return x;
}
static int vtext_w(const char *s, int sc) { int n = (int)strlen(s); return n ? (6 * n - 1) * sc : 0; }
static void vtext_a(int x, int y, const char *s, int sc, rgb_t c, int a) {
  for (; *s; s++) {
    int ch = (uint8_t)*s;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *g = FONT5 + (ch - 32) * 7;
    for (int r = 0; r < 7; r++)
      for (int i = 0; i < 5; i++)
        if (g[r] >> (4 - i) & 1) fillra(x + i * sc, y + r * sc, sc, sc, c, a);
    x += 6 * sc;
  }
}
static void vtext_c(int cx, int y, const char *s, int sc, rgb_t c) { vtext(cx - vtext_w(s, sc) / 2, y, s, sc, c); }

/* ---- panel state seen by the video */
static int32_t v_encpos[ENC_COUNT];
static uint32_t v_encturn[ENC_COUNT];
static uint32_t v_btn_t[BTN_COUNT], v_key_t[KEY_COUNT];   /* last press, so a short tap still shows */
static uint32_t v_btn_prev, v_key_prev;
void vid_enc(int e, int d) {
  if ((unsigned)e < ENC_COUNT) v_encpos[e] += d, v_encturn[e] = v_now ? v_now : 1;
}

/* ---- captions */
#define NCHAP 16
static char v_chap[NCHAP][32];
static int v_nchap, v_cur_chap = -1;
static char v_title[64], v_body[400];
static uint32_t v_cap_t;
static char v_card_big[48], v_card_small[96];
static int v_card_on;
static uint32_t v_card_t;
static void split(char *s, char **parts, int n) {
  for (int i = 0; i < n; i++) parts[i] = "";
  for (int i = 0; i < n && s; i++) {
    parts[i] = s;
    char *bar = strchr(s, '|');
    if (bar) *bar = 0, s = bar + 1;
    else s = 0;
  }
}
static void trim_nl(char *s) { size_t n = strlen(s); while (n && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0; }
void vid_chapters(char *line) {
  trim_nl(line);
  v_nchap = 0;
  char *s = line;
  while (s && v_nchap < NCHAP) {
    char *bar = strchr(s, '|');
    if (bar) *bar = 0;
    snprintf(v_chap[v_nchap++], 32, "%s", s);
    s = bar ? bar + 1 : 0;
  }
}
void vid_cap(char *line) {
  trim_nl(line);
  char *p[3];
  split(line, p, 3);
  v_cur_chap = atoi(p[0]) - 1;
  snprintf(v_title, sizeof v_title, "%s", p[1]);
  snprintf(v_body, sizeof v_body, "%s", p[2]);
  v_cap_t = v_now;
}
void vid_card(char *line) {
  trim_nl(line);
  if (!strcmp(line, "off")) { if (v_card_on) v_card_on = 0, v_card_t = v_now; return; }
  char *p[2];
  split(line, p, 2);
  snprintf(v_card_big, sizeof v_card_big, "%s", p[0]);
  snprintf(v_card_small, sizeof v_card_small, "%s", p[1]);
  v_card_on = 1;
  v_card_t = v_now;
}

/* ---- layout. The panel is the real FM-1's: its geometry in panel units (after the CoralFlower and
 * ChoralRoot emulators, measured from the device), drawn at PSC. Beside it a magnified copy of the
 * screen, the captions under that, the title and chapters above the panel. */
#define U 4
#define PSC 1.3f
#define PX0 30
#define PY0 372
static int PXc(float u) { return PX0 + (int)lroundf((u - 22.f) * PSC); }
static int PYc(float v) { return PY0 + (int)lroundf((v - 22.f) * PSC); }
static int PL(float u) { return (int)lroundf(u * PSC); }
#define SS 5          /* the big screen: 120 art pixels at 5x */
#define SX 1206
#define SY 46
#define CAPX 1176
#define CAPY 690
#define CAPW 714
#define CAPH 362
/* encoders in our order (SELECT ALGO K1..K4 PRESETS); the MASTER knob sits at (95, 101) */
static const float ENC_U[ENC_COUNT] = {186.5f, 186.5f, 508, 604, 701, 797, 95};
static const float ENC_V[ENC_COUNT] = {101, 191, 101, 101, 101, 101, 191};
static const char *ENC_LBL[ENC_COUNT] = {"SELECT", "ALGORITHM", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4", "PRESETS"};
static const char *ENC_FN[ENC_COUNT] = {"TRACK", "SECTION", "K1", "K2", "K3", "K4", "SOUND"};
/* buttons in our order (OCT- OCT+ FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC): the 6 x 2 grid and the octave pair */
static void btn_rect(int b, float *r) {
  static const float GX[6] = {500, 554, 608, 661, 715, 768};
  if (b < 2) { r[0] = b ? 153 : 87; r[1] = 250; r[2] = 42; r[3] = 22; return; }
  int i = b - 2;
  r[0] = GX[i % 6], r[1] = i < 6 ? 177 : 231, r[2] = 36, r[3] = 36;
}
static const char *BTN_FN[BTN_COUNT] = {"", "", "EFFECTS", "SHORTCUT", "MIXER", "GROOVE", "SOUND", "SONG", "HOME", "SAVE", "CHORDS", "STEPS", "", ""};
/* the 27 keys: two rows of pads, the black notes above */
static const int8_t WOF[KEY_COUNT] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6, 7, -1, 8, -1, 9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15};
static const float WHITE_U[16] = {71, 119, 167, 215, 264, 312, 360, 408, 456, 504, 553, 601, 649, 697, 745, 794};
static const float BLACK_U[11] = {95, 143, 191, 288, 336, 432, 480, 529, 625, 673, 769};
static void key_rect(int k, float *r) {
  int w = 0, bl = 0;
  for (int i = 0; i < k; i++) (WOF[i] >= 0 ? w++ : bl++);
  if (WOF[k] >= 0) r[0] = WHITE_U[w], r[1] = 408;
  else r[0] = BLACK_U[bl], r[1] = 326;
  r[2] = 42, r[3] = 76;
}

/* ---- the 3x5 font, scaled (labels on the panel) */
static int vtext3(int x, int y, const char *s, int sc, rgb_t c) {
  for (; *s; s++) {
    int ch = (uint8_t)*s;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *g = FONT3 + (ch - 32) * 5;
    for (int r = 0; r < 5; r++)
      for (int i = 0; i < 3; i++)
        if (g[r] >> (2 - i) & 1) fillr(x + i * sc, y + r * sc, sc, sc, c);
    x += 4 * sc;
  }
  return x;
}
static int vtext3_w(const char *s, int sc) { int n = (int)strlen(s); return n ? (4 * n - 1) * sc : 0; }
static void vtext3_c(int cx, int y, const char *s, int sc, rgb_t c) { vtext3(cx - vtext3_w(s, sc) / 2, y, s, sc, c); }

/* a rounded rectangle with stepped, pixel-art corners (q: the step) */
static void rrect(int x, int y, int w, int h, int r, int q, rgb_t c) {
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0;
      int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
      if (dx && dy) {
        dx = (dx + q - 1) / q * q, dy = (dy + q - 1) / q * q;
        if (dx * dx + dy * dy > r * r) continue;
      }
      px(x + i, y + j, c);
    }
}
static void rrect_u(float u, float v, float w, float h, float r, rgb_t c) { rrect(PXc(u), PYc(v), PL(w), PL(h), PL(r), U, c); }
static void mask_rect(int x, int y, int w, int h) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++)
      if ((unsigned)i < VW && (unsigned)j < VH) vmask[j][i] = 1;
}

static void vid_build_bg(void) {
  for (int i = 0; i < NPAL; i++) {
    uint16_t c = PAL565[i];
    PALR[i] = (rgb_t){(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
  }
  /* night: bands that step darker to the top, dithered at each step */
  for (int y = 0; y < VH; y++)
    for (int x = 0; x < VW; x++) {
      int band = y / 90, frac = (y % 90) >= 78 && (((x / 6) + (y / 6)) & 1);
      int b = band + frac;
      rgb_t c = {(uint8_t)(12 + b * 2), (uint8_t)(9 + b), (uint8_t)(24 + b * 3)};
      px(x, y, c);
    }
  /* the panel: body, the key bed, the button bed, the octave bed, the screen's bezel */
  rrect(PXc(22) - 4, PYc(22) - 4, PL(860) + 8, PL(522) + 8, PL(38) + 4, 6, K_OUTLINE);
  rrect_u(22, 22, 860, 522, 38, RGB(0x2a2140));
  rrect(PXc(22), PYc(22) + 4, PL(860), PL(522) - 4, PL(38), 6, RGB(0x1b1428));
  mask_rect(PXc(22) - 4, PYc(22) - 4, PL(860) + 8, PL(522) + 8);
  rrect_u(52, 306, 800, 198, 20, RGB(0x0d0a16));
  rrect_u(484, 162, 338, 124, 8, RGB(0x0d0a16));
  rrect_u(77, 243, 127, 36, 6, RGB(0x0d0a16));
  rrect_u(247, 59, 201, 201, 10, K_OUTLINE);
  /* the MASTER knob (the harness has no volume moves; it just sits there) and its label */
  vtext3_c(PXc(95), PYc(101 - 45), "MASTER", 2, K_MUTE);
  vtext3_c(PXc(95), PYc(101 - 33), "VOLUME", 2, K_DIM);
  /* the big screen's bezel, and the caption box */
  fillr(SX - 18, SY - 18, 120 * SS + 36, 120 * SS + 36, K_OUTLINE);
  fillr(SX - 12, SY - 12, 120 * SS + 24, 6, RGB(0x1a1428));
  mask_rect(SX - 18, SY - 18, 120 * SS + 36, 120 * SS + 36);
  slab(CAPX, CAPY, CAPW, CAPH, RGB(0x171030), RGB(0x2d2347), K_OUTLINE, 6);
  mask_rect(CAPX, CAPY, CAPW, CAPH);
  memcpy(vbg, vf, sizeof vf);
}

/* ---- dynamic drawing */
static void draw_rain(void) {
  static int init;
  static int rx[150], ry[150], rs[150], rl[150];
  if (!init) {
    uint32_t s = 12345;
    for (int i = 0; i < 150; i++) {
      s = s * 1103515245u + 12345u; rx[i] = (int)((s >> 8) % (VW / 6)) * 6;
      s = s * 1103515245u + 12345u; ry[i] = (int)((s >> 8) % VH);
      s = s * 1103515245u + 12345u; rs[i] = 18 + (int)((s >> 8) % 4) * 6;
      s = s * 1103515245u + 12345u; rl[i] = 18 + (int)((s >> 8) % 4) * 6;
    }
    init = 1;
  }
  for (int i = 0; i < 150; i++) {
    int y0 = (ry[i] + (int)v_frames * rs[i]) % (VH + 60) - 60;
    int a = 40 + (rl[i] - 18) * 2;
    for (int y = y0; y < y0 + rl[i]; y++)
      for (int x = rx[i]; x < rx[i] + 3; x++)
        if ((unsigned)y < VH && !vmask[y][x]) pxa(x, y, K_RAIN, a);
  }
}

static rgb_t screen_px(int x, int y) {   /* panel pixel (x, y) of the 240 x 240 LCD */
  uint16_t c = fb[y * SCREEN_W + x];
  c = (uint16_t)(c >> 8 | c << 8);
  return (rgb_t){(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
}
static void draw_screen(void) {
  int sr = 0, sg = 0, sb = 0;
  for (int y = 0; y < 120; y++)
    for (int x = 0; x < 120; x++) {
      rgb_t c = screen_px(x * 2, y * 2);
      sr += c.r, sg += c.g, sb += c.b;
      for (int j = 0; j < SS; j++) {
        uint8_t *p = vf[SY + y * SS + j][SX + x * SS];
        for (int i = 0; i < SS; i++, p += 3) p[0] = c.r, p[1] = c.g, p[2] = c.b;
      }
    }
  rgb_t avg = {(uint8_t)(sr / 14400), (uint8_t)(sg / 14400), (uint8_t)(sb / 14400)};
  glow(SX - 18, SY - 18, 120 * SS + 36, 120 * SS + 36, avg, 200);
  /* the same screen on the panel, at its real size */
  int lx = PXc(272), ly = PYc(84), ls = PL(150);
  for (int y = 0; y < ls; y++)
    for (int x = 0; x < ls; x++) px(lx + x, ly + y, screen_px(x * 240 / ls, y * 240 / ls));
  glow(lx, ly, ls, ls, avg, 120);
}

static uint32_t since(uint32_t t) { return t ? v_now - t : 1u << 30; }

static void knob_at(int cx, int cy, int r, int32_t pos, int hot) {
  int rr = r + U;
  for (int j = -rr; j < rr; j += U)
    for (int i = -rr; i < rr; i += U) {
      float fx = i + U / 2.f, fy = j + U / 2.f, d = sqrtf(fx * fx + fy * fy);
      if (d < r - U) {
        float lit = -(fx + fy) / (1.414f * r);
        rgb_t c = lit > 0.45f ? K_FACE_HI : lit < -0.5f ? RGB(0x1c1530) : K_FACE;
        if (d > r - 2 * U && ((i / U + j / U) & 1)) c = RGB(0x1c1530);   /* the knurled rim */
        fillr(cx + i, cy + j, U, U, c);
      } else if (d < r) {
        fillr(cx + i, cy + j, U, U, K_OUTLINE);
      } else if (d < r + U && hot) {
        for (int y = cy + j; y < cy + j + U; y++)
          for (int x = cx + i; x < cx + i + U; x++) pxadd(x, y, K_AMBER, hot);
      }
    }
  float a = (pos * 18.f - 90.f) * 3.14159265f / 180.f;
  for (float t = 0.2f; t <= 0.62f; t += 0.07f) {
    int x = cx + (int)floorf(cosf(a) * t * r / U) * U, y = cy + (int)floorf(sinf(a) * t * r / U) * U;
    fillr(x, y, U, U, hot ? K_AMBER : K_PAPER);
  }
}
static void draw_knob(int e) {
  int cx = PXc(ENC_U[e]), cy = PYc(ENC_V[e]), r = PL(21);
  uint32_t ago = since(v_encturn[e]);
  int hot = ago < 600 ? (int)(256 - ago * 256 / 600) : 0;
  knob_at(cx, cy, r, v_encpos[e], hot);
  vtext3_c(cx, PYc(ENC_V[e] - 45), ENC_LBL[e], 2, hot ? K_AMBER : K_MUTE);
  vtext3_c(cx, PYc(ENC_V[e] - 33), ENC_FN[e], 2, e == 0 || e == 1 || e == 6 ? K_CYAN : K_DIM);
}

static rgb_t btn_label_col(int b) {
  switch (b) {
  case BTN_PLAY: return K_LIME;
  case BTN_REC: return K_PINK;
  case BTN_FX: case BTN_ENV: case BTN_LFO: case BTN_EDIT: case BTN_GLO: case BTN_HOME: case BTN_SEQ: return K_CYAN;
  default: return K_AMBER;
  }
}
static void draw_button(int b) {
  float r[4];
  btn_rect(b, r);
  int x = PXc(r[0]), y = PYc(r[1]), w = PL(r[2]), h = PL(r[3]);
  int down = (h_btn >> b & 1u) || since(v_btn_t[b]) < 160;
  int lit = led_b >> b & 1u;
  rgb_t face = K_FACE, ledc = b == BTN_PLAY ? K_LIME : b == BTN_REC ? K_RED : K_AMBER;
  if (lit) face = b == BTN_PLAY ? RGB(0x3f6a24) : b == BTN_REC ? RGB(0x8a2020) : K_AMBERD;
  if (lit) glow(x, y, w, h, ledc, 150);
  rrect(x, y + 4, w, h, 6, 2, K_OUTLINE);
  int oy = down ? 4 : 0;
  rrect(x, y + oy, w, h, 6, 2, lit ? ledc : K_FACE_HI);
  rrect(x + 2, y + oy + 4, w - 4, h - 6, 5, 2, face);
  if (down) glow(x, y + oy, w, h, K_PAPER, 90);
  int sc = b < 2 ? 2 : 2;
  vtext3_c(x + w / 2, y + oy + h / 2 - 5 * sc / 2, BTN_N[b], sc, lit ? K_PAPER : btn_label_col(b));
  if (BTN_FN[b][0]) vtext3_c(x + w / 2, y - 16, BTN_FN[b], 2, K_DIM);
}

static const char *key_label(int k, char *buf) {
  static const char *NN[12] = {"F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#", "E"};
  int w = WOF[k];
  int pg = ui_page();
  if (pg == 1) {   /* steps: the lower pads are steps 1-16, the upper ones pick a drum or a bar */
    if (w >= 0) { snprintf(buf, 8, "%d", w + 1); return buf; }
    return "";
  }
  if (pg == 4) {   /* mixer: the mutes */
    static const char *T[6] = {"DRUM", "BASS", "KEYS", "LEAD", "PAD", "BELL"};
    return w >= 0 && w < 6 ? T[w] : "";
  }
  if (L.sel == 0) {
    static const char *DN[8] = {"KICK", "SNARE", "CLAP", "C.HAT", "O.HAT", "TOM", "RIM", "XTRA"};
    if (w >= 0) return w < 8 ? DN[w] : "SOFT";
    int bi = 0;
    for (int i = 0; i < k; i++) bi += WOF[i] < 0;
    return bi < 8 ? "ACC" : "";
  }
  snprintf(buf, 8, "%s%d", NN[k % 12], 3 + (k + 5) / 12 + L.oct);
  return buf;
}
static void draw_keys(void) {
  char buf[8];
  for (int k = 0; k < KEY_COUNT; k++) {
    float r[4];
    key_rect(k, r);
    int x = PXc(r[0]), y = PYc(r[1]), w = PL(r[2]), h = PL(r[3]);
    int down = (h_keys >> k & 1u) || since(v_key_t[k]) < 140;
    int lit = led_k >> k & 1u;
    if (down) glow(x, y, w, h, K_AMBER, 140);
    rrect(x - 2, y - 2, w + 4, h + 4, w / 2 + 2, 4, K_OUTLINE);
    rrect(x, y, w, h, w / 2, 4, down ? RGB(0x5a4628) : K_FACE);
    rrect(x + 4, y + 4, w - 8, h / 2, w / 2 - 4, 4, down ? RGB(0x6f5a2a) : RGB(0x3a2e5c));   /* the cap's top light */
    /* the LED strip */
    int lw = PL(8), lh = PL(30), lxx = x + w / 2 - lw / 2, lyy = y + PL(14);
    rgb_t lc = down || lit ? K_AMBER : RGB(0x120d20);
    rrect(lxx, lyy, lw, lh, lw / 2, 2, lc);
    if (lit && !down) glow(lxx, lyy, lw, lh, K_AMBER, 90);
    const char *l = key_label(k, buf);
    if (l[0]) {   /* the 5x7 font where it fits (it has a real #), else the 3x5 */
      rgb_t lc2 = down ? K_AMBER : K_MUTE;
      if (vtext_w(l, 2) <= w - 6) vtext_c(x + w / 2, y + PL(52), l, 2, lc2);
      else vtext3_c(x + w / 2, y + PL(54), l, 2, lc2);
    }
  }
}
/* body text with [CHIPS], wrapped to the column; reveals the first n characters */
static void draw_body(int x, int y, int w, const char *s, int sc, int reveal) {
  int adv = 6 * sc, maxc = w / adv, lh = 11 * sc, cx = 0, line = 0, shown = 0;
  char word[64];
  const char *p = s;
  while (*p) {
    while (*p == ' ') p++;
    if (!*p) break;
    int n = 0;
    while (p[n] && p[n] != ' ' && n < 63) n++;
    memcpy(word, p, (size_t)n);
    word[n] = 0;
    p += n;
    int vis = n;
    for (int i = 0; i < n; i++) if (word[i] == '[' || word[i] == ']') vis--;
    int need = vis + (strchr(word, '[') ? 1 : 0);
    if (cx && cx + need > maxc) cx = 0, line++;
    const char *ob = strchr(word, '['), *cb = strchr(word, ']');
    if (ob && cb && shown < reveal) {   /* the chip behind [WORD], drawn once so it never clips a glyph */
      int c0 = (int)(ob - word), nin = (int)(cb - ob - 1);
      fillr(x + (cx + c0) * adv, y + line * lh - sc * 2, nin * adv + sc * 5, 11 * sc, RGB(0x2f2450));
    }
    int chip = 0, off = 0;
    for (int i = 0; i < n; i++) {
      char ch = word[i];
      if (ch == '[') { chip = 1; off = sc * 3; continue; }
      if (ch == ']') { chip = 0; off = sc * 6; continue; }
      if (shown >= reveal) return;
      char t[2] = {ch, 0};
      vtext(x + cx * adv + off, y + line * lh, t, sc, chip ? K_AMBER : K_PAPER);
      cx++;
      shown++;
    }
    if (strchr(word, '[')) cx++;
    cx++;
    shown++;
  }
}

static void draw_column(void) {
  /* the title and the chapters, above the panel */
  int x = 40, y = 30;
  vtext(x, y, "LANTERN", 7, K_AMBER);
  glow(x, y, vtext_w("LANTERN", 7), 49, K_AMBER, 40);
  vtext(x + vtext_w("LANTERN", 7) + 30, y + 24, "GROOVEBOX FIRMWARE FOR THE FM-1", 2, K_CYAN);
  for (int i = 0; i < v_nchap; i++) {
    char b[48];
    snprintf(b, sizeof b, "%02d %s", i + 1, v_chap[i]);
    int cx = x + (i / 4) * 372, cy = 112 + (i % 4) * 56;
    rgb_t c = i == v_cur_chap ? K_AMBER : i < v_cur_chap ? K_MUTE : K_DIM;
    if (i == v_cur_chap) {
      fillr(cx - 10, cy - 10, 352, 41, RGB(0x231a3a));
      fillr(cx - 10, cy - 10, 6, 41, K_AMBER);
    }
    vtext(cx + 4, cy, b, 3, c);
  }
  /* the caption, under the big screen */
  if (v_title[0]) {
    uint32_t ago = since(v_cap_t);
    int reveal = (int)(ago * 70 / 1000);   /* characters per second */
    int n = reveal < (int)strlen(v_title) ? reveal : (int)strlen(v_title);
    char t[64];
    snprintf(t, sizeof t, "%.*s", n, v_title);
    vtext(CAPX + 30, CAPY + 30, t, 4, K_AMBER);
    if (reveal > (int)strlen(v_title)) draw_body(CAPX + 30, CAPY + 100, CAPW - 54, v_body, 3, reveal - (int)strlen(v_title));
  }
}

/* the title card, centred on whatever frame T is: the night closes in, the name glows, a row of lanterns */
static void draw_card(void) {
  uint32_t ago = since(v_card_t);
  int a = v_card_on ? (ago >= 700 ? 256 : (int)(ago * 256 / 700)) : (ago >= 700 ? 0 : 256 - (int)(ago * 256 / 700));
  if (a <= 0 || !v_card_big[0]) return;
  fillra(0, 0, TW, TH, K_NIGHT, a * 242 >> 8);
  int sc = 18;
  while (sc > 4 && vtext_w(v_card_big, sc) > TW - 160) sc--;
  int ssc = 4;
  while (ssc > 2 && vtext_w(v_card_small, ssc) > TW - 100) ssc--;
  int gap = 5 * sc, bh = 7 * sc + gap + 7 * ssc;
  int ty = (TH - bh) / 2 - TH / 30, w = vtext_w(v_card_big, sc), x = (TW - w) / 2;
  glow(x, ty, w, 7 * sc, K_AMBER, a / 3);
  vtext_a(x, ty, v_card_big, sc, K_AMBER, a);
  /* the alley's lanterns, one per track */
  static const uint32_t LC[6] = {0xffcf6b, 0xff4f9a, 0x4ff0ff, 0x8bd450, 0xff8a3d, 0xb48cff};
  int ls = sc / 2 + 2, lg = ls * 2, lw = 6 * ls + 5 * lg, ly = ty + 7 * sc + (gap - ls) / 2;
  for (int i = 0; i < 6; i++) {
    int lx = (TW - lw) / 2 + i * (ls + lg);
    glow(lx, ly, ls, ls, RGB(LC[i]), a / 4);
    fillra(lx, ly, ls, ls, RGB(LC[i]), a);
  }
  vtext_a((TW - vtext_w(v_card_small, ssc)) / 2, ty + 7 * sc + gap, v_card_small, ssc, K_CYAN, a);
}

/* nearest-neighbour copy of a region of the 16:9 frame into the 9:16 one */
static void blit_v(int sx, int sy, int sw, int sh, int dx, int dy, int dw) {
  int dh = sh * dw / sw;
  for (int j = 0; j < dh && dy + j < VVH; j++) {
    const uint8_t *src = vf[sy + j * sh / dh][sx];
    for (int i = 0; i < dw && dx + i < VVW; i++) memcpy(vv[dy + j][dx + i], src + (i * sw / dw) * 3, 3);
  }
}
static void compose_vertical(void) {
  for (int y = 0; y < VVH; y++)
    for (int x = 0; x < VVW; x++) vv[y][x][0] = 0x0e, vv[y][x][1] = 0x0a, vv[y][x][2] = 0x1c;
  blit_v(1188, 28, 636, 636, 222, 24, 636);      /* the big screen */
  blit_v(1176, 690, 714, 362, 4, 676, 1071);     /* the caption */
  blit_v(20, 362, 1140, 700, 0, 1236, 1080);     /* the panel */
}
static void fade_in(uint8_t *p, size_t n) {   /* open from black, eased (the audio fades in at the mux) */
  if (v_frames >= FADE_IN_FRAMES) return;
  uint32_t f = v_frames * 256u / FADE_IN_FRAMES, g = f * f >> 8;
  for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(p[i] * g >> 8);
}

static void vid_frame(void) {
  memcpy(vf, vbg, sizeof vf);
  draw_rain();
  draw_screen();
  knob_at(PXc(95), PYc(101), PL(21), (int32_t)(h_master * 14 / 1023) - 7, 0);   /* MASTER */
  for (int e = 0; e < ENC_COUNT; e++) draw_knob(e);
  for (int b = 0; b < BTN_COUNT; b++) draw_button(b);
  draw_keys();
  draw_column();
  compose_vertical();
  draw_card();
  T = &vv[0][0][0], TW = VVW, TH = VVH;
  draw_card();
  T = &vf[0][0][0], TW = VW, TH = VH;
  fade_in(&vf[0][0][0], sizeof vf);
  fade_in(&vv[0][0][0], sizeof vv);
  fwrite(vf, 1, sizeof vf, vpipe);
  if (vpipe2) fwrite(vv, 1, sizeof vv, vpipe2);
  v_frames++;
}

void vid_open(const char *out) {
  char cmd[1200];
  snprintf(cmd, sizeof cmd,
           "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s %dx%d -r %d -i - "
           "-c:v libx264 -preset medium -crf 16 -tune animation -pix_fmt yuv420p -movflags +faststart '%s'",
           VW, VH, FPS, out);
  vpipe = popen(cmd, "w");
  if (!vpipe) { perror("ffmpeg"); exit(1); }
  /* the 9:16 cut beside it: OUT.mp4 -> OUT_v.mp4 */
  char vout[600];
  snprintf(vout, sizeof vout, "%s", out);
  char *dot = strrchr(vout, '.');
  if (dot) *dot = 0;
  strncat(vout, "_v.mp4", sizeof vout - strlen(vout) - 1);
  snprintf(cmd, sizeof cmd,
           "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s %dx%d -r %d -i - "
           "-c:v libx264 -preset medium -crf 17 -tune animation -pix_fmt yuv420p -movflags +faststart '%s'",
           VVW, VVH, FPS, vout);
  vpipe2 = popen(cmd, "w");
  vid_build_bg();
  v_start_ms = now_ms;
  v_frames = 0;
}
void vid_close(void) {
  if (vpipe) pclose(vpipe), vpipe = 0;
  if (vpipe2) pclose(vpipe2), vpipe2 = 0;
  fprintf(stderr, "video: %u frames\n", v_frames);
}
void vid_ms(void) {
  v_now = now_ms;
  /* presses seen this millisecond, so a tap shorter than a frame still shows */
  uint32_t nb = h_btn & ~v_btn_prev, nk = h_keys & ~v_key_prev;
  for (int b = 0; b < BTN_COUNT; b++) if (nb >> b & 1u) v_btn_t[b] = v_now;
  for (int k = 0; k < KEY_COUNT; k++) if (nk >> k & 1u) v_key_t[k] = v_now;
  v_btn_prev = h_btn, v_key_prev = h_keys;
  if (!vpipe) return;
  if ((uint64_t)(now_ms - v_start_ms) * FPS >= (uint64_t)v_frames * 1000u) vid_frame();
}
