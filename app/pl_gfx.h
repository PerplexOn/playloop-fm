/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: a 1-bit canvas for the FM-1's 240 x 240 screen.
 * 1 = ink (the Playdate's black), 0 = paper. The platform turns it into colour with a two-colour
 * palette when it sends the changed rows to the panel. */
#ifndef PL_GFX_H
#define PL_GFX_H
#include <stdint.h>

#define GW 240
#define GH 240
#define GSTRIDE (GW / 8)

enum { C_PAPER = 0, C_INK = 1, C_XOR = 2 };

extern uint8_t g_fb[GH * GSTRIDE];

void g_clip(int x, int y, int w, int h);
void g_noclip(void);
void g_clear(int c);
void g_pixel(int x, int y, int c);
void g_fill(int x, int y, int w, int h, int c);
void g_rect(int x, int y, int w, int h, int c);                /* 1 px outline */
void g_frame(int x, int y, int w, int h, int t, int c);        /* t px outline */
void g_pattern(int x, int y, int w, int h, const uint8_t pat[8]);  /* ink where the pattern has a 1 */
void g_dither(int x, int y, int w, int h);                     /* 50 % checker in ink */
void g_hazard(int x, int y, int w, int h);                     /* diagonal stripes */
void g_line(int x0, int y0, int x1, int y1, int c);
void g_tri(int x0, int y0, int x1, int y1, int x2, int y2, int c);
void g_circle(int cx, int cy, int r, int c);
void g_disc(int cx, int cy, int r, int c);
void g_notch(int x, int y, int w, int n, int line_c);          /* cut the top-right corner (paper) */
void g_brackets(int x, int y, int w, int h, int pad, int len, int t, int c);   /* corner cursor */

/* 3 x 5 block caps (PlayLoop's lettering), scaled by s; 4*s per character */
int g_caps(const char *s, int x, int y, int sc, int c);
int g_caps_w(const char *s, int sc);
void g_caps_r(const char *s, int xr, int y, int sc, int c);
void g_caps_c(const char *s, int xc, int y, int sc, int c);

/* Roobert 10 Bold: cap height 10, line 14; y is the top of the 14-px cell */
int g_text(const char *s, int x, int y, int c);
int g_text_w(const char *s);
void g_text_r(const char *s, int xr, int y, int c);
void g_text_c(const char *s, int xc, int y, int c);

/* 12 x 12 icons from PlayLoop's bitmaps (#-strings), scaled */
void g_icon(const char *const rows[], int nrows, int x, int y, int sc, int c);

/* number formatting without a C library */
char *g_itoa(int v, char *buf);                                /* returns buf */
char *g_fmt(char *buf, int cap, const char *fmt, ...);         /* %d %s %+d %02d %c %% only */

#endif
