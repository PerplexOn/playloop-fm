/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: the 1-bit canvas. */
#include <stdarg.h>
#include "pl_gfx.h"
#include "pl_port.h"
#include "pl_font_roobert.h"

uint8_t g_fb[GH * GSTRIDE] PL_POOL __attribute__((aligned(16)));   /* (16: a host compiler assumes it for big arrays) */
static int cx0, cy0, cx1 = GW, cy1 = GH;            /* clip: [cx0, cx1) x [cy0, cy1) */

void g_clip(int x, int y, int w, int h)
{
    cx0 = x < 0 ? 0 : x;
    cy0 = y < 0 ? 0 : y;
    cx1 = x + w > GW ? GW : x + w;
    cy1 = y + h > GH ? GH : y + h;
}
void g_noclip(void) { cx0 = cy0 = 0; cx1 = GW; cy1 = GH; }

void g_clear(int c) { pl_memset(g_fb, c ? 0xFF : 0x00, sizeof g_fb); }

static inline void px(int x, int y, int c)
{
    uint8_t *b, m;
    if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1) return;
    b = &g_fb[y * GSTRIDE + (x >> 3)];
    m = (uint8_t)(0x80u >> (x & 7));
    if (c == C_INK) *b |= m;
    else if (c == C_PAPER) *b &= (uint8_t)~m;
    else *b ^= m;
}
void g_pixel(int x, int y, int c) { px(x, y, c); }

/* one row span [x0, x1) with a byte mask pattern (0xFF = solid) */
static void span(int y, int x0, int x1, int c, uint8_t pat)
{
    uint8_t *row;
    int x;
    if (y < cy0 || y >= cy1) return;
    if (x0 < cx0) x0 = cx0;
    if (x1 > cx1) x1 = cx1;
    if (x0 >= x1) return;
    row = &g_fb[y * GSTRIDE];
    x = x0;
    while (x < x1) {
        int bi = x >> 3, b0 = x & 7, n = 8 - b0;
        uint8_t m;
        if (n > x1 - x) n = x1 - x;
        m = (uint8_t)((0xFFu >> b0) & (0xFFu << (8 - b0 - n)));
        m &= pat;
        if (c == C_INK) row[bi] |= m;
        else if (c == C_PAPER) row[bi] &= (uint8_t)~m;
        else row[bi] ^= m;
        x += n;
    }
}

void g_fill(int x, int y, int w, int h, int c)
{
    int j;
    for (j = 0; j < h; j++) span(y + j, x, x + w, c, 0xFF);
}

void g_rect(int x, int y, int w, int h, int c)
{
    if (w <= 0 || h <= 0) return;
    span(y, x, x + w, c, 0xFF);
    if (h > 1) span(y + h - 1, x, x + w, c, 0xFF);
    if (h > 2) {
        g_fill(x, y + 1, 1, h - 2, c);
        if (w > 1) g_fill(x + w - 1, y + 1, 1, h - 2, c);
    }
}

void g_frame(int x, int y, int w, int h, int t, int c)
{
    int i;
    for (i = 0; i < t && 2 * i < w && 2 * i < h; i++) g_rect(x + i, y + i, w - 2 * i, h - 2 * i, c);
}

void g_pattern(int x, int y, int w, int h, const uint8_t pat[8])
{
    int j;
    for (j = 0; j < h; j++) {
        int yy = y + j;
        uint8_t p = pat[yy & 7];
        /* the pattern is anchored to the screen: rotate it to the byte grid (x & 7 handled by span masks) */
        span(yy, x, x + w, C_PAPER, (uint8_t)~p);
        span(yy, x, x + w, C_INK, p);
    }
}

static const uint8_t DITHER[8] = {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55};
static const uint8_t HAZARD[8] = {0xF0, 0x78, 0x3C, 0x1E, 0x0F, 0x87, 0xC3, 0xE1};
void g_dither(int x, int y, int w, int h) { g_pattern(x, y, w, h, DITHER); }
void g_hazard(int x, int y, int w, int h) { g_pattern(x, y, w, h, HAZARD); }

