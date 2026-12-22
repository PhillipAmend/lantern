/* SPDX-License-Identifier: GPL-3.0-only */
#include "lt.h"
#include "gfx.h"

uint8_t cv[CW * CH];
static int dy0 = CH, dy1 = 0;

void g_init(void) {
  memset(cv, C_VOID, sizeof cv);
  dy0 = 0, dy1 = CH;
}

void g_dirty(int y0, int y1) {
  if (y0 < 0) y0 = 0;
  if (y1 > CH) y1 = CH;
  if (y0 < dy0) dy0 = y0;
  if (y1 > dy1) dy1 = y1;
}

void g_flush(void) {
  if (dy0 >= dy1)
    return;
  uint16_t *fb = screen_buffer();
  for (int y = dy0; y < dy1; y++) {
    const uint8_t *src = cv + y * CW;
    uint16_t *a = fb + (2 * y) * SCREEN_W, *b = a + SCREEN_W;
    for (int x = 0; x < CW; x++) {
      uint16_t c = PAL565[src[x] < NPAL ? src[x] : 0];
      a[2 * x] = a[2 * x + 1] = c;
      b[2 * x] = b[2 * x + 1] = c;
    }
  }
  screen_dirty(2 * dy0, 2 * dy1);
  dy0 = CH, dy1 = 0;
}

void g_fill(int x, int y, int w, int h, int c) {
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > CW) x1 = CW;
  if (y1 > CH) y1 = CH;
  for (int j = y; j < y1; j++)
    memset(cv + j * CW + x, c, (unsigned)(x1 > x ? x1 - x : 0));
}
void g_hline(int x, int y, int w, int c) { g_fill(x, y, w, 1, c); }
void g_vline(int x, int y, int h, int c) { g_fill(x, y, 1, h, c); }
void g_box(int x, int y, int w, int h, int c) {
  g_hline(x, y, w, c);
  g_hline(x, y + h - 1, w, c);
  g_vline(x, y, h, c);
  g_vline(x + w - 1, y, h, c);
}
void g_dither(int x, int y, int w, int h, int c, int phase) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++)
      if (((i + j + phase) & 1) == 0)
        g_px(i, j, c);
}

static int glyph5(int x, int y, int ch, int c) {
  if (ch < 32 || ch > 127)
    ch = '?';
  const uint8_t *g = FONT5 + (ch - 32) * 7;
  for (int r = 0; r < 7; r++)
    for (int i = 0; i < 5; i++)
      if (g[r] >> (4 - i) & 1)
        g_px(x + i, y + r, c);
  return x + 6;
}
int g_text(int x, int y, const char *s, int c) {
  while (*s)
    x = glyph5(x, y, (uint8_t)*s++, c);
  return x;
}
int g_text3(int x, int y, const char *s, int c) {
  for (; *s; s++) {
    int ch = (uint8_t)*s;
    if (ch >= 'a' && ch <= 'z')
      ch -= 32;
    if (ch < 32 || ch > 127)
      ch = '?';
    const uint8_t *g = FONT3 + (ch - 32) * 5;
    for (int r = 0; r < 5; r++)
      for (int i = 0; i < 3; i++)
        if (g[r] >> (2 - i) & 1)
          g_px(x + i, y + r, c);
    x += 4;
  }
  return x;
}
int g_text_w(const char *s) {
  int n = 0;
  while (*s++)
    n++;
  return n ? n * 6 - 1 : 0;
}
int g_text3_w(const char *s) {
  int n = 0;
  while (*s++)
    n++;
  return n ? n * 4 - 1 : 0;
}

void g_spr(int x, int y, const spr_t *s, int flip) {
  for (int j = 0; j < s->h; j++)
    for (int i = 0; i < s->w; i++) {
      uint8_t p = s->px[j * s->w + (flip ? s->w - 1 - i : i)];
      if (p != TRANSP)
        g_px(x + i, y + j, p);
    }
}
void g_spr_recolor(int x, int y, const spr_t *s, const uint8_t *from, const uint8_t *to, int n) {
  for (int j = 0; j < s->h; j++)
    for (int i = 0; i < s->w; i++) {
      uint8_t p = s->px[j * s->w + i];
      if (p == TRANSP)
        continue;
      for (int k = 0; k < n; k++)
        if (p == from[k]) {
          p = to[k];
          break;
        }
      g_px(x + i, y + j, p);
    }
}

void g_num(char *b, int v) {
  char t[12];
  int n = 0, neg = v < 0;
  unsigned u = neg ? (unsigned)-v : (unsigned)v;
  do {
    t[n++] = (char)('0' + u % 10);
    u /= 10;
  } while (u && n < 11);
  if (neg)
    *b++ = '-';
  while (n)
    *b++ = t[--n];
  *b = 0;
}
