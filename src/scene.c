/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN's alley: a rainy night street, built once into bg[], then the living things on top every
 * frame: six paper lanterns on a wire (one per track, lit by what that track plays), rain, steam
 * from the ramen stall, neon that flickers and breathes with the kick, a cat on the vending machine,
 * and the lanterns' light wobbling in the puddles. */
#include "lt.h"
#include "gfx.h"

#define SY 8   /* the scene's first canvas row */
#define SH 56

static uint8_t bg[CW * SH];
static uint32_t srng = 0x51ED2701u;
static uint32_t rnd(void) {
  srng ^= srng << 13;
  srng ^= srng >> 17;
  srng ^= srng << 5;
  return srng;
}
static inline void b_px(int x, int y, int c) {
  if ((unsigned)x < CW && (unsigned)y < SH)
    bg[y * CW + x] = (uint8_t)c;
}
static void b_fill(int x, int y, int w, int h, int c) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++)
      b_px(i, j, c);
}

/* track colors: body, light, dim */
const uint8_t TRK_COL[NTRK][3] = {
    {C_ORANGE, C_AMBER, C_AMBERD}, {C_PINK, C_PINK2, C_PINKD}, {C_CYAN, C_CYAN2, C_CYAND},
    {C_LIME, C_LIME2, C_LIMED}, {C_VIOLET, C_VIOLET2, C_VIOLETD}, {C_CORAL, C_CORAL2, C_CORALD},
};

static int wire_y(int x) { /* the lantern wire's sag between the two buildings */
  int d = x - 62;
  return 3 + 8 - (8 * d * d) / (34 * 34);
}
static const uint8_t LX[NTRK] = {32, 43, 54, 65, 76, 87};