void g_line(int x0, int y0, int x1, int y1, int c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        px(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        {
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
}

static int divround(int n, int d)
{
    if (d < 0) { n = -n; d = -d; }
    return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
}

void g_tri(int x0, int y0, int x1, int y1, int x2, int y2, int c)
{
    int X[3], Y[3], ymin, ymax, y, e;
    X[0] = x0; X[1] = x1; X[2] = x2; Y[0] = y0; Y[1] = y1; Y[2] = y2;
    ymin = y0 < y1 ? y0 : y1; if (y2 < ymin) ymin = y2;
    ymax = y0 > y1 ? y0 : y1; if (y2 > ymax) ymax = y2;
    for (y = ymin; y <= ymax; y++) {
        int lo = 1 << 20, hi = -(1 << 20);
        for (e = 0; e < 3; e++) {
            int xa = X[e], ya = Y[e], xb = X[(e + 1) % 3], yb = Y[(e + 1) % 3];
            if (ya == yb) {
                if (y == ya) {
                    if (xa < lo) lo = xa; if (xa > hi) hi = xa;
                    if (xb < lo) lo = xb; if (xb > hi) hi = xb;
                }
                continue;
            }
            if ((y >= ya && y <= yb) || (y >= yb && y <= ya)) {
                int x = xa + divround((xb - xa) * (y - ya), yb - ya);
                if (x < lo) lo = x;
                if (x > hi) hi = x;
            }
        }
        if (lo <= hi) span(y, lo, hi + 1, c, 0xFF);
    }
}

void g_circle(int cx, int cy, int r, int c)
{
    int x = r, y = 0, e = 1 - r;
    if (r <= 0) { px(cx, cy, c); return; }
    while (x >= y) {
        px(cx + x, cy + y, c); px(cx + y, cy + x, c); px(cx - y, cy + x, c); px(cx - x, cy + y, c);
        px(cx - x, cy - y, c); px(cx - y, cy - x, c); px(cx + y, cy - x, c); px(cx + x, cy - y, c);
        y++;
        if (e < 0) e += 2 * y + 1;
        else { x--; e += 2 * (y - x) + 1; }
    }
}

void g_disc(int cx, int cy, int r, int c)
{
    int y;
    for (y = -r; y <= r; y++) {
        int x = 0;
        while ((x + 1) * (x + 1) + y * y <= r * r + r) x++;
        span(cy + y, cx - x, cx + x + 1, c, 0xFF);
    }
}

void g_notch(int x, int y, int w, int n, int line_c)
{
    int j;
    for (j = 0; j < n; j++) span(y + j, x + w - n + j, x + w, C_PAPER, 0xFF);
    if (line_c >= 0) g_line(x + w - n - 1, y, x + w - 1, y + n, line_c);
}

void g_brackets(int x, int y, int w, int h, int p, int L, int T, int c)
{
    int x0 = x - p, y0 = y - p, x1 = x + w + p, y1 = y + h + p;
    g_fill(x0, y0, L, T, c);         g_fill(x0, y0, T, L, c);
    g_fill(x1 - L, y0, L, T, c);     g_fill(x1 - T, y0, T, L, c);
    g_fill(x0, y1 - T, L, T, c);     g_fill(x0, y1 - L, T, L, c);
    g_fill(x1 - L, y1 - T, L, T, c); g_fill(x1 - T, y1 - L, T, L, c);
}

/* ------------------------------------------------------------ block caps */

static const char *caps_glyph(char ch)
{
    static const char *const AZ[26] = {
        "111101111101101", "110101110101110", "111100100100111", "110101101101110", "111100110100111",
        "111100110100100", "111100101101111", "101101111101101", "111010010010111", "001001001101111",
        "101101110101101", "100100100100111", "101111111101101", "110101101101101", "111101101101111",
        "111101111100100", "111101101111001", "110101110101101", "011100010001110", "111010010010010",
        "101101101101111", "101101101101010", "101101111111101", "101101010101101", "101101010010010",
        "111001010100111"};
    static const char *const D09[10] = {
        "111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
        "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch >= 'A' && ch <= 'Z') return AZ[ch - 'A'];
    if (ch >= '0' && ch <= '9') return D09[ch - '0'];
    switch (ch) {
    case '/': return "001001010100100";
    case '-': return "000000111000000";
    case '.': return "000000000000010";
    case ':': return "000010000010000";
    case '+': return "000010111010000";
    case '>': return "100010001010100";
    case '<': return "001010100010001";
    case '%': return "101001010100101";
    case ',': return "000000000010100";
    case '*': return "000101010101000";
    case '?': return "111001011000010";
    case '!': return "010010010000010";
    case '#': return "101111101111101";
    case '=': return "000111000111000";
    case '\'': return "010010000000000";
    case '(': return "001010010010001";
    case ')': return "100010010010100";
    default: return 0;
    }
}

int g_caps(const char *s, int x, int y, int sc, int c)
{
    int x0 = x;
    for (; *s; s++) {
        const char *g = caps_glyph(*s);
        if (g) {
            int r, k;
            for (r = 0; r < 5; r++)
                for (k = 0; k < 3; k++)
                    if (g[r * 3 + k] == '1') {
                        /* runs: draw consecutive ones as one rect */
                        int k2 = k;
                        while (k2 + 1 < 3 && g[r * 3 + k2 + 1] == '1') k2++;
                        g_fill(x + k * sc, y + r * sc, (k2 - k + 1) * sc, sc, c);
                        k = k2;
                    }
        }
        x += 4 * sc;
    }
    return x - x0;
}
int g_caps_w(const char *s, int sc) { int n = (int)pl_strlen(s); return n ? (n * 4 - 1) * sc : 0; }
void g_caps_r(const char *s, int xr, int y, int sc, int c) { g_caps(s, xr - g_caps_w(s, sc), y, sc, c); }
void g_caps_c(const char *s, int xc, int y, int sc, int c) { g_caps(s, xc - g_caps_w(s, sc) / 2, y, sc, c); }

/* ------------------------------------------------------------ Roobert */

static int rb_index(unsigned char ch)
{
    if (ch >= 32 && ch <= 126) return ch - 32;
    if (ch >= 0x80 && ch <= 0x84) return 95 + (ch - 0x80);
    return -1;
}

int g_text(const char *s, int x, int y, int c)
{
    int x0 = x;
    for (; *s; s++) {
        int i = rb_index((unsigned char)*s), r;
        if (i < 0) continue;
        for (r = 0; r < RB_H; r++) {
            uint16_t bits = RB_ROWS[i][r];
            int k = 0;
            while (bits) {
                if (bits & 1u) {
                    int k2 = k;
                    while (bits & 2u) { bits >>= 1; k2++; }
                    span(y + r, x + k, x + k2 + 1, c, 0xFF);
                    k = k2;
                }
                bits >>= 1;
                k++;
            }
        }
        x += RB_W[i] + RB_TRACK;
    }
    return x - x0;
}
int g_text_w(const char *s)
{
    int w = 0;
    for (; *s; s++) {
        int i = rb_index((unsigned char)*s);
        if (i >= 0) w += RB_W[i] + RB_TRACK;
    }
    return w > 0 ? w - RB_TRACK : 0;
}
void g_text_r(const char *s, int xr, int y, int c) { g_text(s, xr - g_text_w(s), y, c); }
void g_text_c(const char *s, int xc, int y, int c) { g_text(s, xc - g_text_w(s) / 2, y, c); }

void g_icon(const char *const rows[], int nrows, int x, int y, int sc, int c)
{
    int r;
    for (r = 0; r < nrows; r++) {
        const char *p = rows[r];
        int k = 0;
        while (p[k]) {
            if (p[k] == '#') {
                int k2 = k;
                while (p[k2 + 1] == '#') k2++;
                g_fill(x + k * sc, y + r * sc, (k2 - k + 1) * sc, sc, c);
                k = k2;
            }
            k++;
        }
    }
}

/* ------------------------------------------------------------ formatting */

char *g_itoa(int v, char *buf)
{
    char t[12];
    int n = 0, i = 0;
    unsigned u = v < 0 ? (unsigned)(-v) : (unsigned)v;
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (v < 0) buf[i++] = '-';
    while (n) buf[i++] = t[--n];
    buf[i] = 0;
    return buf;
}

char *g_fmt(char *buf, int cap, const char *fmt, ...)
{
    va_list ap;
    int o = 0;
    va_start(ap, fmt);
    for (; *fmt && o < cap - 1; fmt++) {
        if (*fmt != '%') { buf[o++] = *fmt; continue; }
        fmt++;
        {
            int plus = 0, zero2 = 0;
            if (*fmt == '+') { plus = 1; fmt++; }
            if (*fmt == '0' && fmt[1] == '2') { zero2 = 1; fmt += 2; }
            if (*fmt == 'd') {
                char t[14];
                int v = va_arg(ap, int), k;
                g_itoa(v, t);
                if (plus && v >= 0 && o < cap - 1) buf[o++] = '+';
                if (zero2 && v >= 0 && v < 10 && o < cap - 1) buf[o++] = '0';
                for (k = 0; t[k] && o < cap - 1; k++) buf[o++] = t[k];
            } else if (*fmt == 's') {
                const char *s = va_arg(ap, const char *);
                while (s && *s && o < cap - 1) buf[o++] = *s++;
            } else if (*fmt == 'c') {
                buf[o++] = (char)va_arg(ap, int);
            } else if (*fmt == '%') {
                buf[o++] = '%';
            } else if (!*fmt) {
                break;
            }
        }
    }
    buf[o] = 0;
    va_end(ap);
    return buf;
}
