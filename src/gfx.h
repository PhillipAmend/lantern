/* SPDX-License-Identifier: GPL-3.0-only */
/* LANTERN pixels: a 120 x 120 canvas of palette indices, shown at 2x (every art pixel is 2x2 on the
 * 240 x 240 panel). Only the rows that changed are sent. */
#pragma once
#include <stdint.h>
#include "lt_art.h"

#define CW 120
#define CH 120
#define TRANSP 255

extern uint8_t cv[CW * CH];
void g_init(void);
void g_flush(void);                                     /* send the changed rows */
void g_dirty(int y0, int y1);
static inline void g_px(int x, int y, int c) {
  if ((unsigned)x < CW && (unsigned)y < CH)
    cv[y * CW + x] = (uint8_t)c;
}
void g_fill(int x, int y, int w, int h, int c);
void g_hline(int x, int y, int w, int c);
void g_vline(int x, int y, int h, int c);
void g_box(int x, int y, int w, int h, int c);          /* outline */
void g_dither(int x, int y, int w, int h, int c, int phase); /* checkerboard */
int g_text(int x, int y, const char *s, int c);         /* 5x7, advance 6 */
int g_text3(int x, int y, const char *s, int c);        /* 3x5, advance 4 */
int g_text_w(const char *s);
int g_text3_w(const char *s);
void g_spr(int x, int y, const spr_t *s, int flip);
void g_spr_recolor(int x, int y, const spr_t *s, const uint8_t *from, const uint8_t *to, int n);
void g_num(char *b, int v);                            /* decimal into b */