static void build_bg(void) {
  /* sky: bands with dithered seams */
  static const uint8_t BAND[] = {C_NIGHT0, C_NIGHT1, C_NIGHT2, C_NIGHT3, C_DUSK, C_PLUM, C_HAZE};
  static const uint8_t BY[] = {0, 6, 13, 20, 26, 30, 33};
  for (int y = 0; y < 38; y++) {
    int b = 0;
    for (int k = 0; k < 7; k++)
      if (y >= BY[k])
        b = k;
    for (int x = 0; x < CW; x++) {
      int c = BAND[b];
      if (b < 6 && y >= BY[b + 1] - 2 && ((x + y) & 1))
        c = BAND[b + 1];
      b_px(x, y, c);
    }
  }
  /* far skyline with a few lit windows */
  for (int x = 0; x < CW;) {
    int w = 4 + (int)(rnd() % 9), top = 14 + (int)(rnd() % 16);
    if (x > 40 && x < 80)
      top += 4;
    b_fill(x, top, w, 40 - top, C_FAR);
    if (rnd() & 1)
      b_px(x + w / 2, top - 1, C_FAR), b_px(x + w / 2, top - 2, C_MUTED);   /* antennas */
    for (int yy = top + 2; yy < 38; yy += 3)
      for (int xx = x + 1; xx < x + w - 1; xx += 2) {
        uint32_t r = rnd() % 23;
        if (r == 0) b_px(xx, yy, C_AMBERD);
        else if (r == 1) b_px(xx, yy, C_CYAND);
        else if (r == 2) b_px(xx, yy, C_AMBER);
      }
    x += w + (int)(rnd() % 2);
  }
  /* ground: sidewalk, street, puddles */
  b_fill(0, 40, CW, SH - 40, C_DEEP);
  b_fill(0, 40, CW, 2, C_EDGE);
  b_fill(0, 42, CW, 1, C_SHADOW);
  for (int k = 0; k < 6; k++) { /* puddles under the lanterns */
    int cx = LX[k] + 3, cy = 48 + (k & 1) * 3, rw = 5 + (int)(rnd() % 3);
    for (int j = -1; j <= 1; j++)
      for (int i = -rw; i <= rw; i++)
        if (i * i * 4 + j * j * rw * rw * 3 <= rw * rw * 4)
          b_px(cx + i, cy + j, C_PUDDLE);
  }
  for (int i = 0; i < 40; i++) /* wet glints */
    b_px((int)(rnd() % CW), 44 + (int)(rnd() % 12), C_NIGHT2);
  /* left building */
  b_fill(0, 0, 27, 40, C_NEAR);
  b_fill(26, 0, 1, 40, C_EDGE);
  static const int8_t WYS[3] = {2, 28, 34};   /* rows above and below the RAMEN sign, never behind it */
  for (int wi = 0; wi < 3; wi++)
    for (int wx = 3, wy = WYS[wi]; wx < 22 && wy < 36; wx += 7) {
      int lit = (rnd() % 3) != 0;
      b_fill(wx, wy, 4, 4, lit ? C_ORANGE : C_NIGHT1);
      if (lit) {
        b_fill(wx, wy, 4, 1, C_AMBER);
        b_px(wx + 1, wy + 1, C_AMBER);
      }
      b_fill(wx - 1, wy + 4, 6, 1, C_EDGE);          /* sills */
    }
  /* right building */
  b_fill(97, 2, 23, 38, C_NEAR);
  b_fill(97, 2, 1, 38, C_EDGE);
  b_fill(97, 2, 23, 1, C_EDGE);
  for (int wy = 6; wy < 34; wy += 8)
    for (int wx = 108; wx < 119; wx += 6) {
      int lit = (rnd() % 2) != 0;
      b_fill(wx, wy, 4, 5, lit ? C_AMBERD : C_NIGHT1);
      if (lit)
        b_fill(wx + 1, wy + 1, 2, 2, C_ORANGE);
    }
  /* the ramen stall */
  for (int i = 0; i < 30; i++) { /* roof */
    b_px(29 + i, 27, C_WOOD2);
    b_px(29 + i, 28, C_WOOD1);
    b_px(29 + i, 29, C_WOOD0);
  }
  b_fill(30, 30, 28, 10, C_GLOW);                    /* inside, warm */
  b_fill(31, 34, 26, 3, C_ORANGE);
  b_fill(31, 34, 26, 1, C_AMBER);
  for (int p = 0; p < 4; p++) {                      /* noren curtain */
    b_fill(31 + p * 7, 30, 6, 4, C_NOREN);
    b_px(31 + p * 7 + 2, 31, C_CREAM);
    b_px(31 + p * 7 + 3, 31, C_CREAM);
    b_px(31 + p * 7 + 2, 32, C_CREAM);
  }
  b_fill(30, 37, 28, 3, C_WOOD1);                    /* counter */
  b_fill(30, 37, 28, 1, C_WOOD2);
  b_fill(29, 30, 1, 10, C_WOOD0);
  b_fill(58, 30, 1, 10, C_WOOD0);
  for (int s = 0; s < 3; s++)                        /* stools */
    b_fill(34 + s * 8, 40, 3, 1, C_WOOD0);
  for (int i = 0; i < 30; i++)                       /* its light on the wet sidewalk */
    if (i & 1)
      b_px(29 + i, 41, C_AMBERD);
  /* the vending machine */
  {
    const spr_t *s = &SPR_VEND;
    for (int j = 0; j < s->h; j++)
      for (int i = 0; i < s->w; i++)
        if (s->px[j * s->w + i] != TRANSP)
          b_px(82 + i, 25 + j, s->px[j * s->w + i]);
    for (int i = 0; i < 14; i++)
      if (!(i & 1))
        b_px(81 + i, 41, C_CYAND);
  }
  /* AC unit and a plant on the right building */
  for (int j = 0; j < SPR_AC.h; j++)
    for (int i = 0; i < SPR_AC.w; i++)
      b_px(99 + i, 22 + j, SPR_AC.px[j * SPR_AC.w + i]);
  for (int j = 0; j < SPR_PLANT.h; j++)
    for (int i = 0; i < SPR_PLANT.w; i++)
      if (SPR_PLANT.px[j * SPR_PLANT.w + i] != TRANSP)
        b_px(3 + i, 22 + j, SPR_PLANT.px[j * SPR_PLANT.w + i]);
  /* the street: stall and vending light smeared in the wet asphalt, a manhole, crates */
  for (int j = 0; j < 9; j++)
    for (int i = 0; i < 26; i++)
      if (((i + j) & 1) == 0 && (int)(rnd() % 9) > j)
        b_px(31 + i, 44 + j, j < 3 ? C_AMBERD : C_GLOW);
  for (int j = 0; j < 8; j++)
    for (int i = 0; i < 10; i++)
      if (((i + j) & 1) == 0 && (int)(rnd() % 8) > j)
        b_px(83 + i, 44 + j, C_CYAND);
  for (int i = -4; i <= 4; i++) { /* manhole */
    b_px(66 + i, 52, C_EDGE);
    if (i > -4 && i < 4)
      b_px(66 + i, 53, C_NIGHT3);
  }
  b_px(64, 52, C_MUTED), b_px(68, 52, C_MUTED);
  b_fill(108, 34, 8, 6, C_WOOD1);                   /* crates by the door */
  b_fill(108, 34, 8, 1, C_WOOD2);
  b_fill(111, 34, 1, 6, C_WOOD0);
  b_fill(110, 29, 6, 5, C_WOOD0);
  b_fill(110, 29, 6, 1, C_WOOD1);
  for (int j = 0; j < SPR_PLANT.h; j++)
    for (int i = 0; i < SPR_PLANT.w; i++)
      if (SPR_PLANT.px[j * SPR_PLANT.w + i] != TRANSP)
        b_px(110 + i, 24 + j, SPR_PLANT.px[j * SPR_PLANT.w + i]);
  /* the moon */
  for (int j = 0; j < SPR_MOON.h; j++)
    for (int i = 0; i < SPR_MOON.w; i++)
      if (SPR_MOON.px[j * SPR_MOON.w + i] != TRANSP)
        b_px(64 + i, 2 + j, SPR_MOON.px[j * SPR_MOON.w + i]);
  /* the wire */
  for (int x = 26; x <= 97; x++)
    b_px(x, wire_y(x), C_MUTED);
}

/* ---- living things */
#define NDROP 40
static int8_t dx[NDROP], dyv[NDROP];
static uint8_t splash[NDROP];
static uint8_t steam_y[3], steam_x[3];
static uint8_t stars[14][2];

void scene_init(void) {
  build_bg();
  for (int i = 0; i < NDROP; i++) {
    dx[i] = (int8_t)(rnd() % CW);
    dyv[i] = (int8_t)(rnd() % 46);
  }
  for (int i = 0; i < 3; i++)
    steam_y[i] = (uint8_t)(i * 4), steam_x[i] = 0;
  for (int i = 0; i < 14; i++) {
    stars[i][0] = (uint8_t)(28 + rnd() % 68);
    stars[i][1] = (uint8_t)(rnd() % 14);
  }
}

static inline void s_px(int x, int y, int c) { g_px(x, y + SY, c); }

static void lantern(int k, int frame) {
  const uint8_t *tc = TRK_COL[k];
  int a = L.act[k], mute = P.trk[k].mute;
  int sway = L.playing ? (((L.beat_pulse + k) & 1) ? 1 : 0) : 0;
  int x = LX[k] + sway - 3, y = wire_y(LX[k]) + 1;
  /* glow first (behind): a soft round halo, denser near the paper */
  if (!mute && a > 40) {
    int r2 = a > 160 ? 49 : 30;                       /* radius^2 around the lantern's middle */
    for (int j = -7; j <= 7; j++)
      for (int i = -7; i <= 7; i++) {
        int d2 = i * i + (j * j * 3) / 4;
        if (d2 > r2)
          continue;
        int near = d2 < r2 / 2;
        int px = x + 3 + i, py = y + 4 + j;
        if (near ? ((px + py + frame) & 1) == 0 : ((px & 1) == 0 && ((py + frame) & 1) == 0))
          s_px(px, py, tc[2]);
      }
  }
  uint8_t from[2] = {C_ORANGE, C_AMBER}, to[2];
  if (mute) {
    to[0] = C_NIGHT3, to[1] = C_NIGHT2;
  } else if (a > 100) {
    to[0] = tc[0], to[1] = tc[1];
  } else if (a > 20) {
    to[0] = tc[0], to[1] = tc[0];
  } else {
    to[0] = tc[2], to[1] = tc[0];
  }
  g_spr_recolor(x, y + SY, &SPR_LANTERN, from, to, 2);
  /* the selected track: a little spark above, blinking */
  if (L.sel == k && (frame & 4))
    s_px(x + 3, y - 2, C_CREAM);
  /* its light in the puddle */
  if (!mute && a > 30) {
    int cy = 47 + (k & 1) * 3;
    for (int j = 0; j < 4; j++) {
      int wob = ((frame + j + k) & 3) == 0 ? 1 : 0;
      s_px(LX[k] + 2 + wob, cy + j, j < 2 ? tc[0] : tc[2]);
      if (a > 140)
        s_px(LX[k] + 3 + wob, cy + j, tc[2]);
    }
  }
}

void scene_draw(uint32_t tick) {
  uint32_t frame = tick;
  memcpy(cv + SY * CW, bg, sizeof bg);
  /* stars */
  for (int i = 0; i < 14; i++) {
    int tw = ((frame >> 2) + (uint32_t)i * 7u) % 11u;
    s_px(stars[i][0], stars[i][1], tw == 0 ? C_WHITE : tw < 4 ? C_LAV : C_MUTED);
  }
  /* neon: "RAMEN" on the left, breathing with the kick, a flicker now and then */
  int flick = ((frame * 2654435761u) >> 27) == 3u;
  int pk = L.pump_env > 120;
  int nc = flick ? C_PINKD : pk ? C_PINK2 : C_PINK;
  /* a dark board with a double neon tube and a soft pink halo on the wall around it */
  if (!flick)
    for (int y = SY + 8; y < SY + 26; y++)
      for (int x = 0; x < 27; x++)
        if (((x + y) & 1) && (y < SY + 10 || y > SY + 23 || x < 1 || x > 25))
          g_px(x, y, pk ? C_PINK2 : C_PINKD);
  g_fill(1, SY + 10, 25, 14, C_VOID);
  g_box(1, SY + 10, 25, 14, flick ? C_NIGHT3 : nc);
  g_hline(4, SY + 21, 19, flick ? C_NIGHT2 : C_PINKD);   /* a second, dimmer tube under the word */
  g_text3(4, SY + 14, "RAMEN", nc);
  /* the neon in the wet street, broken up by the ripples */
  for (int i = 0; i < 19; i += 2)
    if (((i + tick) % 5u) != 0u)
      s_px(4 + i + (int)((tick >> 1) & 1u), 45 + (i % 3), flick ? C_NIGHT2 : C_PINKD);
  /* the cyan sign on the right: stacked glyph strokes */
  int cc = ((frame + 5) % 37u) == 0 ? C_CYAND : C_CYAN;
  g_box(100, SY + 6, 6, 14, C_CYAND);
  g_hline(101, SY + 8, 4, cc);
  g_vline(102, SY + 8, 3, cc);
  g_hline(101, SY + 12, 4, cc);
  g_vline(101, SY + 13, 2, cc);
  g_vline(104, SY + 13, 2, cc);
  g_hline(101, SY + 16, 4, cc);
  g_px(103, SY + 17, cc);
  /* lanterns */
  for (int k = 0; k < NTRK; k++)
    lantern(k, (int)frame);
  /* the cat on the vending machine: bobs on the beat, blinks */
  int bob = L.playing && (L.beat_pulse & 1) ? 1 : 0;
  int blink = (frame % 47u) < 2u;
  g_spr(85, SY + 16 + bob, blink ? &SPR_CAT_BLINK : &SPR_CAT, 0);
  {
    int tf = (int)((frame >> 2) & 3);                 /* the tail */
    static const int8_t TX[4][3] = {{7, 8, 9}, {7, 8, 8}, {7, 8, 9}, {7, 7, 8}};
    for (int i = 0; i < 3; i++)
      s_px(85 + TX[tf][i], 16 + 8 - i + bob - (i == 2 ? (tf & 1) : 0), C_SHADOW);
  }
  /* steam from the stall */
  for (int i = 0; i < 3; i++) {
    int y = 30 - steam_y[i], x = 41 + i * 5 + (((frame >> 1) + (uint32_t)i) % 3u == 0u ? 1 : 0);
    if (steam_y[i] < 12) {
      s_px(x, y, steam_y[i] < 6 ? C_STEAM : C_MUTED);
      if (steam_y[i] < 4)
        s_px(x + 1, y + 1, C_STEAM);
    }
    if ((frame & 1) == 0)
      steam_y[i] = (uint8_t)((steam_y[i] + 1) % 16);
  }
  /* rain: more in the louder sections */
  int ndrop = L.cur_sec == 3 ? NDROP : L.cur_sec == 0 || L.cur_sec == 6 ? 18 : 28;
  for (int i = 0; i < ndrop; i++) {
    int x = dx[i], y = dyv[i];
    if (splash[i]) {
      s_px(x - 1, y, C_RAIN);
      s_px(x + 1, y, C_RAIN);
      splash[i] = 0;
      dyv[i] = (int8_t)(-(int)(rnd() % 8));
      dx[i] = (int8_t)(rnd() % CW);
      continue;
    }
    if (y >= 0) {
      s_px(x, y, C_RAIN2);
      s_px(x - 1, y - 1, C_RAIN);
      s_px(x - 1, y - 2, C_RAIN);
    }
    dyv[i] = (int8_t)(y + 4);
    dx[i] = (int8_t)((x + 1) % CW);
    int ground = 42 + (i % 13);
    if (dyv[i] >= ground && dyv[i] < SH) {
      dyv[i] = (int8_t)ground;
      splash[i] = 1;
    }
  }
  g_dirty(SY, SY + SH);
}
